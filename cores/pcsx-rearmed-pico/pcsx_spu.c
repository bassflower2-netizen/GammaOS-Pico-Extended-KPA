/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "pcsx_spu.h"
#include "pcsx_gpu.h"
#include "pcsx_cd.h"
#include "r3000a.h"
#include "psxmem.h"
#include "psxevents.h"
#include "psxhw.h"
#include "spu.h"
#include "plugins.h"
#include "plugins/dfsound/externals.h"
#include "plugins/dfsound/spu_config.h"
#include "plugins/dfsound/out.h"
#include <assert.h>

/* Use the upstream declarations with exactly the same namespace mapping as
 * the backend compilation. Core SPU callback typedefs above remain intact. */
#include "spu_backend_names.h"
#include "plugins/dfsound/spu.h"
#undef SPUopen
#undef SPUinit
#undef SPUshutdown
#undef SPUclose
#undef SPUconfigure
#undef SPUwriteRegister
#undef SPUreadRegister
#undef SPUregisterCallback
#undef SPUregisterScheduleCb
#undef SPUfreeze
#undef SPUasync
#undef SPUupdate
#undef SPUreadDMAMem
#undef SPUwriteDMAMem
#undef SPUplayADPCMchannel
#undef SPUplayCDDAchannel
#undef SPUsetCDvol
#undef malloc
#undef calloc
#undef free

/* All seven allocations in the pinned, non-threaded SPUinit/SetupStreams.
 * Preflight the complete plan before entering its unchecked allocation sites.
 * The manifest pins those sources; assertions catch a port/build mismatch. */
static const size_t sizes[] = {
	512u * 1024u + 16u, (MAXCHAN + 1u) * sizeof(SPUCHAN), sizeof(REVERBInfo),
	32768u, NSSIZE * 2u * sizeof(int), 44100u * sizeof(uint32_t), 65536u
};
static void *slots[7];
static unsigned freed, allocated;
static int live, busy, fault;
static pcsx_pico_pcm_fn output;
static void *output_ctx;
SPUasync SPU_async;
SPUreadRegister SPU_readRegister;
SPUwriteRegister SPU_writeRegister;
SPUreadDMAMem SPU_readDMAMem;
SPUwriteDMAMem SPU_writeDMAMem;
SPUfreeze SPU_freeze;
SPUplayADPCMchannel SPU_playADPCMchannel;
SPUplayCDDAchannel SPU_playCDDAchannel;
SPUsetCDvol SPU_setCDvol;
int pcsx_pico_spu_state(void)
{
	return busy ? PCSX_SPU_TRANSITION : live ? PCSX_SPU_OPEN : PCSX_SPU_CLOSED;
}

size_t pcsx_pico_spu_bytes(void)
{
	size_t total = 0;
	for (unsigned i = 0; i < 7; i++) total += (sizes[i] + 15u) & ~(size_t)15u;
	return total;
}

void *pcsx_spu_malloc(size_t size)
{
	assert(busy && !live && allocated < 7 && size == sizes[allocated]);
	return slots[allocated++];
}
void *pcsx_spu_calloc(size_t count, size_t size)
{
	void *p;
	assert(!count || size <= (size_t)-1 / count);
	p = pcsx_spu_malloc(count * size);
	memset(p, 0, count * size);
	return p;
}
void pcsx_spu_free(void *ptr)
{
	unsigned i;
	if (!ptr) return;
	for (i = 0; i < 7 && slots[i] != ptr; i++) {}
	assert(busy && !live && i < 7 && !(freed & (1u << i)));
	freed |= 1u << i;
}

static int overlaps(uintptr_t lo, size_t bytes, const void *other, size_t length)
{
	uintptr_t hi = (uintptr_t)other;
	return lo <= hi ? hi - lo < bytes : lo - hi < length;
}
int pcsx_pico_spu_overlaps(const void *ptr, size_t bytes)
{
	return (live || busy) && overlaps((uintptr_t)ptr, bytes, slots[0], pcsx_pico_spu_bytes());
}

