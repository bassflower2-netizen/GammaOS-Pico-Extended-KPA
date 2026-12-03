/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "pcsx_bios.h"
#include "pcsx_gpu.h"
#include "pcsx_spu.h"
#include "pcsx_timing.h"
#include "pcsx_io.h"
#include "pcsx_cd.h"
#include "pcsx_memory.h"
#include "pcsx_runtime.h"
#include "pcsx_state.h"
#include "psxbios.h"
#include "psxinterpreter.h"
#include "../../include/lib/zlib.h"
#include <limits.h>
#include <stddef.h>
#include <stdint.h>

#define FONT_BYTES (64u * 1024u)
static int phase, busy;
int pcsx_backend_bios_capture(void *token);
size_t pcsx_backend_bios_state_bytes(void);
int pcsx_backend_bios_state_check(const void *buffer, size_t bytes);
int pcsx_backend_bios_state_restore(const void *buffer, size_t bytes);
static int mapped(void);
static int state_blocked(void)
{
	return busy || pcsx_pico_runtime_busy() || pcsx_pico_cd_busy() ||
		pcsx_pico_gpu_state() == PCSX_GPU_TRANSITION || pcsx_pico_spu_state() == PCSX_SPU_TRANSITION;
}
int pcsx_pico_bios_capture(void *token)
{
	if (state_blocked() || psxRegs.cpuInRecursion) return PCSX_BIOS_BUSY;
	if (phase != PCSX_BIOS_READY || !Config.HLE || !mapped() ||
		pcsx_pico_memory_state() != PCSX_MEMORY_OPEN || !token || !pcsx_pico_state_live()) return PCSX_BIOS_ARGUMENT;
	return pcsx_backend_bios_capture(token) ? PCSX_BIOS_ENGINE : PCSX_BIOS_OK;
}
size_t pcsx_pico_bios_snapshot_bytes(void) { return pcsx_backend_bios_state_bytes(); }
int pcsx_pico_bios_snapshot_check(const void *buffer, size_t bytes)
{
	if (!buffer || bytes != pcsx_pico_bios_snapshot_bytes() || bytes > (uintptr_t)-1 - (uintptr_t)buffer)
		return PCSX_BIOS_ARGUMENT;
	return pcsx_backend_bios_state_check(buffer, bytes) ? PCSX_BIOS_FORMAT : PCSX_BIOS_OK;
}
int pcsx_pico_bios_snapshot_restore(const void *buffer, size_t bytes)
{
	void *token = NULL;
	if (state_blocked() || pcsx_pico_state_live() || psxRegs.cpuInRecursion) return PCSX_BIOS_BUSY;
	if (phase != PCSX_BIOS_READY || !Config.HLE || !mapped() ||
		pcsx_pico_memory_state() != PCSX_MEMORY_OPEN) return PCSX_BIOS_ARGUMENT;
	if (!buffer || bytes != pcsx_pico_bios_snapshot_bytes() || bytes > (uintptr_t)-1 - (uintptr_t)buffer)
		return PCSX_BIOS_ARGUMENT;
	/* Production read admission leases CPU memory and excludes all live arenas
	 * and transport metadata before any service global can change. */
	if (pcsx_pico_state_begin((void *)buffer, bytes, PCSX_STATE_READ, &token)) return PCSX_BIOS_ARGUMENT;
	int rc = pcsx_pico_bios_snapshot_check(buffer, bytes);
	if (pcsx_pico_state_abort(token)) return PCSX_BIOS_BUSY;
	if (rc) return rc;
	busy = 1;
	rc = pcsx_backend_bios_state_restore(buffer, bytes);
	busy = 0;
	return rc ? PCSX_BIOS_ENGINE : PCSX_BIOS_OK;
}
static struct {
	uint8_t *base;
	size_t used;
	unsigned done;
	int active, failed;
} font;

size_t pcsx_pico_bios_bytes(void) { return FONT_BYTES; }
int pcsx_pico_bios_state(void) { return busy ? PCSX_BIOS_TRANSITION : phase; }

/* The repository's inflater is compiled with MY_ZCALLOC: its defaults resolve
 * here too. There is deliberately no libc-heap fallback outside preparation. */
voidpf zcalloc(voidpf opaque, unsigned items, unsigned size)
{
	size_t n;
	uint8_t *p;
	if (opaque != &font || !font.active || (size && items > (size_t)-1 / size)) return NULL;
	n = (size_t)items * size;
	if (n > FONT_BYTES - font.used) return NULL;
	p = font.base + font.used;
	font.used += (n + 15u) & ~(size_t)15u;
	memset(p, 0, n);
	return p;
}
void zcfree(voidpf opaque, voidpf address)
{
	/* Two complete, synchronous inflations; reclaim the whole bump arena after
 * each stream. Reject an unexpected provider rather than freeing host memory. */
	if (opaque != &font || !font.active || (address &&
		((uintptr_t)address < (uintptr_t)font.base ||
		 (uintptr_t)address - (uintptr_t)font.base >= font.used))) font.failed = 1;
}

/* Only psxbios.c is compiled with uncompress renamed to this font-only bridge.
 * Both compressed inputs are immutable, source-pinned Shinonome font arrays.
 * Bound output to the emulated ROM and verify the full zlib stream/checksum. */
