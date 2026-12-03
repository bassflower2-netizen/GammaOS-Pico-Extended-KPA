/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "pcsx_gpu.h"
#include "pcsx_spu.h"
#include "pcsx_cd.h"
#include "r3000a.h"
#include "psxmem.h"
#include "psxhw.h"
#include "psxevents.h"
#include "psxcounters.h"
#include "gpu.h"
#include "frontend/plugin_lib.h"
#include <assert.h>
#include "gpu_backend_names.h"
#include "plugins/gpulib/gpu.h"
#undef GPUinit
#undef GPUshutdown
#undef GPUwriteDataMem
#undef GPUdmaChain
#undef GPUwriteData
#undef GPUreadDataMem
#undef GPUreadData
#undef GPUreadStatus
#undef GPUwriteStatus
#undef GPUfreeze
#undef GPUopen
#undef GPUclose
#undef GPUvBlank
#undef GPUgetScreenInfo
#undef GPUrearmedCallbacks

#define VRAM_DATA_BYTES (1024u * 512u * 2u * 2u)
#define VRAM_WORK_BYTES (VRAM_DATA_BYTES + 4096u)
static int live, busy, fault;
static unsigned maps, unmaps, out_w, out_h;
static uint8_t *workspace;
static pcsx_pico_video_fn output;
static void *output_ctx;
static struct rearmed_cbs callbacks;
GPUreadStatus GPU_readStatus;
GPUreadData GPU_readData;
GPUreadDataMem GPU_readDataMem;
GPUwriteData GPU_writeData;
GPUwriteDataMem GPU_writeDataMem;
GPUwriteStatus GPU_writeStatus;
GPUdmaChain GPU_dmaChain;
GPUfreeze GPU_freeze;
GPUvBlank GPU_vBlank;
GPUgetScreenInfo GPU_getScreenInfo;

size_t pcsx_pico_gpu_bytes(void) { return VRAM_WORK_BYTES; }
int pcsx_pico_gpu_state(void)
{ return busy ? PCSX_GPU_TRANSITION : live ? PCSX_GPU_OPEN : PCSX_GPU_CLOSED; }
static int overlaps(uintptr_t lo, size_t n, const void *other, size_t length)
{
	uintptr_t hi = (uintptr_t)other;
	return lo <= hi ? hi - lo < n : lo - hi < length;
}
int pcsx_pico_gpu_overlaps(const void *ptr, size_t bytes)
{
	return (live || busy) && overlaps((uintptr_t)ptr, bytes, workspace, VRAM_WORK_BYTES);
}
static void *map_vram(unsigned size)
{
	assert(busy && !live && maps == 0 && size == VRAM_WORK_BYTES);
	maps++;
	return workspace;
}
static void unmap_vram(void *ptr, unsigned size)
{
	assert(busy && !live && maps == 1 && unmaps == 0 && ptr == workspace && size == VRAM_WORK_BYTES);
	unmaps++;
}
static int video_open(void) { return 0; }
static void video_close(void) {}
static void video_mode(int w, int h, int raw_w, int raw_h, int bpp)
{
	(void)raw_w; (void)raw_h;
	if (w < 1 || w > 1024 || h < 1 || h > 512 || (bpp != 16 && bpp != 24)) {
		fault = 1; return;
	}
	out_w = (unsigned)w; out_h = (unsigned)h;
}
static void video_flip(const void *vram, int offset, int bgr24,
	int x, int y, int w, int h, int changed)
{
	struct pcsx_pico_frame frame;
	size_t end;
	(void)changed;
	if (!busy || !output || offset < 0 || (bgr24 != 0 && bgr24 != 1) ||
		x < 0 || y < 0 || w < 1 || h < 1 || w > 1024 || h > 512 ||
		(unsigned)x > out_w || (unsigned)w > out_w - (unsigned)x ||
		(unsigned)y > out_h || (unsigned)h > out_h - (unsigned)y) {
		fault = 1; return;
	}
	memset(&frame, 0, sizeof(frame));
	frame.stride_bytes = 2048; frame.bgr24 = (unsigned)bgr24;
	frame.x = (unsigned)x; frame.y = (unsigned)y; frame.w = (unsigned)w; frame.h = (unsigned)h;
	frame.output_w = out_w; frame.output_h = out_h;
	if (vram) {
		end = (size_t)offset + (size_t)(h - 1) * 2048u + (size_t)w * (bgr24 ? 3u : 2u);
		if (vram != gpu.vram || end > VRAM_DATA_BYTES) { fault = 1; return; }
		frame.pixels = (const uint8_t *)vram + offset;
		frame.available = VRAM_DATA_BYTES - (size_t)offset;
	}
	output(output_ctx, &frame);
}
static void vblank(int entering, int field)
{
	if (!live || busy || pcsx_pico_spu_state() == PCSX_SPU_TRANSITION) return;
	busy = 1; pcsx_backend_GPUvBlank(entering, field); busy = 0;
}