static void feed(void *data, int bytes)
{
	if (!live || !busy || data != spu.pSpuBuffer || bytes < 0 || bytes > 32768 || (bytes & 3)) {
		fault = 1; return;
	}
	if (bytes) output(output_ctx, data, (unsigned)bytes / 4u);
}
static int sound_init(void) { return 0; }
static void sound_finish(void) {}
static int sound_busy(void) { return 0; }
static struct out_driver driver = {"pico-callback", sound_init, sound_finish, sound_busy, feed};
struct out_driver *out_current;
void SetupSound(void) { out_current = &driver; }

static int cycle_valid(uint32_t cycle)
{
	int32_t delta = (int32_t)(cycle - spu.cycles_played);
	return delta >= -1536 && delta <= NSSIZE * 768;
}
static int catchup_valid(uint32_t cycle)
{
	int32_t delta = (int32_t)(cycle - spu.cycles_played);
	return delta >= -1536 && delta <= PSXCLK / 4;
}
/* The caller holds busy throughout every synchronous output callback. HLE
 * services may advance more than one normal audio block before dispatch. */
static int advance_audio(unsigned cycle, unsigned flags)
{
	while ((int32_t)(cycle - spu.cycles_played) > NSSIZE * 768) {
		unsigned before = spu.cycles_played;
		pcsx_backend_SPUasync(before + NSSIZE * 768u, 1);
		if ((int32_t)(spu.cycles_played - before) <= 0) { fault = 1; return 0; }
	}
	pcsx_backend_SPUasync(cycle, flags);
	return !fault;
}
static void audio_async(unsigned cycle, unsigned flags)
{
	if (!live || busy || pcsx_pico_gpu_state() == PCSX_GPU_TRANSITION) return;
	if (!catchup_valid(cycle)) { fault = 1; return; }
	busy = 1;
	(void)advance_audio(cycle, flags);
	busy = 0;
}

static int cd_ready(unsigned cycle)
{
	if (!live || busy || pcsx_pico_gpu_state() == PCSX_GPU_TRANSITION) return 0;
	if (!cycle_valid(cycle)) { fault = 1; return 0; }
	return 1;
}
static void cd_xa(xa_decode_t *decoded, unsigned cycle, int start)
{
	if (!decoded || !cd_ready(cycle)) return;
	busy = 1; pcsx_backend_SPUplayADPCMchannel(decoded, cycle, start); busy = 0;
}
static int cd_pcm(short *samples, int bytes, unsigned cycle, int unused)
{
	int rc;
	if (!samples || bytes <= 0 || bytes > 2352 || (bytes & 3) || !cd_ready(cycle)) return -1;
	busy = 1; rc = pcsx_backend_SPUplayCDDAchannel(samples, bytes, cycle, unused); busy = 0;
	return rc;
}
static void cd_volume(unsigned char ll, unsigned char lr, unsigned char rl, unsigned char rr, unsigned cycle)
{
	if (!cd_ready(cycle)) return;
	busy = 1; pcsx_backend_SPUsetCDvol(ll, lr, rl, rr, cycle); busy = 0;
}

