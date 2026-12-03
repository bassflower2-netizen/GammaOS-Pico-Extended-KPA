/* SPDX-License-Identifier: GPL-2.0-or-later
 * Original BIOS-free MIPS graphics/sound program and original texture data. */
#include "pcsx_gpu.h"
#include "pcsx_memory.h"
#include "pcsx_spu.h"
#include "pcsx_exe.h"
#include "pcsx_timing.h"
#include "pcsx_state.h"
#include "pcsx_cpu.h"
#include "probe_services.h"
#include "../../emu/gba/fat_wr.h"
#include "r3000a.h"
#include "psxmem.h"
#include "psxhw.h"
#include "psxevents.h"
#include "psxcounters.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct video_capture {
	uint16_t pixels[1024 * 512];
	unsigned calls, w, h, bgr24, rejections;
	uint8_t first_bytes[6];
	void *arena, *spu_arena;
	size_t bytes, spu_bytes;
	fat_file *file;
	const uint8_t *state;
	size_t state_bytes;
};
static void put32(uint8_t *p, u32 v)
{ p[0] = (u8)v; p[1] = (u8)(v >> 8); p[2] = (u8)(v >> 16); p[3] = (u8)(v >> 24); }
static void frame_output(void *ctx, const struct pcsx_pico_frame *f)
{
	struct video_capture *p = ctx;
	psxRegisters old = psxRegs;
	PcsxConfig config = Config;
	assert(f && f->w && f->h && f->output_w <= 1024 && f->output_h <= 512);
	p->calls++; p->w = f->output_w; p->h = f->output_h; p->bgr24 = f->bgr24;
	memset(p->pixels, 0, sizeof(p->pixels)); memset(p->first_bytes, 0, sizeof(p->first_bytes));
	if (f->pixels) {
		assert((size_t)(f->h - 1) * f->stride_bytes + f->w * (f->bgr24 ? 3u : 2u) <= f->available);
		memcpy(p->first_bytes, f->pixels, sizeof(p->first_bytes));
		if (!f->bgr24)
			for (unsigned y = 0; y < f->h; y++)
				memcpy(p->pixels + (f->y + y) * 1024 + f->x,
					f->pixels + y * f->stride_bytes, f->w * 2u);
	}
	assert(pcsx_pico_gpu_present() == PCSX_GPU_BUSY);
	assert(pcsx_pico_gpu_close() == PCSX_GPU_BUSY);
	assert(pcsx_pico_memory_close() == PCSX_MEMORY_BUSY);
	assert(pcsx_pico_gpu_open(p->arena, p->bytes, frame_output, p) == PCSX_GPU_BUSY);
	assert(pcsx_pico_spu_close() == PCSX_SPU_BUSY);
	assert(pcsx_pico_spu_flush(psxRegs.cycle) == PCSX_SPU_BUSY);
	assert(pcsx_pico_spu_open(p->spu_arena, p->spu_bytes, NULL, NULL) == PCSX_SPU_BUSY);
	assert(pcsx_pico_timing_reset(0, 0) < 0 && pcsx_pico_timing_restore() < 0);
	assert(pcsx_pico_boot_exe(p->file, 0, 0) == PS1_EXE_ARGUMENT);
	assert(pcsx_pico_gpu_snapshot_capture(NULL) == PCSX_GPU_BUSY);
	assert(pcsx_pico_cpu_restore(NULL, 0) == PCSX_CPU_BUSY);
	assert(pcsx_pico_gpu_snapshot_restore(p->state, p->state_bytes) == PCSX_GPU_BUSY);
	assert(!memcmp(&old, &psxRegs, sizeof(old)) && !memcmp(&config, &Config, sizeof(config)));
	p->rejections += 11;
}
struct audio_capture { unsigned frames, nonzero; };
static void audio_output(void *ctx, const int16_t *samples, unsigned frames)
{
	struct audio_capture *p = ctx;
	p->frames += frames;
	for (unsigned i = 0; i < frames * 2; i++) p->nonzero += samples[i] != 0;
}
static void emit(uint8_t *data, unsigned *n, u32 op)
{
	assert(*n < 256); put32(data + PS1_EXE_HEADER_BYTES + (*n)++ * 4, op);
}
static void emit_write(uint8_t *data, unsigned *n, unsigned reg, u32 value, int half)
{
	emit(data, n, 0x3c090000u | (value >> 16));
	emit(data, n, 0x35290000u | (value & 0xffffu));
	emit(data, n, (half ? 0xa5090000u : 0xad090000u) | reg);
}
static void program(fat_vol *vol, fat_file *file)
{
	uint8_t data[PS1_EXE_HEADER_BYTES + 1024] = {0};
	unsigned n = 0;
	const u32 gp1[] = {0x08000001u, 0x06c60260u, 0x07040010u, 0x05000000u};
	const u32 gp0[] = {0xe1000000u, 0xe3000000u, 0xe407ffffu,
		0x020000ffu, 0, (240u << 16) | 320u,
		0x6000ff00u, (16u << 16) | 16u, (24u << 16) | 32u,
		0x20ff0000u, (16u << 16) | 80u, (16u << 16) | 112u, (48u << 16) | 80u};
	const u16 adpcm[] = {0x0704, 0xef17, 0xdc24, 0xef17, 0xdc24, 0xef17, 0xdc24, 0xef17};
	const u16 sound[][2] = {{0x1d80,0x3fff},{0x1d82,0x3fff},{0x1c00,0x3fff},{0x1c02,0x1fff},
		{0x1c04,0x1000},{0x1c06,0x200},{0x1c08,0x000f},{0x1c0a,0x1fc0},
		{0x1c0e,0x200},{0x1daa,0xc000},{0x1d88,1}};
	memcpy(data, "PS-X EXE", 8); put32(data + 0x10, 0x80010000u);
	put32(data + 0x18, 0x80010000u); put32(data + 0x1c, 1024);
	emit(data, &n, 0x3c081f80u); /* t0 = hardware base */
	for (unsigned i = 0; i < sizeof(gp1)/sizeof(gp1[0]); i++) emit_write(data, &n, 0x1814, gp1[i], 0);
	for (unsigned i = 0; i < sizeof(gp0)/sizeof(gp0[0]); i++) emit_write(data, &n, 0x1810, gp0[i], 0);
	emit_write(data, &n, 0x1da6, 0x200, 1);
	for (unsigned i = 0; i < 8; i++) emit_write(data, &n, 0x1da8, adpcm[i], 1);
	for (unsigned i = 0; i < sizeof(sound)/sizeof(sound[0]); i++) emit_write(data, &n, sound[i][0], sound[i][1], 1);
	emit_write(data, &n, 0x1814, 0x03000000u, 0); /* display on */
	emit(data, &n, 0x3410beefu); emit(data, &n, 0x1000ffffu); emit(data, &n, 0);
	assert(!fat_wr_put(vol, "/roms/ps1", "VIDEO.EXE", data, sizeof(data)));
	assert(!fat_open(vol, "/roms/ps1/VIDEO.EXE", file));
}
static void gp0(u32 value) { psxMemWrite32(&psxRegs, 0x1f801810, value); }
static void gp1(u32 value) { psxMemWrite32(&psxRegs, 0x1f801814, value); }
static u16 pixel(const struct video_capture *v, unsigned x, unsigned y)
{ return v->pixels[y * 1024 + x] & 0x7fff; }
static void snapshot_capture(uint8_t *record, size_t bytes)
{
	void *token = NULL; size_t used = 123;
	assert(!pcsx_pico_state_begin(record, bytes, PCSX_STATE_WRITE, &token));
	assert(pcsx_pico_gpu_snapshot_restore(record, bytes) == PCSX_GPU_BUSY);
	assert(!pcsx_pico_gpu_snapshot_capture(token));
	assert(!pcsx_pico_state_finish(token, &used) && used == bytes);
	assert(!pcsx_pico_gpu_snapshot_check(record, bytes));
}
static void snapshot_rejections(uint8_t *record, uint8_t *work, uint8_t *current, size_t bytes)
{
	const struct { size_t offset; uint32_t value; } bad[] = {
		{offsetof(GPUFreeze_t, ulFreezeVersion), 2},
		{offsetof(GPUFreeze_t, ulStatus), 1u << 27},
		{offsetof(GPUFreeze_t, ulControl) + 20u * 4u, 1},
		{offsetof(GPUFreeze_t, ulControl) + 3u * 4u, 0x08000000u},
		{offsetof(GPUFreeze_t, ulControl) + 0xe1u * 4u, 0xe2000000u},
	};
	snapshot_capture(current, bytes);
	for (unsigned i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
		memcpy(work, record, bytes); memcpy(work + bad[i].offset, &bad[i].value, 4);
		psxRegisters before = psxRegs; PcsxConfig config = Config;
		assert(pcsx_pico_gpu_snapshot_check(work, bytes) == PCSX_GPU_FORMAT);
		assert(pcsx_pico_gpu_snapshot_restore(work, bytes) == PCSX_GPU_FORMAT);
		assert(!memcmp(&before, &psxRegs, sizeof(before)) && !memcmp(&config, &Config, sizeof(config)));
		snapshot_capture(work, bytes); assert(!memcmp(work, current, bytes));
	}
}
static void snapshot_pending(uint8_t *work, size_t bytes)
{
	void *token = NULL; size_t used = 123;
	psxRegisters before = psxRegs;
	assert(pcsx_pico_gpu_snapshot_restore(work, bytes) == PCSX_GPU_BUSY);
	assert(!pcsx_pico_state_begin(work, bytes, PCSX_STATE_WRITE, &token));
	assert(pcsx_pico_gpu_snapshot_capture(token) == PCSX_GPU_BUSY);
	assert(!pcsx_pico_state_finish(token, &used) && !used);
	assert(!memcmp(&before, &psxRegs, sizeof(before)));
}