int pcsx_pico_gpu_open(void *arena, size_t bytes, pcsx_pico_video_fn sink, void *ctx)
{
	uintptr_t start = (uintptr_t)arena;
	size_t lut_bytes = (1u << (32 - PSXM_SHIFT)) * sizeof(uintptr_t);
	if (live || busy || pcsx_pico_spu_state() == PCSX_SPU_TRANSITION) return PCSX_GPU_BUSY;
	if (!arena || (start & 63u) || bytes < VRAM_WORK_BYTES || VRAM_WORK_BYTES > (uintptr_t)-1 - start || !sink ||
		psxCpu != &psxInt || !psxRegs.ptrs.psxM || !psxRegs.ptrs.psxH || !psxRegs.ptrs.psxR ||
		!psxRegs.ptrs.memRLUT || !psxRegs.ptrs.memWLUT)
		return PCSX_GPU_ARGUMENT;
	if (overlaps(start, VRAM_WORK_BYTES, psxRegs.ptrs.psxM, 0x210000) ||
		overlaps(start, VRAM_WORK_BYTES, psxRegs.ptrs.psxH, 0x10000) ||
		overlaps(start, VRAM_WORK_BYTES, psxRegs.ptrs.psxR, 0x80000) ||
		overlaps(start, VRAM_WORK_BYTES, psxRegs.ptrs.memRLUT, lut_bytes) ||
		overlaps(start, VRAM_WORK_BYTES, psxRegs.ptrs.memWLUT, lut_bytes) ||
		pcsx_pico_spu_overlaps(arena, VRAM_WORK_BYTES))
		return PCSX_GPU_ARGUMENT;
	busy = 1; workspace = arena; maps = unmaps = out_w = out_h = 0; fault = 0;
	output = sink; output_ctx = ctx;
	memset(workspace, 0, VRAM_WORK_BYTES); memset(&gpu, 0, sizeof(gpu));
	memset(&callbacks, 0, sizeof(callbacks));
	callbacks.pl_vout_open = video_open; callbacks.pl_vout_close = video_close;
	callbacks.pl_vout_set_mode = video_mode; callbacks.pl_vout_flip = video_flip;
	callbacks.mmap = map_vram; callbacks.munmap = unmap_vram;
	callbacks.gpu_state_change = gpu_state_change;
	callbacks.gpu_frame_count = &frame_counter; callbacks.gpu_hcnt = &hSyncCount;
	callbacks.screen_centering_type = C_MANUAL; callbacks.screen_centering_type_default = C_MANUAL;
	callbacks.gpu_neon.allow_interlace = 1; callbacks.dithering = 1;
	if (pcsx_backend_GPUinit() != 0) { busy = 0; output = NULL; workspace = NULL; return PCSX_GPU_ENGINE; }
	pcsx_backend_GPUrearmedCallbacks(&callbacks);
	assert(maps == 1 && gpu.vram == (uint16_t *)(workspace + 4096u));
	/* Prime display intersection after callbacks install the frame counters.
	 * Otherwise a single-buffer game can miss dirty updates at (0,0). */
	pcsx_backend_GPUwriteStatus(0x05000000u);
	GPU_readStatus = pcsx_backend_GPUreadStatus; GPU_readData = pcsx_backend_GPUreadData;
	GPU_readDataMem = pcsx_backend_GPUreadDataMem; GPU_writeData = pcsx_backend_GPUwriteData;
	GPU_writeDataMem = pcsx_backend_GPUwriteDataMem; GPU_writeStatus = pcsx_backend_GPUwriteStatus;
	GPU_dmaChain = pcsx_backend_GPUdmaChain; GPU_freeze = pcsx_backend_GPUfreeze;
	GPU_getScreenInfo = pcsx_backend_GPUgetScreenInfo; GPU_vBlank = vblank;
	pcsx_backend_GPUopen(NULL, NULL, NULL);
	live = 1; busy = 0;
	if (fault) { pcsx_pico_gpu_close(); return PCSX_GPU_ENGINE; }
	return PCSX_GPU_OK;
}

int pcsx_pico_gpu_present(void)
{
	if (busy || pcsx_pico_spu_state() == PCSX_SPU_TRANSITION) return PCSX_GPU_BUSY;
	if (!live) return PCSX_GPU_ARGUMENT;
	gpu.state.fb_dirty_display_area = 1;
	vblank(1, frame_counter & 1u);
	return fault ? PCSX_GPU_ENGINE : PCSX_GPU_OK;
}
int pcsx_pico_gpu_capture(struct GPUFreeze *header, uint16_t **vram)
{
	long rc;
	if (busy || pcsx_pico_spu_state() == PCSX_SPU_TRANSITION || gpu.cmd_len || gpu.dma.h) return PCSX_GPU_BUSY;
	if (!live || !header || !vram) return PCSX_GPU_ARGUMENT;
	busy = 1; header->ulFreezeVersion = 1;
	rc = pcsx_backend_GPUfreeze(1, header, vram); busy = 0;
	return rc == 1 && !fault ? PCSX_GPU_OK : PCSX_GPU_ENGINE;
}

int pcsx_pico_gpu_close(void)
{
	if (busy || pcsx_pico_cd_live() || pcsx_pico_spu_state() == PCSX_SPU_TRANSITION) return PCSX_GPU_BUSY;
	if (!live) return PCSX_GPU_OK;
	busy = 1; live = 0;
	psxRegs.interrupt &= ~(1u << PSXINT_GPUDMA);
	HW_DMA2_CHCR &= SWAP32(~0x01000000u);
	psxHwWriteDmaIcr32((psxHu32(0x10f4) & 0x00ffffffu) | (1u << 26));
	/* Finish command/VRAM bookkeeping while the workspace is still mapped. */
	pcsx_backend_GPUwriteStatus(0x01000000u);
	pcsx_backend_GPUclose(); pcsx_backend_GPUshutdown();
	assert(unmaps == 1);
	memset(&gpu, 0, sizeof(gpu));
	GPU_readStatus = GPU_readData = NULL; GPU_readDataMem = GPU_writeDataMem = NULL;
	GPU_writeData = GPU_writeStatus = NULL; GPU_dmaChain = NULL; GPU_freeze = NULL;
	GPU_getScreenInfo = NULL; GPU_vBlank = NULL;
	workspace = NULL; output = NULL; output_ctx = NULL;
	schedule_timeslice(&psxRegs); busy = 0;
	return PCSX_GPU_OK;
}