int pcsx_pico_hle_uncompress(Bytef *dst, uLongf *length, const Bytef *src, uLong source_bytes)
{
	static const unsigned offsets[] = {0x66000u, 0x69d68u};
	z_stream stream = {0};
	int rc, end;
	if (!font.active || font.failed || font.done >= 2 || !length || !src || !source_bytes ||
		source_bytes > UINT_MAX || dst != psxRegs.ptrs.psxR + offsets[font.done] ||
		*length != 0x80000u - offsets[font.done]) {
		if (font.active) font.failed = 1;
		return Z_STREAM_ERROR;
	}
	font.used = 0;
	stream.zalloc = zcalloc; stream.zfree = zcfree; stream.opaque = &font;
	stream.next_in = (Bytef *)src; stream.avail_in = (uInt)source_bytes;
	stream.next_out = dst; stream.avail_out = (uInt)*length;
	rc = inflateInit(&stream);
	if (rc == Z_OK) {
		rc = inflate(&stream, Z_FINISH);
		end = inflateEnd(&stream);
		if (rc == Z_STREAM_END && end == Z_OK && !font.failed &&
			stream.total_in == source_bytes && stream.total_out) {
			*length = stream.total_out; font.done++; return Z_OK;
		}
	}
	font.failed = 1;
	return rc == Z_OK || rc == Z_STREAM_END ? Z_DATA_ERROR : rc;
}

static int overlaps(uintptr_t lo, const void *other, size_t length)
{
	uintptr_t hi = (uintptr_t)other;
	return lo <= hi ? hi - lo < FONT_BYTES : lo - hi < length;
}
static int mapped(void)
{
	return psxCpu == &psxInt && psxRegs.ptrs.psxM && psxRegs.ptrs.psxH &&
		psxRegs.ptrs.psxR && psxRegs.ptrs.memRLUT && psxRegs.ptrs.memWLUT;
}

int pcsx_pico_bios_prepare(void *scratch, size_t bytes, unsigned region, unsigned fractional)
{
	uintptr_t start = (uintptr_t)scratch;
	size_t lut_bytes = (1u << (32 - PSXM_SHIFT)) * sizeof(uintptr_t);
	int ok;
	if (phase || busy || pcsx_pico_io_live() || pcsx_pico_cd_live() || pcsx_pico_gpu_state() != PCSX_GPU_CLOSED ||
		pcsx_pico_spu_state() != PCSX_SPU_CLOSED) return PCSX_BIOS_BUSY;
	if (!mapped() || !scratch || (start & 15u) || bytes < FONT_BYTES ||
		FONT_BYTES > (uintptr_t)-1 - start || region > PSX_TYPE_PAL || fractional > 1u)
		return PCSX_BIOS_ARGUMENT;
	if (overlaps(start, psxRegs.ptrs.psxM, 0x210000) ||
		overlaps(start, psxRegs.ptrs.psxH, 0x10000) ||
		overlaps(start, psxRegs.ptrs.psxR, 0x80000) ||
		overlaps(start, psxRegs.ptrs.memRLUT, lut_bytes) ||
		overlaps(start, psxRegs.ptrs.memWLUT, lut_bytes) ||
		overlaps(start, &psxRegs, sizeof(psxRegs)) || overlaps(start, &Config, sizeof(Config)))
		return PCSX_BIOS_ARGUMENT;
	busy = 1;
	memset(&psxRegs, 0, offsetof(psxRegisters, ptrs));
	memset(psxRegs.ptrs.psxM, 0, 0x200000);
	memset(psxRegs.ptrs.psxM + 0x200000, 0xff, 0x10000);
	memset(psxRegs.ptrs.psxH, 0, 0x10000);
	memset(psxRegs.ptrs.psxR, 0, 0x80000);
	Config.Cpu = CPU_INTERPRETER; Config.HLE = 1;
	Config.cycle_multiplier = CYCLE_MULT_DEFAULT;
	psxRegs.CP0.n.SR = (0x10600000u | (1u << 30)) & ~(1u << 22);
	psxRegs.CP0.n.PRid = 2;
	psxCpu->Reset(); psxCpu->ApplyConfig();
	/* A previous program may have left cached RAM writes isolated. Reset the
	 * real mapper too; changing SR alone does not reconstruct its write LUT. */
	psxMemOnIsolate(0);
	if (pcsx_pico_timing_reset(region, fractional)) {
		Config.HLE = 0; busy = 0; return PCSX_BIOS_ENGINE;
	}
	font.base = scratch; font.used = font.done = 0; font.failed = 0; font.active = 1;
	psxBiosInit();
	ok = !font.failed && font.done == 2;
	memset(&font, 0, sizeof(font)); /* release caller scratch, including on failure */
	if (ok) phase = PCSX_BIOS_PREPARED;
	else { psxBiosResetTables(); Config.HLE = 0; }
	busy = 0;
	return ok ? PCSX_BIOS_OK : PCSX_BIOS_ENGINE;
}

int pcsx_pico_bios_boot_state(void)
{
	if (busy || pcsx_pico_gpu_state() == PCSX_GPU_TRANSITION ||
		pcsx_pico_spu_state() == PCSX_SPU_TRANSITION) return PCSX_BIOS_BUSY;
	if (phase != PCSX_BIOS_PREPARED || !Config.HLE || !mapped() ||
		pcsx_pico_gpu_state() != PCSX_GPU_OPEN || pcsx_pico_spu_state() != PCSX_SPU_OPEN)
		return PCSX_BIOS_ARGUMENT;
	busy = 1;
	psxBiosSetupBootState();
	phase = PCSX_BIOS_READY; busy = 0;
	return PCSX_BIOS_OK;
}

int pcsx_pico_bios_close(void)
{
	if (busy || pcsx_pico_io_live() || pcsx_pico_cd_live() || pcsx_pico_gpu_state() != PCSX_GPU_CLOSED ||
		pcsx_pico_spu_state() != PCSX_SPU_CLOSED) return PCSX_BIOS_BUSY;
	if (phase) { psxBiosShutdown(); psxBiosResetTables(); }
	Config.HLE = 0; phase = PCSX_BIOS_CLOSED;
	return PCSX_BIOS_OK;
}