int pcsx_pico_spu_open(void *arena, size_t bytes, pcsx_pico_pcm_fn sink, void *ctx)
{
	size_t required = pcsx_pico_spu_bytes(), offset = 0;
	size_t lut_bytes = (1u << (32 - PSXM_SHIFT)) * sizeof(uintptr_t);
	uintptr_t start = (uintptr_t)arena;
	if (live || busy || pcsx_pico_gpu_state() == PCSX_GPU_TRANSITION) return PCSX_SPU_BUSY;
	if (!arena || (start & 15u) || bytes < required || required > (uintptr_t)-1 - start || !sink ||
		psxCpu != &psxInt || !psxRegs.ptrs.psxM || !psxRegs.ptrs.psxH || !psxRegs.ptrs.psxR ||
		!psxRegs.ptrs.memRLUT || !psxRegs.ptrs.memWLUT)
		return PCSX_SPU_ARGUMENT;
	if (overlaps(start, required, psxRegs.ptrs.psxM, 0x210000) ||
		overlaps(start, required, psxRegs.ptrs.psxH, 0x10000) ||
		overlaps(start, required, psxRegs.ptrs.psxR, 0x80000) ||
		overlaps(start, required, psxRegs.ptrs.memRLUT, lut_bytes) ||
		overlaps(start, required, psxRegs.ptrs.memWLUT, lut_bytes) ||
		pcsx_pico_gpu_overlaps(arena, required))
		return PCSX_SPU_ARGUMENT;
	busy = 1; allocated = freed = 0; fault = 0;
	for (unsigned i = 0; i < 7; i++) {
		slots[i] = (uint8_t *)arena + offset;
		offset += (sizes[i] + 15u) & ~(size_t)15u;
	}
	output = sink; output_ctx = ctx;
	memset(&spu_config, 0, sizeof(spu_config));
	spu_config.iVolume = 1024; spu_config.iUseReverb = 1; spu_config.iUseInterpolation = 2;
	pcsx_backend_SPUinit();
	assert(allocated == 7);
	pcsx_backend_SPUregisterCallback(SPUirq);
	pcsx_backend_SPUregisterScheduleCb(SPUschedule);
	spu.cycles_played = psxRegs.cycle;
	pcsx_backend_SPUopen();
	SPU_readRegister = pcsx_backend_SPUreadRegister;
	SPU_writeRegister = pcsx_backend_SPUwriteRegister;
	SPU_readDMAMem = pcsx_backend_SPUreadDMAMem;
	SPU_writeDMAMem = pcsx_backend_SPUwriteDMAMem;
	SPU_freeze = pcsx_backend_SPUfreeze;
	SPU_async = audio_async;
	SPU_playADPCMchannel = cd_xa; SPU_playCDDAchannel = cd_pcm; SPU_setCDvol = cd_volume;
	live = 1; busy = 0;
	return PCSX_SPU_OK;
}

int pcsx_pico_spu_flush(uint32_t cycle)
{
	if (busy || pcsx_pico_gpu_state() == PCSX_GPU_TRANSITION) return PCSX_SPU_BUSY;
	if (!live || !cycle_valid(cycle)) return PCSX_SPU_ARGUMENT;
	audio_async(cycle, 1);
	return fault ? PCSX_SPU_ENGINE : PCSX_SPU_OK;
}
int pcsx_pico_spu_capture(struct SPUFreeze *header, uint16_t **ram, void *extra, uint32_t cycle)
{
	long rc;
	if (busy || pcsx_pico_gpu_state() == PCSX_GPU_TRANSITION) return PCSX_SPU_BUSY;
	if (!live || !header || !ram || !extra || !catchup_valid(cycle)) return PCSX_SPU_ARGUMENT;
	if (fault) return PCSX_SPU_ENGINE;
	busy = 1;
	if (!advance_audio(cycle, 1)) { busy = 0; return PCSX_SPU_ENGINE; }
	rc = pcsx_backend_SPUfreeze(1, header, ram, extra, cycle); busy = 0;
	return rc == 1 && !fault ? PCSX_SPU_OK : PCSX_SPU_ENGINE;
}

int pcsx_pico_spu_close(void)
{
	if (busy || pcsx_pico_cd_live() || pcsx_pico_gpu_state() == PCSX_GPU_TRANSITION) return PCSX_SPU_BUSY;
	if (!live) return PCSX_SPU_OK;
	busy = 1; live = 0;
	psxRegs.interrupt &= ~((1u << PSXINT_SPUDMA) | (1u << PSXINT_SPU_IRQ) | (1u << PSXINT_SPU_UPDATE));
	HW_DMA4_CHCR &= SWAP32(~0x01000000u);
	/* Cancel only this device's DMA completion, preserve other DMA flags. */
	psxHwWriteDmaIcr32((psxHu32(0x10f4) & 0x00ffffffu) | (1u << 28));
	pcsx_backend_SPUshutdown();
	assert(freed == 0x7f);
	SPU_async = NULL; SPU_readRegister = NULL; SPU_writeRegister = NULL;
	SPU_readDMAMem = SPU_writeDMAMem = NULL; SPU_freeze = NULL;
	SPU_playADPCMchannel = NULL; SPU_playCDDAchannel = NULL; SPU_setCDvol = NULL;
	output = NULL; output_ctx = NULL; out_current = NULL;
	schedule_timeslice(&psxRegs);
	busy = 0;
	return PCSX_SPU_OK;
}
