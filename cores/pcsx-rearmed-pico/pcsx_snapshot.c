/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "pcsx_snapshot.h"
#include "pcsx_machine.h"
#include "pcsx_state.h"
#include "pcsx_cache.h"
#include "pcsx_cpu.h"
#include "pcsx_memory.h"
#include "pcsx_runtime.h"
#include "pcsx_bios.h"
#include "pcsx_mdec.h"
#include "pcsx_gpu.h"
#include "pcsx_spu.h"
#include "pcsx_io.h"
#include "pcsx_cd.h"
#include "pcsx_timing.h"
#include "cd_state_layout.h"
#include "io_state_layout.h"
#include "r3000a.h"
#include "psxinterpreter.h"
#include "psxcounters.h"
#include "psxevents.h"
#include "psxmem.h"
#include "sio.h"
#include "mdec.h"
#include "cdrom.h"
#include "plugins.h"
#include "../../include/lib/zlib.h"
#include <string.h>

#define HEADER PCSX_SNAPSHOT_HEADER_BYTES
#define DIR 112u
#define SPU_OFFSET 1088u
#define EXTRA_OFFSET 1664u
#define MEMORY_BYTES 0x2a0000u
#define HW_OFFSET 0x210000u
static int restoring;
int pcsx_backend_cpu_bound(void);
typedef char snapshot_spu_scratch_fits[(sizeof(SPUFreeze_t) <= EXTRA_OFFSET - SPU_OFFSET) ? 1 : -1];
size_t pcsx_pico_snapshot_scratch_bytes(void) { return EXTRA_OFFSET + SPUFREEZE_F2_MAX_SIZE; }
static uint32_t get(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void put(uint8_t *p, uint32_t n) { p[0] = n; p[1] = n >> 8; p[2] = n >> 16; p[3] = n >> 24; }
static int range(const void *p, size_t n) { return p && n <= (uintptr_t)-1 - (uintptr_t)p; }
static int overlap(const void *a, size_t n, const void *b, size_t m)
{
	uintptr_t x = (uintptr_t)a, y = (uintptr_t)b;
	return x <= y ? y - x < n : x - y < m;
}
int pcsx_pico_snapshot_overlaps(const void *ptr, size_t bytes)
{
	return bytes && overlap(ptr, bytes, &restoring, sizeof(restoring));
}
static int identity_ok(const struct pcsx_pico_snapshot_id *id)
{
	unsigned build = 0, media = 0;
	if (!range(id, sizeof(*id))) return 0;
	for (unsigned i = 0; i < 32; i++) { build |= id->build[i]; media |= id->media[i]; }
	return build && media;
}
static uint32_t layout(void)
{
	const uint32_t endian = 1;
	return ((uint32_t)sizeof(void *) << 28) ^ ((uint32_t)offsetof(psxRegisters, ptrs) << 8) ^
		(uint32_t)sizeof(Config) ^ (((const uint8_t *)&endian)[0] == 1 ? 0x01000000u : 0x02000000u);
}
static uint32_t header_crc(const uint8_t *p)
{
	uint8_t h[HEADER]; memcpy(h, p, HEADER); memset(h + 24, 0, 4);
	return crc32(0, h, HEADER);
}
static int write_bytes(void *token, const void *p, size_t n)
{
	return SaveFuncs.write(token, p, (u32)n) == (int)n;
}
static int preflight(void *p, size_t n)
{
	void *token;
	int rc = pcsx_pico_state_begin(p, n, PCSX_STATE_WRITE, &token);
	if (!rc) rc = pcsx_pico_state_abort(token);
	return rc;
}
static int readable(const void *p, size_t n)
{
	void *token;
	int rc = pcsx_pico_state_begin((void *)p, n, PCSX_STATE_READ, &token);
	if (!rc) rc = pcsx_pico_state_abort(token);
	return rc;
}
static int memory_check(const uint8_t *p, size_t bytes, const psxRegisters *cpu)
{
	if (bytes != MEMORY_BYTES) return 0;
	uint32_t istat = get(p + HW_OFFSET + 0x1070) & 0xffffu;
	uint32_t imask = get(p + HW_OFFSET + 0x1074) & 0xffffu;
	/* Devices assert I_STAT before irq_test latches Cause.IP2. HLE StopRCnt
	 * also clears I_MASK directly and returns without irq_test. Preserve both
	 * lazy native phases; outside HLE return, asserted IP2 needs masked HW. */
	return !(cpu->CP0.n.Cause & 0x400u) || (istat & imask) ||
		cpu->branchSeen == R3000A_BRANCH_HLE_RETURN;
}
int pcsx_pico_snapshot_check(const void *buffer, size_t bytes, const struct pcsx_pico_snapshot_id *id)
{
	const uint8_t *p = buffer;
	size_t end = HEADER;
	uint32_t cpu_cycle = 0;
	psxRegisters cpu = {0};
	struct pcsx_pico_timing_context timing = {0};
	if (bytes < HEADER || bytes > PCSX_STATE_MAX_BYTES || !range(buffer, bytes) || !identity_ok(id) ||
		overlap(buffer, bytes, id, sizeof(*id))) return PCSX_SNAPSHOT_ARGUMENT;
	if (memcmp(p, "PSN1", 4) || get(p + 4) != 10 || get(p + 8) != HEADER || get(p + 12) != bytes ||
		get(p + 16) != PCSX_SNAPSHOT_SECTIONS || get(p + 20) != layout() || get(p + 24) != header_crc(p) || get(p + 28))
		return PCSX_SNAPSHOT_FORMAT;
	for (unsigned i = 96; i < DIR; i++) if (p[i]) return PCSX_SNAPSHOT_FORMAT;
	if (memcmp(p + 32, id, sizeof(*id))) return PCSX_SNAPSHOT_IDENTITY;
	for (unsigned i = 0; i < PCSX_SNAPSHOT_SECTIONS; i++) {
		const uint8_t *d = p + DIR + i * 16u;
		uint32_t at = get(d + 4), n = get(d + 8);
		if (get(d) != i + 1u || at != end || !n || n > bytes - end || get(d + 12) != crc32(0, p + at, n))
			return PCSX_SNAPSHOT_FORMAT;
		if (i == 0 && pcsx_pico_cpu_section_check(p + at, n)) return PCSX_SNAPSHOT_FORMAT;
		if (i == 0) {
			PcsxConfig cfg;
			memcpy(&cpu, p + at, offsetof(psxRegisters, ptrs));
			memcpy(&cfg, p + at + offsetof(psxRegisters, ptrs), sizeof(cfg));
			cpu_cycle = timing.cycle = cpu.cycle;
			timing.region = cfg.PsxType;
			timing.fractional = cfg.FractionalFramerate < 0 ?
				cfg.hacks.fractional_Framerate : cfg.FractionalFramerate;
			memcpy(&timing.frame, p + at + offsetof(psxRegisters, ptrs) + sizeof(cfg), sizeof(timing.frame));
			timing.next_counter = cpu.psxNextCounter; timing.next_counter_start = cpu.psxNextsCounter;
			timing.root_event = cpu.event_cycles[PSXINT_RCNT];
			timing.root_pending = !!(cpu.interrupt & (1u << PSXINT_RCNT));
		}
		if (i == 1 && !memory_check(p + at, n, &cpu)) return PCSX_SNAPSHOT_FORMAT;
		if (i == 2 && pcsx_pico_timing_snapshot_check(p + at, n, &timing)) return PCSX_SNAPSHOT_FORMAT;
		if (i == 3 && pcsx_pico_gpu_snapshot_check(p + at, n)) return PCSX_SNAPSHOT_FORMAT;
		if (i == 4 && pcsx_pico_spu_snapshot_check(p + at, n, cpu_cycle)) return PCSX_SNAPSHOT_FORMAT;
		if (i == 5 && pcsx_pico_bios_snapshot_check(p + at, n)) return PCSX_SNAPSHOT_FORMAT;
		if (i == 6 && pcsx_pico_mdec_snapshot_context_check(p + at, n, cpu.interrupt,
			cpu.intCycle[PSXINT_MDECINDMA].cycle, cpu.intCycle[PSXINT_MDECOUTDMA].cycle)) return PCSX_SNAPSHOT_FORMAT;
		if (i == 7 && pcsx_pico_io_snapshot_event_check(p + at, n,
			cpu.interrupt, cpu.intCycle[PSXINT_SIO].cycle)) return PCSX_SNAPSHOT_FORMAT;
		if (i == 8 && pcsx_pico_cd_snapshot_context_check(p + at, n,
			cpu.interrupt, cpu.intCycle[PSXINT_CDRDMA].cycle)) return PCSX_SNAPSHOT_FORMAT;
		end += n;
	}
	if (end != bytes) return PCSX_SNAPSHOT_FORMAT;
	const uint8_t *cfg = p + get(p + DIR + 4) + offsetof(psxRegisters, ptrs);
	const uint8_t *hw = p + get(p + DIR + 16 + 4) + HW_OFFSET;
	const uint8_t *io = p + get(p + DIR + 7 * 16 + 4);
	return pcsx_pico_io_snapshot_context_check(io, get(p + DIR + 7 * 16 + 8),
		cfg, sizeof(Config), hw, 0x10000) ? PCSX_SNAPSHOT_FORMAT : PCSX_SNAPSHOT_OK;
}
int pcsx_pico_snapshot_capture(void *buffer, size_t capacity, void *scratch, size_t scratch_bytes,
	const struct pcsx_pico_snapshot_id *id, size_t *used)
{
	uint8_t header[HEADER] = {0}, *out = buffer, *work = scratch;
	struct pcsx_pico_snapshot_id identity;
	void *token = NULL;
	uint16_t *sound_ram = NULL;
	size_t required = pcsx_pico_snapshot_scratch_bytes(), length = 0;
	SPUFreeze_t *spu = (SPUFreeze_t *)(work ? work + SPU_OFFSET : NULL);
	int rc = PCSX_SNAPSHOT_ENGINE;
	if (restoring || pcsx_pico_state_live() || pcsx_pico_runtime_busy() || pcsx_pico_cd_busy() || psxRegs.cpuInRecursion ||
		pcsx_pico_gpu_state() == PCSX_GPU_TRANSITION || pcsx_pico_spu_state() == PCSX_SPU_TRANSITION ||
		pcsx_pico_bios_state() == PCSX_BIOS_TRANSITION) return PCSX_SNAPSHOT_BUSY;
	if (capacity < PCSX_SNAPSHOT_MIN_BYTES || capacity > PCSX_STATE_MAX_BYTES || !range(buffer, capacity) ||
		!range(scratch, required) || ((uintptr_t)scratch & 63u) || scratch_bytes < required || !range(used, sizeof(*used)) ||
		!identity_ok(id) || overlap(buffer, capacity, scratch, required) || overlap(buffer, capacity, used, sizeof(*used)) ||
		overlap(scratch, required, used, sizeof(*used)) || overlap(buffer, capacity, id, sizeof(*id)) ||
		overlap(scratch, required, id, sizeof(*id)) || overlap(id, sizeof(*id), used, sizeof(*used)) ||
		pcsx_pico_memory_state() != PCSX_MEMORY_OPEN ||
		pcsx_pico_gpu_state() != PCSX_GPU_OPEN || pcsx_pico_spu_state() != PCSX_SPU_OPEN ||
		pcsx_pico_bios_state() != PCSX_BIOS_READY || !pcsx_pico_cd_live() || !pcsx_pico_io_live() ||
		pcsx_pico_cd_boot_status() != PCSX_CD_BOOT_COMPLETE || psxCpu != &psxInt || !Config.HLE ||
		pcsx_pico_runtime_error()) return PCSX_SNAPSHOT_ARGUMENT;
	/* Validate every writable host span before any engine normalization/flush. */
	if (preflight(scratch, required) || preflight(used, sizeof(*used)) ||
		pcsx_pico_state_begin(buffer, capacity, PCSX_STATE_WRITE, &token)) return PCSX_SNAPSHOT_ARGUMENT;
	identity = *id;
	memset(scratch, 0, required);
	if (!write_bytes(token, header, sizeof(header))) goto failed;
	psxCpu->Notify(R3000ACPU_NOTIFY_BEFORE_SAVE, NULL);
	if (pcsx_pico_spu_capture(spu, &sound_ram, work + EXTRA_OFFSET, psxRegs.cycle) || !sound_ram) goto failed;
	if (spu->Size < sizeof(*spu) + 0x80000u || spu->Size - sizeof(*spu) - 0x80000u > SPUFREEZE_F2_MAX_SIZE) goto failed;
	for (unsigned i = 0; i < PCSX_SNAPSHOT_SECTIONS; i++) {
		long first = SaveFuncs.seek(token, 0, 1), last;
		if (first < 0) goto failed;
		switch (i) {
		case 0:
			if (pcsx_pico_cpu_capture(token) || pcsx_pico_cache_capture(token)) goto failed;
			break;
		case 1:
			if (!write_bytes(token, psxRegs.ptrs.psxM, 0x210000) || !write_bytes(token, psxRegs.ptrs.psxH, 0x10000) ||
				!write_bytes(token, psxRegs.ptrs.psxR, 0x80000)) goto failed;
			break;
		case 2: if (pcsx_pico_timing_snapshot_capture(token)) goto failed; break;
		case 3: if (pcsx_pico_gpu_snapshot_capture(token)) goto failed; break;
		case 4:
			if (pcsx_pico_spu_snapshot_capture(token, scratch, scratch_bytes)) goto failed;
			break;
		case 5: if (pcsx_pico_bios_capture(token)) goto failed; break;
		case 6: if (pcsx_pico_mdec_snapshot_capture(token)) goto failed; break;
		case 7: if (pcsx_pico_io_capture(token)) goto failed; break;
		case 8: if (pcsx_pico_cd_capture(token)) goto failed; break;
		}
		last = SaveFuncs.seek(token, 0, 1);
		if (last <= first) goto failed;
		uint8_t *d = header + DIR + i * 16u;
		put(d, i + 1u); put(d + 4, (uint32_t)first); put(d + 8, (uint32_t)(last - first));
		put(d + 12, crc32(0, out + first, (uInt)(last - first)));
	}
	long end = SaveFuncs.seek(token, 0, 1);
	if (end < 0) goto failed;
	memcpy(header, "PSN1", 4); put(header + 4, 10); put(header + 8, HEADER); put(header + 12, (uint32_t)end);
	put(header + 16, PCSX_SNAPSHOT_SECTIONS); put(header + 20, layout()); memcpy(header + 32, &identity, sizeof(identity));
	put(header + 24, header_crc(header));
	if (SaveFuncs.seek(token, 0, 0) != 0 || !write_bytes(token, header, sizeof(header))) goto failed;
	if (pcsx_pico_state_finish(token, &length)) { token = NULL; goto failed; }
	token = NULL;
	if (pcsx_pico_snapshot_check(buffer, length, &identity)) goto failed;
	*used = length;
	return PCSX_SNAPSHOT_OK;
failed:
	if (token) (void)pcsx_pico_state_abort(token);
	memset(out, 0, 4); /* no successful header/length after failure */
	return rc;
}
int pcsx_pico_snapshot_rebind(void *destination, size_t capacity,
	const void *source, size_t bytes, const struct pcsx_pico_snapshot_id *id)
{
	const uint8_t *p = source; uint8_t *out = destination;
	struct pcsx_pico_snapshot_id saved;
	struct pcsx_pico_cd_binding binding;
	struct pcsx_pico_io_binding cards;
	if (restoring || pcsx_pico_state_live() || pcsx_pico_runtime_busy() || pcsx_pico_cd_busy() || psxRegs.cpuInRecursion)
		return PCSX_SNAPSHOT_BUSY;
	if (bytes < HEADER || bytes > PCSX_STATE_MAX_BYTES || capacity < bytes || capacity > PCSX_STATE_MAX_BYTES ||
		!range(source, bytes) || !range(destination, capacity) || !identity_ok(id) ||
		overlap(source, bytes, destination, capacity) || overlap(source, bytes, id, sizeof(*id)) ||
		overlap(destination, capacity, id, sizeof(*id)) ||
		!pcsx_pico_memory_bound() || !pcsx_backend_cpu_bound() ||
		pcsx_pico_bios_state() != PCSX_BIOS_READY || !Config.HLE || pcsx_pico_runtime_error() ||
		pcsx_pico_cd_boot_status() != PCSX_CD_BOOT_COMPLETE ||
		readable(source, bytes) || readable(id, sizeof(*id)) || preflight(destination, capacity))
		return PCSX_SNAPSHOT_ARGUMENT;
	memcpy(&saved, p + 32, sizeof(saved));
	if (memcmp(saved.build, id->build, sizeof(saved.build))) return PCSX_SNAPSHOT_IDENTITY;
	int rc = pcsx_pico_snapshot_check(source, bytes, &saved);
	if (rc) return rc;
	uint32_t cpu_at = get(p + DIR + 4), memory_at = get(p + DIR + 16 + 4);
	uint32_t io_at = get(p + DIR + 7 * 16u + 4), cd_at = get(p + DIR + 8 * 16u + 4);
	size_t io_bytes = get(p + DIR + 7 * 16u + 8), cd_bytes = get(p + DIR + 8 * 16u + 8);
	PcsxConfig cfg; memcpy(&cfg, p + cpu_at + offsetof(psxRegisters, ptrs), sizeof(cfg));
	int saved_fractional = cfg.FractionalFramerate < 0 ? cfg.hacks.fractional_Framerate : cfg.FractionalFramerate;
	int live_fractional = Config.FractionalFramerate < 0 ? Config.hacks.fractional_Framerate : Config.FractionalFramerate;
	if (cfg.PsxType != Config.PsxType || saved_fractional != live_fractional ||
		memcmp(psxRegs.ptrs.psxR, p + memory_at + HW_OFFSET + 0x10000u, 0x80000u))
		return PCSX_SNAPSHOT_IDENTITY;
	rc = pcsx_pico_io_snapshot_reopen_check(p + io_at, io_bytes, &cards);
	if (rc) return rc == PCSX_IO_DIRTY ? PCSX_SNAPSHOT_DIRTY : PCSX_SNAPSHOT_IDENTITY;
	if (pcsx_pico_cd_snapshot_reopen_check(p + cd_at, cd_bytes, &binding)) return PCSX_SNAPSHOT_IDENTITY;
	if (!pcsx_pico_gpu_snapshot_ready() || !pcsx_pico_spu_snapshot_ready()) return PCSX_SNAPSHOT_BUSY;
	/* All source, live-state and writable-span checks precede this staging-only
	 * copy. Private binding/CRC changes never touch the persisted source. */
	memcpy(out, p, bytes); memcpy(out + 32, id, sizeof(*id));
	memcpy(out + io_at + offsetof(PcsxNativeIoState, revisions), cards.revisions, sizeof(cards.revisions));
	put(out + DIR + 7 * 16u + 12, crc32(0, out + io_at, (uInt)io_bytes));
	memcpy(out + cd_at + offsetof(PcsxNativeCdState, selection), &binding.selection, sizeof(binding.selection));
	memcpy(out + cd_at + offsetof(PcsxNativeCdState, toc_crc), &binding.toc_crc, sizeof(binding.toc_crc));
	put(out + DIR + 8 * 16u + 12, crc32(0, out + cd_at, (uInt)cd_bytes));
	put(out + 24, header_crc(out));
	rc = pcsx_pico_snapshot_check(out, bytes, id);
	return rc ? rc : pcsx_pico_cd_snapshot_compatible(out + cd_at, cd_bytes) ? PCSX_SNAPSHOT_IDENTITY : PCSX_SNAPSHOT_OK;
}
static int cold_close(void)
{
	psxRegs.stop = PCSX_RUNTIME_STOP;
	return pcsx_pico_machine_close(1) ? PCSX_SNAPSHOT_ENGINE : PCSX_SNAPSHOT_COLD;
}
int pcsx_pico_snapshot_restore(const void *buffer, size_t bytes, void *scratch, size_t scratch_bytes,
	const struct pcsx_pico_snapshot_id *id)
{
	const uint8_t *p = buffer, *section[PCSX_SNAPSHOT_SECTIONS];
	size_t n[PCSX_SNAPSHOT_SECTIONS], required = pcsx_pico_snapshot_scratch_bytes();
	PcsxNativeCdState cd;
	if (restoring || pcsx_pico_state_live() || pcsx_pico_runtime_busy() || pcsx_pico_cd_busy() || psxRegs.cpuInRecursion ||
		pcsx_pico_gpu_state() == PCSX_GPU_TRANSITION || pcsx_pico_spu_state() == PCSX_SPU_TRANSITION ||
		pcsx_pico_bios_state() == PCSX_BIOS_TRANSITION) return PCSX_SNAPSHOT_BUSY;
	if (bytes < HEADER || bytes > PCSX_STATE_MAX_BYTES || !range(buffer, bytes) ||
		!range(scratch, required) || ((uintptr_t)scratch & 63u) || scratch_bytes < required || !identity_ok(id) ||
		overlap(buffer, bytes, scratch, required) || overlap(buffer, bytes, id, sizeof(*id)) ||
		overlap(scratch, required, id, sizeof(*id)) || !pcsx_pico_memory_bound() || !pcsx_backend_cpu_bound() ||
		pcsx_pico_bios_state() != PCSX_BIOS_READY || !Config.HLE || pcsx_pico_runtime_error() ||
		pcsx_pico_cd_boot_status() != PCSX_CD_BOOT_COMPLETE ||
		readable(buffer, bytes) || readable(id, sizeof(*id)) || preflight(scratch, required))
		return PCSX_SNAPSHOT_ARGUMENT;
	int rc = pcsx_pico_snapshot_check(buffer, bytes, id);
	if (rc) return rc;
	for (unsigned i = 0; i < PCSX_SNAPSHOT_SECTIONS; i++) {
		section[i] = p + get(p + DIR + i * 16u + 4); n[i] = get(p + DIR + i * 16u + 8);
	}
	memcpy(&cd, section[8], sizeof(cd));
	if (cd.boot_phase != PCSX_CD_BOOT_COMPLETE || pcsx_pico_cd_snapshot_compatible(section[8], n[8]))
		return PCSX_SNAPSHOT_IDENTITY;
	/* This same-selection contract does not generate/rebind another HLE ROM.
	 * Only cold preparation writes the generated ROM in the pinned backend;
	 * its legacy freeze staging is deliberately not used by our participants.
	 * Bind the saved image to this already prepared machine before copying it. */
	if (memcmp(psxRegs.ptrs.psxR, section[1] + HW_OFFSET + 0x10000, 0x80000))
		return PCSX_SNAPSHOT_IDENTITY;
	if (pcsx_pico_io_snapshot_bound(section[7], n[7])) return PCSX_SNAPSHOT_ARGUMENT;
	if (!pcsx_pico_gpu_snapshot_ready() || !pcsx_pico_spu_snapshot_ready()) return PCSX_SNAPSHOT_BUSY;
	/* The exclusive parked owner keeps source and native bindings stable from
	 * this point. No backend callback may hand execution to another owner. */
	restoring = 1;
	memcpy(psxRegs.ptrs.psxM, section[1], HW_OFFSET);
	memcpy(psxRegs.ptrs.psxH, section[1] + HW_OFFSET, 0x10000);
	memcpy(psxRegs.ptrs.psxR, section[1] + HW_OFFSET + 0x10000, 0x80000);
	/* CPU/Config first supplies the saved clock. Native GPU load can touch
	 * CPU busy stamps; reapply the exact CPU/cache after all device loads. */
	if (pcsx_pico_cpu_restore(section[0], n[0]) ||
		pcsx_pico_gpu_snapshot_restore(section[3], n[3]) ||
		pcsx_pico_spu_snapshot_restore(section[4], n[4], scratch, scratch_bytes) ||
		pcsx_pico_bios_snapshot_restore(section[5], n[5]) ||
		pcsx_pico_mdec_snapshot_restore(section[6], n[6]) ||
		pcsx_pico_io_snapshot_restore(section[7], n[7]) ||
		pcsx_pico_cd_snapshot_restore(section[8], n[8]) ||
		pcsx_pico_cpu_restore(section[0], n[0]) ||
		pcsx_pico_timing_snapshot_restore(section[2], n[2])) rc = cold_close();
	else rc = PCSX_SNAPSHOT_OK;
	restoring = 0;
	return rc;
}
