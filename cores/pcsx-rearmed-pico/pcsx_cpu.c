/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "pcsx_cpu.h"
#include "pcsx_state.h"
#include "pcsx_memory.h"
#include "pcsx_runtime.h"
#include "pcsx_gpu.h"
#include "pcsx_spu.h"
#include "pcsx_bios.h"
#include "pcsx_cd.h"
#include "pcsx_cache.h"
#include "r3000a.h"
#include "psxevents.h"
#include "psxcounters.h"
#include <limits.h>
#include <string.h>

int pcsx_backend_cpu_bound(void);
int pcsx_backend_cpu_restore(const void *prefix, const void *config, const void *cache);
int pcsx_backend_cpu_overlaps(const void *ptr, size_t bytes);
static int restoring;
static int blocked(void)
{
	return restoring || pcsx_pico_runtime_busy() || pcsx_pico_cd_busy() || psxRegs.cpuInRecursion ||
		pcsx_pico_gpu_state() == PCSX_GPU_TRANSITION || pcsx_pico_spu_state() == PCSX_SPU_TRANSITION ||
		pcsx_pico_bios_state() == PCSX_BIOS_TRANSITION;
}
int pcsx_pico_cpu_overlaps(const void *ptr, size_t bytes)
{
	uintptr_t x = (uintptr_t)ptr, y = (uintptr_t)&restoring;
	return (bytes && (x <= y ? y - x < bytes : x - y < sizeof(restoring))) ||
		pcsx_backend_cpu_overlaps(ptr, bytes);
}
#define PREFIX offsetof(psxRegisters, ptrs)
typedef char cpu_native_words[(sizeof(int) == 4 && sizeof(frame_counter) == 4) ? 1 : -1];
typedef char cpu_event_slots[(PSXINT_COUNT < 20) ? 1 : -1];
size_t pcsx_pico_cpu_snapshot_bytes(void) { return PREFIX + sizeof(Config) + sizeof(frame_counter); }
static int terminated(const char *p, size_t n)
{
	for (size_t i = 0; i < n; i++) if (!p[i]) return 1;
	return 0;
}
static int config_ok(const PcsxConfig *c)
{
	/* This is the native HLE/interpreter profile. Text fields are bounded
	 * inert settings, never instructions to open a desktop plugin or BIOS. */
#define TEXT(member) if (!terminated(c->member, sizeof(c->member))) return 0
	TEXT(Gpu); TEXT(Spu); TEXT(Sio1); TEXT(Mcd1); TEXT(Mcd2);
	TEXT(BiosDir); TEXT(PluginsDir); TEXT(PatchesDir);
#undef TEXT
	for (unsigned i = 0; i < PSX_REGION_COUNT; i++)
		if (!terminated(c->Bios[i], sizeof(c->Bios[i]))) return 0;
#define BOOL(member) if (c->member > 1) return 0
	BOOL(Xa); BOOL(Mdec); BOOL(PsxAuto); BOOL(Cdda); BOOL(CHD_Precache);
	BOOL(HLE); BOOL(PsxStdOut); BOOL(PsxStdIn); BOOL(icache_emulation);
	BOOL(DisableStalls); BOOL(PreciseExceptions); BOOL(TurboCD);
	BOOL(hacks.cdr_read_timing); BOOL(hacks.gpu_slow_list_walking);
	BOOL(hacks.gpu_centering); BOOL(hacks.dualshock_init_analog);
	BOOL(hacks.fractional_Framerate); BOOL(hacks.f1); BOOL(hacks.alt_flip);
	BOOL(hacks.drc_no_thread); BOOL(hacks.needs_interlace);
#undef BOOL
	if (c->HLE != 1 || c->Cpu != CPU_INTERPRETER || c->PsxStdOut || c->PsxStdIn || c->CHD_Precache ||
		c->SlowBoot > 2 || c->PsxType > PSX_TYPE_PAL || c->PsxRegion >= PSX_REGION_COUNT ||
		c->GpuListWalking < -1 || c->GpuListWalking > 1 ||
		c->FractionalFramerate < -1 || c->FractionalFramerate > 1 ||
		c->AlternativeFlip < -1 || c->AlternativeFlip > 1) return 0;
	/* intApplyConfig multiplies signed ints by 0x10000 and requires at least
	 * one whole cycle per instruction. Check both choices before arithmetic. */
	if (c->cycle_multiplier < 100 || c->cycle_multiplier > INT_MAX / 0x10000 ||
		(c->cycle_multiplier_override && (c->cycle_multiplier_override < 100 ||
		 c->cycle_multiplier_override > INT_MAX / 0x10000)) ||
		c->gpu_timing_override < 0 || c->gpu_timing_override > PSXCLK * 2) return 0;
	return 1;
}
static int cpu_ok(const psxRegisters *r, const PcsxConfig *c)
{
	unsigned exception = (r->CP0.n.Cause >> 2) & 31u;
	int mult = c->cycle_multiplier_override && c->cycle_multiplier == CYCLE_MULT_DEFAULT ?
		c->cycle_multiplier_override : c->cycle_multiplier;
	if (r->GPR.r[0] || (r->pc & 3u) || r->stop > 1 || r->branchSeen > R3000A_BRANCH_TAKEN || r->branching ||
		r->dloadSel > 1 || r->dloadReg[0] || r->dloadReg[1] || r->dloadVal[0] || r->dloadVal[1] ||
		r->biosFuncsHooked || r->cpuInRecursion || r->unused || r->unused2 || r->subCycle > 0xffffu ||
		r->subCycleStep != (uint32_t)(0x10000 * mult / 100)) return 0;
	/* Native exception generation permits Int or AdEL..Ov and SW/HW IRQs.
	 * SR, writable CP0 registers, EPC/BadVAddr, GPR/GTE words and the last
	 * opcode remain guest data, not invented host enums or address ranges. */
	if ((r->CP0.n.Cause & ~0xf000077cu) || (r->CP0.n.Cause >> 30) == 1 ||
		(exception && (exception < R3000E_AdEL || exception > R3000E_Ov))) return 0;
	if (r->biosBranchCheck != UINT32_MAX && (r->biosBranchCheck & ~0xa01ffffcu)) return 0;
	if (r->interrupt & ~((1u << PSXINT_COUNT) - 1u) || !(r->interrupt & (1u << PSXINT_RCNT)) ||
		r->psxNextCounter > INT32_MAX || r->event_cycles[PSXINT_RCNT] != r->psxNextsCounter + r->psxNextCounter ||
		r->intCycle[PSXINT_RCNT].sCycle != r->psxNextsCounter ||
		r->intCycle[PSXINT_RCNT].cycle != r->psxNextCounter) return 0;
	int32_t next = (int32_t)(r->next_interupt - r->cycle);
	if (next < -PSXCLK / 4 || next > PSXCLK) return 0;
	for (unsigned i = 0; i < 20; i++) {
		if (i >= PSXINT_COUNT) {
			if (r->event_cycles[i] || r->intCycle[i].cycle || r->intCycle[i].sCycle) return 0;
		} else if (r->interrupt & (1u << i)) {
			uint32_t delay = r->intCycle[i].cycle, start = r->intCycle[i].sCycle;
			if (delay > INT32_MAX || r->event_cycles[i] != start + delay ||
				(uint64_t)(uint32_t)(r->cycle - start) > (uint64_t)delay + PSXCLK / 4u) return 0;
			/* Match schedule_timeslice: overdue work is serviced by irq_test,
			 * which may leave conservative early next_interupt values behind.
			 * A future timeslice must never skip a future pending event. */
			int32_t left = (int32_t)(r->event_cycles[i] - r->cycle);
			if (left > 0 && next > left) return 0;
		}
	}
	/* Completed GTE/mul/div/GPU busy stamps and inactive event slots can be
	 * ancient across clock wrap; do not mistake them for pending work. Their
	 * device/HW compatibility belongs to the complete-machine coordinator. */
	return 1;
}
int pcsx_pico_cpu_snapshot_check(const void *buffer, size_t bytes)
{
	psxRegisters cpu;
	PcsxConfig config;
	if (!buffer || bytes != pcsx_pico_cpu_snapshot_bytes() ||
		bytes > (uintptr_t)-1 - (uintptr_t)buffer) return PCSX_CPU_ARGUMENT;
	memcpy(&cpu, buffer, PREFIX);
	memcpy(&config, (const uint8_t *)buffer + PREFIX, sizeof(config));
	return config_ok(&config) && cpu_ok(&cpu, &config) ? PCSX_CPU_OK : PCSX_CPU_FORMAT;
}
int pcsx_pico_cpu_section_check(const void *buffer, size_t bytes)
{
	const uint8_t *p = buffer;
	size_t prefix = pcsx_pico_cpu_snapshot_bytes();
	if (!buffer || bytes != prefix + PCSX_CACHE_BYTES || bytes > (uintptr_t)-1 - (uintptr_t)buffer)
		return PCSX_CPU_ARGUMENT;
	int rc = pcsx_pico_cpu_snapshot_check(buffer, prefix);
	if (rc) return rc;
	if (pcsx_pico_cache_check(p + prefix, PCSX_CACHE_BYTES)) return PCSX_CPU_FORMAT;
	if (!p[PREFIX + offsetof(PcsxConfig, icache_emulation)])
		for (size_t i = 0; i < PCSX_CACHE_BYTES; i++)
			if (p[prefix + i] != 0xff) return PCSX_CPU_FORMAT;
	return PCSX_CPU_OK;
}
int pcsx_pico_cpu_capture(void *token)
{
	if (blocked()) return PCSX_CPU_BUSY;
	if (!token || !pcsx_pico_state_live() || !pcsx_pico_memory_bound() ||
		psxCpu != &psxInt || !config_ok(&Config) || !cpu_ok(&psxRegs, &Config) ||
		!pcsx_backend_cpu_bound()) return PCSX_CPU_ARGUMENT;
	if (SaveFuncs.write(token, &psxRegs, PREFIX) != (int)PREFIX ||
		SaveFuncs.write(token, &Config, sizeof(Config)) != (int)sizeof(Config) ||
		SaveFuncs.write(token, &frame_counter, sizeof(frame_counter)) != (int)sizeof(frame_counter))
		return PCSX_CPU_ENGINE;
	return PCSX_CPU_OK;
}
int pcsx_pico_cpu_restore(const void *buffer, size_t bytes)
{
	const uint8_t *p = buffer;
	const size_t prefix = pcsx_pico_cpu_snapshot_bytes();
	uint32_t frame;
	void *token = NULL;
	if (blocked() || pcsx_pico_state_live()) return PCSX_CPU_BUSY;
	if (!buffer || bytes != prefix + PCSX_CACHE_BYTES || bytes > (uintptr_t)-1 - (uintptr_t)buffer ||
		!pcsx_pico_memory_bound()) return PCSX_CPU_ARGUMENT;
	if (pcsx_pico_state_begin((void *)buffer, bytes, PCSX_STATE_READ, &token)) return PCSX_CPU_ARGUMENT;
	int rc = pcsx_pico_cpu_section_check(buffer, bytes);
	if (pcsx_pico_state_abort(token)) return PCSX_CPU_BUSY;
	if (rc) return rc;
	memcpy(&frame, p + prefix - sizeof(frame), sizeof(frame));
	restoring = 1;
	/* The native operation checks its fixed dispatch binding before the first
	 * write, then uses only infallible owned copies/rebind/notifications. */
	rc = pcsx_backend_cpu_restore(buffer, p + PREFIX, p + prefix);
	if (!rc) frame_counter = frame;
	restoring = 0;
	return rc ? PCSX_CPU_ARGUMENT : PCSX_CPU_OK;
}
