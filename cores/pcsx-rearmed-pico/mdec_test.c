/* SPDX-License-Identifier: GPL-2.0-or-later
 * Original MIPS DMA program, quantization/RLE vectors and generated pixels. */
#include "pcsx_exe.h"
#include "pcsx_timing.h"
#include "pcsx_gpu.h"
#include "pcsx_spu.h"
#include "probe_services.h"
#include "../../emu/gba/fat_wr.h"
#include "mdec.h"
#include "psxinterpreter.h"
#include "psxcounters.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SOURCE 0x11100u
#define DEST 0x12000u
#define BUSY 0x20000000u
static void put32(uint8_t *p, u32 v)
{ p[0] = (u8)v; p[1] = (u8)(v >> 8); p[2] = (u8)(v >> 16); p[3] = (u8)(v >> 24); }
static void put16(uint8_t *p, unsigned v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); }
static void emit(uint8_t *data, unsigned *n, u32 op)
{ assert(*n < 1024); put32(data + PS1_EXE_HEADER_BYTES + (*n)++ * 4, op); }
static void write32(uint8_t *data, unsigned *n, unsigned reg, u32 value)
{
	emit(data, n, 0x3c090000u | (value >> 16));
	emit(data, n, 0x35290000u | (value & 0xffffu));
	emit(data, n, 0xad090000u | reg); /* sw t1, reg(t0) */
}
static void wait_dma(uint8_t *data, unsigned *n)
{
	emit(data, n, 0x340a0400u); emit(data, n, 0x254affffu);
	emit(data, n, 0x1540fffeu); emit(data, n, 0);
}
static void emit_dma(uint8_t *data, unsigned *n, unsigned channel, u32 address, unsigned words)
{
	unsigned reg = 0x1080u + channel * 16u;
	write32(data, n, reg, address); write32(data, n, reg + 4, 0x10000u | words);
	write32(data, n, reg + 8, channel == 1 ? 0x01000200u : 0x01000201u);
}
static unsigned rle(uint8_t *out, int coloured, int ac)
{
	const int dc[6] = {coloured ? 128 : 0, coloured ? -128 : 0,
		coloured || ac ? 0 : -256, 0, coloured || ac ? 0 : 256, coloured || ac ? 0 : 511};
	unsigned n = 0;
	for (unsigned i = 0; i < 6; i++) {
		unsigned code = (unsigned)dc[i] & 0x3ffu;
		if (ac && i == 2) code |= 16u << 10;
		put16(out + n++ * 2, code);
		if (ac && i == 2) put16(out + n++ * 2, 64); /* first AC coefficient */
		put16(out + n++ * 2, 0xfe00);
	}
	if (n & 1) put16(out + n++ * 2, 0xfe00);
	return n / 2;
}
static void program(fat_vol *vol, fat_file *file, unsigned rgb24, int coloured, int ac, int pending)
{
	uint8_t data[PS1_EXE_HEADER_BYTES + 8192] = {0};
	unsigned n = 0, words = rle(data + PS1_EXE_HEADER_BYTES + 0x1100, coloured, ac);
	memcpy(data, "PS-X EXE", 8); put32(data + 0x10, 0x80010000u);
	put32(data + 0x18, 0x80010000u); put32(data + 0x1c, 8192);
	memset(data + PS1_EXE_HEADER_BYTES + 0x1000, 1, 128);
	emit(data, &n, 0x3c081f80u); /* t0 = MMIO */
	write32(data, &n, 0x1824, 0x80000000u);
	write32(data, &n, 0x10f0, 0x888); /* DMA 0/1/2 enabled */
	write32(data, &n, 0x10f4, 0x7f830000u); /* acknowledge old flags, enable actual DMA IRQs */
	write32(data, &n, 0x1820, 0x40000001u); emit_dma(data, &n, 0, 0x11000, 32); wait_dma(data, &n);
	write32(data, &n, 0x1820, rgb24 ? 0x30000000u : 0x3a000000u); /* 15-bit STP or 24-bit */
	if (pending) emit_dma(data, &n, 1, DEST, rgb24 ? 192 : 128);
	emit_dma(data, &n, 0, SOURCE, words);
	if (!pending) emit_dma(data, &n, 1, DEST, rgb24 ? 192 : 128);
	wait_dma(data, &n);
	if (!rgb24) {
		const u32 gp1[] = {0x08000001u, 0x06c60260u, 0x07040010u, 0x05000000u, 0x03000000u};
		for (unsigned i = 0; i < sizeof(gp1)/sizeof(gp1[0]); i++) write32(data, &n, 0x1814, gp1[i]);
		write32(data, &n, 0x1810, 0xa0000000u); write32(data, &n, 0x1810, 0);
		write32(data, &n, 0x1810, 0x00100010u); emit_dma(data, &n, 2, DEST, 128); wait_dma(data, &n);
	}
	emit(data, &n, 0x3411beefu); emit(data, &n, 0x1000ffffu); emit(data, &n, 0);
	assert(!fat_wr_put(vol, "/roms/ps1", "MDEC.EXE", data, sizeof(data)));
	assert(!fat_open(vol, "/roms/ps1/MDEC.EXE", file));
}
struct capture { uint16_t pixels[16 * 16]; unsigned frames; };
static void video(void *ctx, const struct pcsx_pico_frame *f)
{
	struct capture *p = ctx;
	if (!f->pixels || f->bgr24) return;
	assert(f->x == 0 && f->y == 0 && f->w >= 16 && f->h >= 16);
	for (unsigned y = 0; y < 16; y++) memcpy(p->pixels + y * 16, f->pixels + y * f->stride_bytes, 32);
	p->frames++;
}
static void audio(void *ctx, const int16_t *samples, unsigned frames)
{ (void)ctx; (void)samples; (void)frames; }
static void picture_test(fat_vol *vol, unsigned rgb24, int coloured, int ac, int pending)
{
	size_t sbytes = pcsx_pico_spu_bytes(), gbytes = pcsx_pico_gpu_bytes();
	uint8_t *sraw = malloc(sbytes + 32), *graw = malloc(gbytes + 128);
	void *sound = (void *)(((uintptr_t)sraw + 31u) & ~(uintptr_t)15u);
	void *graphics = (void *)(((uintptr_t)graw + 127u) & ~(uintptr_t)63u);
	struct capture captured = {{0}, 0};
	fat_file file;
	assert(sraw && graw); program(vol, &file, rgb24, coloured, ac, pending);
	assert(!pcsx_pico_boot_exe(&file, 0, 0));
	assert(!mdecRead0() && !mdecRead1());
	memset(psxRegs.ptrs.psxM + DEST - 16, 0xcc, 800);
	assert(!pcsx_pico_spu_open(sound, sbytes, audio, NULL));
	assert(!pcsx_pico_gpu_open(graphics, gbytes, video, &captured));
	pcsx_probe_allow_frames(1);
	for (unsigned i = 0; i < 10000 && psxRegs.GPR.r[17] != 0xbeef; i++)
		psxInt.ExecuteBlock(&psxRegs, EXEC_CALLER_OTHER);
	assert(psxRegs.GPR.r[17] == 0xbeef);
	assert(!(mdecRead1() & BUSY));
	assert(!(psxHu32(0x1088) & 0x01000000u) && !(psxHu32(0x1098) & 0x01000000u));
	assert((psxHu32(0x10f4) & (3u << 24)) == (3u << 24) && (psxHu32(0x1070) & 8));
	unsigned bytes = rgb24 ? 768 : 512;
	for (unsigned i = 0; i < 16; i++) assert(psxMu8(DEST - 16 + i) == 0xcc);
	for (unsigned i = bytes; i < 784; i++) assert(psxMu8(DEST + i) == 0xcc);
	for (unsigned y = 0; y < 16; y++) for (unsigned x = 0; x < 16; x++) {
		unsigned index = y * 16 + x, quadrant = (y >= 8) * 2u + (x >= 8);
		if (!ac) {
			const unsigned shades24[] = {96, 128, 160, 192}, shades15[] = {12, 16, 20, 24};
			if (rgb24) {
				assert(psxMu8(DEST + index * 3) == (coloured ? 150 : shades24[quadrant]));
				assert(psxMu8(DEST + index * 3 + 1) == (coloured ? 122 : shades24[quadrant]));
				assert(psxMu8(DEST + index * 3 + 2) == (coloured ? 100 : shades24[quadrant]));
			} else assert(psxMu16(DEST + index * 2) == (coloured ? 0xb1f3u : 0x8000u | (shades15[quadrant] * 0x421u)));
		}
	}
	if (ac) {
		assert((psxMu16(DEST) & 31) > (psxMu16(DEST + 14) & 31));
		for (unsigned y = 1; y < 8; y++) assert(!memcmp(psxRegs.ptrs.psxM + DEST, psxRegs.ptrs.psxM + DEST + y * 32, 16));
	}
	if (!rgb24) {
		assert(!pcsx_pico_gpu_present() && captured.frames);
		assert(!memcmp(captured.pixels, psxRegs.ptrs.psxM + DEST, 512)); /* actual decoder -> DMA2 -> VRAM -> sink */
	}
	assert(!pcsx_pico_gpu_close()); assert(!pcsx_pico_spu_close());
	printf("PCSX real MIPS MDEC/DMA0/1%s passed: rgb=%u colour=%d AC=%d pending=%d\n", rgb24 ? "" : "/DMA2/video", rgb24 ? 24 : 15, coloured, ac, pending);
	free(sraw); free(graw);
}