void pcsx_probe_gpu_test(fat_vol *vol)
{
	size_t bytes = pcsx_pico_gpu_bytes(), spu_bytes = pcsx_pico_spu_bytes();
	uint8_t *raw = malloc(bytes + 128), *spu_raw = malloc(spu_bytes + 32);
	struct video_capture *v = calloc(1, sizeof(*v));
	struct audio_capture audio = {0};
	uint16_t *saved = malloc(0x100000), *gold = malloc(sizeof(v->pixels)), *vram;
	GPUFreeze_t state = {0};
	size_t state_bytes = pcsx_pico_gpu_snapshot_bytes();
	uint8_t *state_raw = malloc(state_bytes + 33), *work = malloc(state_bytes), *current = malloc(state_bytes);
	uint8_t *record = state_raw ? state_raw + 17 : NULL; /* deliberately unaligned */
	fat_file file;
	assert(raw && spu_raw && v && saved && gold && state_raw && work && current);
	memset(state_raw, 0xcc, state_bytes + 33); v->state_bytes = state_bytes;
	v->arena = (void *)(((uintptr_t)raw + 127u) & ~(uintptr_t)63u); v->bytes = bytes;
	v->spu_arena = (void *)(((uintptr_t)spu_raw + 31u) & ~(uintptr_t)15u); v->spu_bytes = spu_bytes;
	v->file = &file; program(vol, &file);
	Config.PreciseExceptions = 1; Config.icache_emulation = 1;
	assert(!pcsx_pico_boot_exe(&file, PSX_TYPE_NTSC, 0));
	memset(raw, 0xcc, bytes + 128);
	assert(pcsx_pico_gpu_open(v->arena, bytes - 1, frame_output, v) == PCSX_GPU_ARGUMENT);
	assert(pcsx_pico_gpu_open((uint8_t *)v->arena + 1, bytes, frame_output, v) == PCSX_GPU_ARGUMENT);
	assert(pcsx_pico_gpu_open(v->arena, bytes, NULL, v) == PCSX_GPU_ARGUMENT);
	assert(pcsx_pico_gpu_open((void *)((uintptr_t)-64), bytes, frame_output, v) == PCSX_GPU_ARGUMENT);
	assert(pcsx_pico_gpu_open(psxRegs.ptrs.psxM, bytes, frame_output, v) == PCSX_GPU_ARGUMENT);
	for (size_t i = 0; i < bytes + 128; i++) assert(raw[i] == 0xcc);
	assert(!pcsx_pico_spu_open(v->spu_arena, spu_bytes, audio_output, &audio));
	void *spu_alias = (void *)(((uintptr_t)v->spu_arena + 63u) & ~(uintptr_t)63u);
	assert(pcsx_pico_gpu_open(spu_alias, bytes, frame_output, v) == PCSX_GPU_ARGUMENT);
	assert(!pcsx_pico_gpu_open(v->arena, bytes, frame_output, v));
	psxInt.ExecuteBlock(&psxRegs, EXEC_CALLER_OTHER);
	assert(psxRegs.GPR.r[16] == 0xbeef);
	pcsx_probe_allow_frames(1);
	psxRegs.cycle = rcnts[3].cycleStart + rcnts[3].cycle;
	gen_interupt(&psxRegs.CP0);
	assert(v->w == 320 && v->h == 240 && !v->bgr24);
	assert(pixel(v,0,0) == 0x001f && pixel(v,20,20) == 0x03e0);
	assert(pixel(v,84,20) == 0x7c00 && pixel(v,114,20) == 0x001f);
	assert(audio.frames > 600 && audio.nonzero > 200 && pcsx_probe_frame_counts.updates == 1);
	/* Linked-list DMA2 submits a cyan rectangle through the real GPU engine. */
	const u32 list[] = {0x03ffffffu,0x60ffff00u,(16u<<16)|128u,(16u<<16)|16u};
	for (unsigned i = 0; i < 4; i++) put32(psxRegs.ptrs.psxM + 0x13000 + i * 4, list[i]);
	psxMemWrite32(&psxRegs, 0x1f8010f0, 0x800);
	psxMemWrite32(&psxRegs, 0x1f8010f4, 0x00840000);
	psxMemWrite32(&psxRegs, 0x1f8010a0, 0x13000);
	psxMemWrite32(&psxRegs, 0x1f8010a8, 0x01000401);
	assert(psxRegs.interrupt & (1u << PSXINT_GPUDMA));
	psxRegs.cycle = psxRegs.event_cycles[PSXINT_GPUDMA]; gen_interupt(&psxRegs.CP0);
	assert(!(psxMemRead32(&psxRegs, 0x1f8010a8) & 0x01000000u));
	assert(psxMemRead32(&psxRegs, 0x1f8010f4) & (1u << 26));
	/* Clipping, VRAM upload/readback and a raw 16-bit textured sprite. */
	gp0(0xe3008020u); gp0(0xe400bc2fu);
	gp0(0x60ffffffu); gp0((24u<<16)|24u); gp0((32u<<16)|32u);
	gp0(0xe3000000u); gp0(0xe407ffffu);
	gp0(0xa0000000u); gp0(512); gp0((2u<<16)|2u); gp0(0x03e0001fu); gp0(0x7fff7c00u);
	gp0(0xe1000108u); gp0(0x65000000u); gp0((16u<<16)|160u); gp0(0); gp0((2u<<16)|2u);
	gp0(0xc0000000u); gp0(512); gp0((2u<<16)|2u);
	assert(psxMemRead32(&psxRegs, 0x1f801810) == 0x03e0001fu);
	assert(psxMemRead32(&psxRegs, 0x1f801810) == 0x7fff7c00u);
	assert(!pcsx_pico_gpu_present());
	assert(pixel(v,132,20) == 0x7fe0);
	assert(pixel(v,31,40) == 0x001f && pixel(v,32,40) == 0x7fff && pixel(v,48,40) == 0x001f);
	assert(pixel(v,160,16) == 0x001f && pixel(v,161,16) == 0x03e0);
	assert(pixel(v,160,17) == 0x7c00 && pixel(v,161,17) == 0x7fff);
	assert(GPU_freeze(1, &state, &vram) == 1);
	memcpy(saved, vram, 0x100000); memcpy(gold, v->pixels, sizeof(v->pixels));
	gp1(0x10000007u); assert(psxMemRead32(&psxRegs, 0x1f801810) == 2);
	snapshot_capture(record, state_bytes); v->state = record;
	assert(pcsx_pico_gpu_snapshot_capture(NULL) == PCSX_GPU_ARGUMENT);
	assert(pcsx_pico_gpu_snapshot_check(record, state_bytes - 1) == PCSX_GPU_ARGUMENT);
	assert(pcsx_pico_gpu_snapshot_restore(record, state_bytes - 1) == PCSX_GPU_ARGUMENT);
	assert(pcsx_pico_gpu_snapshot_restore(vram, state_bytes) == PCSX_GPU_ARGUMENT);
	assert(pcsx_pico_gpu_snapshot_restore(&Config, state_bytes) == PCSX_GPU_ARGUMENT);
	assert(pcsx_pico_gpu_snapshot_check((void *)((uintptr_t)-64), state_bytes) == PCSX_GPU_ARGUMENT);
	/* Native 24-bit bytes pass through the checked callback without conversion. */
	gp0(0xa0000000u); gp0(256u<<16); gp0((1u<<16)|3u); gp0(0x44332211u); gp0(0x00006655u);
	gp1(0x08000011u); gp1(0x05040000u); assert(!pcsx_pico_gpu_present());
	const uint8_t rgb24[] = {0x11,0x22,0x33,0x44,0x55,0x66};
	assert(v->bgr24 && !memcmp(v->first_bytes, rgb24, sizeof(rgb24)));
	/* Trusted state only: restore VRAM/registers, then compare the whole view. */
	memset(vram, 0, 0x100000); memcpy(vram, saved, 0x100000);
	assert(GPU_freeze(0, &state, &vram) == 1 && !pcsx_pico_gpu_present());
	assert(!v->bgr24 && !memcmp(gold, v->pixels, sizeof(v->pixels)));
	/* Production restore owns VRAM, the read latch and output-cache reset.
	 * Reject malformed headers before touching a deliberately different GPU. */
	gp1(0x08000011u); gp1(0x05040000u); gp1(0x10000003u);
	assert(psxMemRead32(&psxRegs, 0x1f801810) == 0);
	memset(vram, 0, 0x100000);
	snapshot_rejections(record, work, current, state_bytes);
	psxRegisters before = psxRegs; PcsxConfig config = Config; unsigned calls = v->calls;
	assert(!pcsx_pico_gpu_snapshot_restore(record, state_bytes));
	assert(!memcmp(&before, &psxRegs, sizeof(before)) && !memcmp(&config, &Config, sizeof(config)) && v->calls == calls);
	assert(psxMemRead32(&psxRegs, 0x1f801810) == 2 && !pcsx_pico_gpu_present());
	assert(!v->bgr24 && !memcmp(gold, v->pixels, sizeof(v->pixels)));
	/* Round-trip the native 24-bit mode and exact pixels through this API too. */
	gp0(0xa0000000u); gp0(256u<<16); gp0((1u<<16)|3u); gp0(0x44332211u); gp0(0x00006655u);
	gp1(0x08000011u); gp1(0x05040000u); assert(!pcsx_pico_gpu_present());
	snapshot_capture(work, state_bytes);
	assert(!pcsx_pico_gpu_snapshot_restore(record, state_bytes) && !pcsx_pico_gpu_present());
	assert(!pcsx_pico_gpu_snapshot_restore(work, state_bytes) && !pcsx_pico_gpu_present());
	assert(v->bgr24 && !memcmp(v->first_bytes, rgb24, sizeof(rgb24)));
	assert(!pcsx_pico_gpu_snapshot_restore(record, state_bytes) && !pcsx_pico_gpu_present());
	assert(!v->bgr24 && !memcmp(gold, v->pixels, sizeof(v->pixels)));
	void *token = NULL; size_t used = 123;
	assert(!pcsx_pico_state_begin(work, sizeof(GPUFreeze_t) + 4u, PCSX_STATE_WRITE, &token));
	assert(pcsx_pico_gpu_snapshot_capture(token) == PCSX_GPU_ENGINE);
	assert(pcsx_pico_state_finish(token, &used) == PCSX_STATE_BOUNDS && used == 123);
	/* Partial commands/transfers must not be silently discarded by restore. */
	gp0(0x60ffffffu); snapshot_pending(work, state_bytes); gp1(0x01000000u);
	assert(!pcsx_pico_spu_close());
	assert(pcsx_pico_spu_open(v->arena, spu_bytes, audio_output, &audio) == PCSX_SPU_ARGUMENT);
	/* Close a partial image upload with a pending GPU DMA, retain DMA4's flag. */
	gp0(0xa0000000u); gp0(0); gp0((16u<<16)|16u); gp0(0x12345678u);
	snapshot_pending(work, state_bytes);
	HW_DMA2_CHCR |= SWAP32(0x01000000u); HW_DMA_ICR |= SWAP32((1u<<26)|(1u<<28));
	psxRegs.interrupt |= 1u << PSXINT_GPUDMA;
	assert(!pcsx_pico_gpu_close() && !pcsx_pico_gpu_close());
	assert(!(psxRegs.interrupt & (1u<<PSXINT_GPUDMA)) && !GPU_vBlank && !GPU_freeze);
	assert(!(psxMemRead32(&psxRegs,0x1f8010f4)&(1u<<26)) && (psxMemRead32(&psxRegs,0x1f8010f4)&(1u<<28)));
	assert(((uint8_t *)v->arena)[-1] == 0xcc && ((uint8_t *)v->arena)[bytes] == 0xcc);
	assert(!pcsx_pico_gpu_open(v->arena, bytes, frame_output, v));
	assert(GPU_freeze(1, &state, &vram) == 1);
	for (unsigned i = 0; i < 1024u*512u; i++) assert(vram[i] == 0);
	/* Unwritten GP1 ranges represent the real reset defaults, not zero ranges. */
	gp1(0x03000000u); assert(!pcsx_pico_gpu_present() && v->w == 256 && v->h == 240);
	snapshot_capture(work, state_bytes);
	gp1(0x08000001u); gp1(0x06c60260u); gp1(0x07040010u); vram[0] = 0x7fff;
	assert(!pcsx_pico_gpu_snapshot_restore(work, state_bytes) && !pcsx_pico_gpu_present());
	assert(v->w == 256 && v->h == 240 && !v->bgr24 && pixel(v, 0, 0) == 0);
	assert(!pcsx_pico_gpu_close()); pcsx_probe_allow_frames(0);
	for (unsigned i = 0; i < 17; i++) assert(state_raw[i] == 0xcc);
	for (unsigned i = 0; i < 16; i++) assert(state_raw[17 + state_bytes + i] == 0xcc);
	printf("PCSX real MIPS GPU/SPU, primitives/texture/DMA2/24-bit/state replay passed: %u frame callbacks, %u nonzero audio samples\n",v->calls,audio.nonzero);
	puts("PCSX production GPU header/GP0/VRAM restore, malformed-state rejection, pending-transfer guards and 16/24-bit/reset-mode replay passed");
	assert(v->rejections == v->calls * 11);
	free(current); free(work); free(state_raw);
	free(gold); free(saved); free(v); free(spu_raw); free(raw);
}