/* Probe-only, bounded trusted-state transport. Production SaveFuncs remains an
 * explicit native import; this is not an external state-file parser. */
struct state_stream { uint8_t bytes[4096]; unsigned pos, size; };
static struct state_stream stream;
static int state_read(void *file, void *dst, u32 bytes)
{
	struct state_stream *s = file; assert(s == &stream && s->pos <= s->size && bytes <= s->size - s->pos);
	memcpy(dst, s->bytes + s->pos, bytes); s->pos += bytes; return (int)bytes;
}
static int state_write(void *file, const void *src, u32 bytes)
{
	struct state_stream *s = file; assert(s == &stream && bytes <= sizeof(s->bytes) - s->pos);
	memcpy(s->bytes + s->pos, src, bytes); s->pos += bytes; s->size = s->pos; return (int)bytes;
}
struct PcsxSaveFuncs SaveFuncs = {NULL, state_read, state_write, NULL, NULL};
static void dma(unsigned channel, u32 address, unsigned words)
{
	u32 reg = 0x1f801080u + channel * 16;
	psxMemWrite32(&psxRegs, reg, address); psxMemWrite32(&psxRegs, reg + 4, 0x10000u | words);
	psxMemWrite32(&psxRegs, reg + 8, channel ? 0x01000200u : 0x01000201u);
}
static void finish(unsigned event)
{
	assert(psxRegs.interrupt & (1u << event));
	psxRegs.cycle = psxRegs.event_cycles[event]; gen_interupt(&psxRegs.CP0);
}
static void tables(void)
{
	psxMemWrite32(&psxRegs, 0x1f8010f0u, 0x88);
	memset(psxRegs.ptrs.psxM + 0x11000, 1, 128);
	mdecWrite0(0x40000001u); dma(0, 0x11000, 32); finish(PSXINT_MDECINDMA);
}
static void partial_and_bounds(unsigned rgb24)
{
	const unsigned bytes = rgb24 ? 768 : 512;
	uint8_t gold[768], *hardware = malloc(0x10000);
	psxRegisters cpu;
	unsigned words;
	assert(hardware && !pcsx_pico_timing_reset(0, 0)); tables();
	words = rle(psxRegs.ptrs.psxM + 0x1fffe8, 0, 0); assert(words == 6);
	mdecWrite0(rgb24 ? 0x30000000u : 0x3a000000u); dma(0, 0x1fffe8, words);
	memset(psxRegs.ptrs.psxM + DEST, 0xcc, 1024); dma(1, DEST, 1); finish(PSXINT_MDECOUTDMA);
	assert(mdecRead1() & BUSY); assert(psxRegs.ptrs.psxM[DEST + 4] == 0xcc);
	memset(&stream, 0, sizeof(stream)); assert(!mdecFreeze(&stream, 1));
	cpu = psxRegs; memcpy(hardware, psxRegs.ptrs.psxH, 0x10000);
	dma(1, DEST + 4, 1); finish(PSXINT_MDECOUTDMA);
	assert(psxRegs.ptrs.psxM[DEST + 8] == 0xcc && (mdecRead1() & BUSY));
	dma(1, DEST + 8, bytes / 4 - 2); finish(PSXINT_MDECOUTDMA);
	assert(!(mdecRead1() & BUSY)); memcpy(gold, psxRegs.ptrs.psxM + DEST, bytes);
	for (unsigned i = bytes; i < 1024; i++) assert(psxRegs.ptrs.psxM[DEST + i] == 0xcc);
	/* Restore only state produced by this exact backend, including the legal
	 * one-past-RAM RLE end and nonzero partial-output cursor. */
	psxRegs = cpu; memcpy(psxRegs.ptrs.psxH, hardware, 0x10000);
	stream.pos = 0; assert(!mdecFreeze(&stream, 0)); assert(!pcsx_pico_timing_restore());
	memset(psxRegs.ptrs.psxM + DEST + 4, 0xcc, bytes - 4);
	dma(1, DEST + 4, bytes / 4 - 1); finish(PSXINT_MDECOUTDMA);
	assert(!memcmp(gold, psxRegs.ptrs.psxM + DEST, bytes) && !(mdecRead1() & BUSY));
	/* Address zero must also be a valid deferred output request. */
	mdecWrite1(0x80000000u); mdecWrite0(rgb24 ? 0x30000000u : 0x3a000000u);
	dma(1, 0, bytes / 4); assert(psxHu32(0x1098) & 0x01000000u);
	dma(0, 0x1fffe8, words); finish(PSXINT_MDECOUTDMA);
	assert(!memcmp(gold, psxRegs.ptrs.psxM, bytes));
	/* Truncated RLE and output crossing RAM must not write an image. */
	for (unsigned test = 0; test < 3; test++) {
		mdecWrite1(0x80000000u); memset(psxRegs.ptrs.psxM + DEST, 0xcc, 1024);
		mdecWrite0(rgb24 ? 0x30000000u : 0x3a000000u);
		dma(0, 0x1fffe8, test == 0 ? 1 : words);
		if (test == 2) dma(1, 0x1fffe8, 1); /* overlapping encoded input */
		else dma(1, test ? 0x1ffffc : DEST, test ? 2 : bytes / 4);
		assert(!(mdecRead1() & BUSY) && !(psxHu32(0x1098) & 0x01000000u));
		for (unsigned i = 0; i < 1024; i++) assert(psxRegs.ptrs.psxM[DEST + i] == 0xcc);
	}
	mdecWrite0(0x40000001u); dma(0, 0x1ffffc, 1); assert(!mdecRead1()); /* short quantization upload */
	mdecWrite0(0x30000000u);
	psxMemWrite32(&psxRegs, 0x1f801080u, 0x11000);
	psxMemWrite32(&psxRegs, 0x1f801084u, 0xffffffffu);
	psxMemWrite32(&psxRegs, 0x1f801088u, 0x01000201u);
	assert(!mdecRead1() && !(psxHu32(0x1088) & 0x01000000u));
	/* A reset cancels both MDEC channels/events/flags, preserving unrelated DMA. */
	psxRegs.interrupt |= (1u << PSXINT_MDECINDMA) | (1u << PSXINT_MDECOUTDMA);
	HW_DMA0_CHCR = HW_DMA1_CHCR = SWAPu32(0x01000000u);
	HW_DMA_ICR = SWAPu32(7u << 24); mdecWrite1(0x80000000u);
	assert(!(psxRegs.interrupt & ((1u << PSXINT_MDECINDMA) | (1u << PSXINT_MDECOUTDMA))));
	assert((psxHu32(0x10f4) & (7u << 24)) == (1u << 26));
	assert(!pcsx_pico_timing_reset(0, 0) && !mdecRead0() && !mdecRead1());
	printf("PCSX MDEC %u-bit partial DMA, RAM bounds, reset and trusted state replay passed\n", rgb24 ? 24 : 15);
	free(hardware);
}
void pcsx_probe_mdec_test(fat_vol *vol)
{
	picture_test(vol, 0, 0, 0, 0); picture_test(vol, 1, 0, 0, 1);
	picture_test(vol, 0, 1, 0, 1); picture_test(vol, 1, 1, 0, 0);
	picture_test(vol, 0, 0, 1, 0);
	partial_and_bounds(0); partial_and_bounds(1);
}
