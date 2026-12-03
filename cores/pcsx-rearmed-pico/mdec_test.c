/* SPDX-License-Identifier: GPL-2.0-or-later
 * Original MIPS DMA program, quantization/RLE vectors and generated pixels. */
#include "pcsx_exe.h"
#include "pcsx_state.h"
#include "pcsx_timing.h"
#include "pcsx_gpu.h"
#include "pcsx_spu.h"
#include "pcsx_mdec.h"
#include "mdec_state_layout.h"
#include "../../include/lib/zlib.h"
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
	assert(pcsx_pico_mdec_snapshot_capture(NULL) == PCSX_MDEC_BUSY);
	assert(pcsx_pico_mdec_snapshot_restore(NULL, 0) == PCSX_MDEC_BUSY);
	struct capture *p = ctx;
	if (!f->pixels || f->bgr24) return;
	assert(f->x == 0 && f->y == 0 && f->w >= 16 && f->h >= 16);
	for (unsigned y = 0; y < 16; y++) memcpy(p->pixels + y * 16, f->pixels + y * f->stride_bytes, 32);
	p->frames++;
}
static void audio(void *ctx, const int16_t *samples, unsigned frames)
{
	(void)ctx; (void)samples; (void)frames;
	assert(pcsx_pico_mdec_snapshot_capture(NULL) == PCSX_MDEC_BUSY);
	assert(pcsx_pico_mdec_snapshot_restore(NULL, 0) == PCSX_MDEC_BUSY);
}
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

/* Trusted replay now uses the production bounded SaveFuncs transport. */
static uint8_t state_bytes[4096];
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
static void tables_value(unsigned value)
{
	psxMemWrite32(&psxRegs, 0x1f8010f0u, 0x88);
	memset(psxRegs.ptrs.psxM + 0x11000, (int)value, 128);
	mdecWrite0(0x40000001u); dma(0, 0x11000, 32); finish(PSXINT_MDECINDMA);
}
static void tables(void) { tables_value(1); }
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
	void *token; size_t state_size = 0, consumed = 0;
	assert(!pcsx_pico_state_begin(state_bytes, sizeof(state_bytes), PCSX_STATE_WRITE, &token));
	assert(!mdecFreeze(token, 1) && !pcsx_pico_state_finish(token, &state_size));
	cpu = psxRegs; memcpy(hardware, psxRegs.ptrs.psxH, 0x10000);
	dma(1, DEST + 4, 1); finish(PSXINT_MDECOUTDMA);
	assert(psxRegs.ptrs.psxM[DEST + 8] == 0xcc && (mdecRead1() & BUSY));
	dma(1, DEST + 8, bytes / 4 - 2); finish(PSXINT_MDECOUTDMA);
	assert(!(mdecRead1() & BUSY)); memcpy(gold, psxRegs.ptrs.psxM + DEST, bytes);
	for (unsigned i = bytes; i < 1024; i++) assert(psxRegs.ptrs.psxM[DEST + i] == 0xcc);
	/* Restore only state produced by this exact backend, including the legal
	 * one-past-RAM RLE end and nonzero partial-output cursor. */
	psxRegs = cpu; memcpy(psxRegs.ptrs.psxH, hardware, 0x10000);
	assert(!pcsx_pico_state_begin(state_bytes, state_size, PCSX_STATE_READ, &token));
	assert(!mdecFreeze(token, 0) && !pcsx_pico_state_finish(token, &consumed) && consumed == state_size);
	assert(!pcsx_pico_timing_restore());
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
static void typed_capture(uint8_t *record, size_t bytes)
{
	void *token = NULL; size_t used = 123;
	psxRegisters cpu = psxRegs; PcsxConfig config = Config;
	u32 hw = crc32(0, psxRegs.ptrs.psxH, 0x10000);
	assert(!pcsx_pico_state_begin(record, bytes, PCSX_STATE_WRITE, &token));
	assert(pcsx_pico_mdec_snapshot_restore(record, bytes) == PCSX_MDEC_BUSY);
	assert(!pcsx_pico_mdec_snapshot_capture(token));
	assert(!pcsx_pico_state_finish(token, &used) && used == bytes);
	assert(!pcsx_pico_mdec_snapshot_check(record, bytes));
	assert(!memcmp(&cpu, &psxRegs, sizeof(cpu)) && !memcmp(&config, &Config, sizeof(config)));
	assert(hw == crc32(0, psxRegs.ptrs.psxH, 0x10000));
}
static void typed_restore(const uint8_t *record, size_t bytes)
{
	psxRegisters cpu = psxRegs; PcsxConfig config = Config;
	u32 ram = crc32(0, psxRegs.ptrs.psxM, 0x210000), hw = crc32(0, psxRegs.ptrs.psxH, 0x10000);
	u32 rom = crc32(0, psxRegs.ptrs.psxR, 0x80000);
	assert(!pcsx_pico_mdec_snapshot_restore(record, bytes));
	assert(!memcmp(&cpu, &psxRegs, sizeof(cpu)) && !memcmp(&config, &Config, sizeof(config)));
	assert(ram == crc32(0, psxRegs.ptrs.psxM, 0x210000) && hw == crc32(0, psxRegs.ptrs.psxH, 0x10000));
	assert(rom == crc32(0, psxRegs.ptrs.psxR, 0x80000));
}
static void typed_rejections(const uint8_t *record, size_t bytes, uint8_t *bad, uint8_t *current)
{
	PcsxNativeMdecState s; memcpy(&s, record, sizeof(s));
	const struct { size_t at; u32 value; } common[] = {
		{offsetof(PcsxNativeMdecState, tag), 0},
		{offsetof(PcsxNativeMdecState, reg1), 0x80000000u},
		{offsetof(PcsxNativeMdecState, reg1), BUSY}, /* missing STP */
		{offsetof(PcsxNativeMdecState, rl), 1},
		{offsetof(PcsxNativeMdecState, rl), 0x200002},
		{offsetof(PcsxNativeMdecState, rl_end), 0x200002},
		{offsetof(PcsxNativeMdecState, rl_end), 1},
		{offsetof(PcsxNativeMdecState, block_pos), 2},
		{offsetof(PcsxNativeMdecState, block_pos), 768},
		{offsetof(PcsxNativeMdecState, pending.chcr), 0x01000201},
		{offsetof(PcsxNativeMdecState, quant_y[0]), 1}, /* not an uploaded-byte prescale */
		{offsetof(PcsxNativeMdecState, quant_uv[63]), 0xffffffffu},
		{offsetof(PcsxNativeMdecState, quant_y[31]), 0x7fffffffu},
	};
	const struct { size_t at; u32 value; } pending[] = {
		{offsetof(PcsxNativeMdecState, pending.adr), 0x800000},
		{offsetof(PcsxNativeMdecState, pending.adr), 1},
		{offsetof(PcsxNativeMdecState, pending.adr), 0x1ffffc},
		{offsetof(PcsxNativeMdecState, pending.bcr), 0},
		{offsetof(PcsxNativeMdecState, pending.bcr), 0xffffffffu},
		{offsetof(PcsxNativeMdecState, pending.chcr), 0},
		{offsetof(PcsxNativeMdecState, reg1), BUSY | 0x00800000u},
		{offsetof(PcsxNativeMdecState, block_pos), 4},
	};
	const struct { size_t at; u32 value; } partial[] = {
		{offsetof(PcsxNativeMdecState, block_pos), (s.reg0 & 0x08000000u) ? 512 : 768},
		{offsetof(PcsxNativeMdecState, reg1), 0},
		{offsetof(PcsxNativeMdecState, pending.adr), 4}, /* stale request without chcr */
		{offsetof(PcsxNativeMdecState, pending.bcr), 0x10001},
	};
	typed_capture(current, bytes);
	u32 ram = crc32(0, psxRegs.ptrs.psxM, 0x210000), hw = crc32(0, psxRegs.ptrs.psxH, 0x10000);
	size_t count = sizeof(common) / sizeof(common[0]) +
		(s.pending.chcr ? sizeof(pending) / sizeof(pending[0]) : sizeof(partial) / sizeof(partial[0]));
	for (size_t i = 0; i < count; i++) {
		size_t at; u32 value;
		if (i < sizeof(common) / sizeof(common[0])) { at = common[i].at; value = common[i].value; }
		else {
			size_t j = i - sizeof(common) / sizeof(common[0]);
			at = s.pending.chcr ? pending[j].at : partial[j].at;
			value = s.pending.chcr ? pending[j].value : partial[j].value;
		}
		memcpy(bad, record, bytes); memcpy(bad + at, &value, sizeof(value));
		psxRegisters cpu = psxRegs; PcsxConfig config = Config;
		assert(pcsx_pico_mdec_snapshot_check(bad, bytes) == PCSX_MDEC_FORMAT);
		assert(pcsx_pico_mdec_snapshot_restore(bad, bytes) == PCSX_MDEC_FORMAT);
		assert(!memcmp(&cpu, &psxRegs, sizeof(cpu)) && !memcmp(&config, &Config, sizeof(config)));
		typed_capture(bad, bytes); assert(!memcmp(current, bad, bytes));
	}
	assert(ram == crc32(0, psxRegs.ptrs.psxM, 0x210000) && hw == crc32(0, psxRegs.ptrs.psxH, 0x10000));
}
static void typed_continuation(unsigned rgb24, unsigned deferred)
{
	const unsigned pixels = rgb24 ? 768 : 512, next_dest = DEST + 1024;
	const u32 command = rgb24 ? 0x30000000u : 0x3a000000u;
	size_t bytes = pcsx_pico_mdec_snapshot_bytes(); assert(bytes == sizeof(PcsxNativeMdecState) && bytes == 1316);
	uint8_t *raw = malloc(bytes + 32), *bad = malloc(bytes), *current = malloc(bytes), *hardware = malloc(0x10000);
	uint8_t gold[768], future[768]; assert(raw && bad && current && hardware);
	memset(raw, 0xcc, bytes + 32); uint8_t *record = raw + 13;
	assert(!pcsx_pico_timing_reset(0, 0)); tables();
	unsigned words = rle(psxRegs.ptrs.psxM + 0x1fffe8, 0, 0), future_words = rle(psxRegs.ptrs.psxM + SOURCE, 1, 1);
	mdecWrite0(command); memset(psxRegs.ptrs.psxM + DEST, 0xcc, 800);
	if (deferred) {
		dma(1, 0, pixels / 4); /* valid waiting request at physical RAM zero */
		assert(!(mdecRead1() & BUSY) && !(psxRegs.interrupt & (1u << PSXINT_MDECOUTDMA)));
	} else {
		dma(0, 0x1fffe8, words); dma(1, DEST, 1);
		assert((mdecRead1() & BUSY) && (psxRegs.interrupt & (1u << PSXINT_MDECOUTDMA)));
	}
	typed_capture(record, bytes);
	PcsxNativeMdecState saved; memcpy(&saved, record, sizeof(saved));
	assert(saved.tag == PCSX_NATIVE_MDEC_TAG);
	if (deferred) assert(saved.pending.adr == 0 && saved.pending.chcr == 0x01000200);
	else assert(saved.rl == 0x200000 && saved.rl_end == 0x200000 && saved.block_pos == 4);
	psxRegisters cpu = psxRegs; memcpy(hardware, psxRegs.ptrs.psxH, 0x10000);
	if (deferred) { dma(0, 0x1fffe8, words); finish(PSXINT_MDECOUTDMA); memcpy(gold, psxRegs.ptrs.psxM, pixels); }
	else {
		finish(PSXINT_MDECOUTDMA);
		dma(1, DEST + 4, pixels / 4 - 1); finish(PSXINT_MDECOUTDMA);
		memcpy(gold, psxRegs.ptrs.psxM + DEST, pixels);
	}
	mdecWrite0(command); dma(0, SOURCE, future_words); dma(1, next_dest, pixels / 4); finish(PSXINT_MDECOUTDMA);
	memcpy(future, psxRegs.ptrs.psxM + next_dest, pixels);
	u32 irq_flags = psxHu32(0x10f4) & (3u << 24);
	/* Different live tables, format, cursors and buffer contents must survive
	 * malformed input; a valid restore must recover the saved cached tables
	 * rather than rebuilding from the now changed quantization source RAM. */
	mdecWrite1(0x80000000u); tables_value(17); mdecWrite0(command ^ 0x08000000u);
	typed_rejections(record, bytes, bad, current);
	assert(pcsx_pico_mdec_snapshot_check(NULL, bytes) == PCSX_MDEC_ARGUMENT);
	assert(pcsx_pico_mdec_snapshot_check(record, bytes - 1) == PCSX_MDEC_ARGUMENT);
	assert(pcsx_pico_mdec_snapshot_check((void *)((uintptr_t)-8), bytes) == PCSX_MDEC_ARGUMENT);
	assert(pcsx_pico_mdec_snapshot_restore(psxRegs.ptrs.psxM, bytes) == PCSX_MDEC_ARGUMENT);
	assert(pcsx_pico_mdec_snapshot_restore(&Config, bytes) == PCSX_MDEC_ARGUMENT);
	psxRegs = cpu; memcpy(psxRegs.ptrs.psxH, hardware, 0x10000);
	if (deferred) memset(psxRegs.ptrs.psxM, 0xcc, pixels);
	else { memcpy(psxRegs.ptrs.psxM + DEST, gold, 4); memset(psxRegs.ptrs.psxM + DEST + 4, 0xcc, pixels - 4); }
	memset(psxRegs.ptrs.psxM + next_dest, 0xcc, pixels + 16);
	typed_restore(record, bytes); typed_capture(current, bytes); assert(!memcmp(record, current, bytes));
	if (deferred) { dma(0, 0x1fffe8, words); finish(PSXINT_MDECOUTDMA); assert(!memcmp(gold, psxRegs.ptrs.psxM, pixels)); }
	else {
		assert((psxRegs.interrupt & (1u << PSXINT_MDECOUTDMA)) && (psxHu32(0x1098) & 0x01000000u));
		finish(PSXINT_MDECOUTDMA); dma(1, DEST + 4, pixels / 4 - 1); finish(PSXINT_MDECOUTDMA);
		assert(!memcmp(gold, psxRegs.ptrs.psxM + DEST, pixels));
	}
	mdecWrite0(command); dma(0, SOURCE, future_words); dma(1, next_dest, pixels / 4); finish(PSXINT_MDECOUTDMA);
	assert(!memcmp(future, psxRegs.ptrs.psxM + next_dest, pixels) && !(mdecRead1() & BUSY));
	assert((psxHu32(0x10f4) & (3u << 24)) == irq_flags);
	assert(!(psxRegs.interrupt & ((1u << PSXINT_MDECINDMA) | (1u << PSXINT_MDECOUTDMA))));
	for (unsigned i = pixels; i < pixels + 16; i++) assert(psxRegs.ptrs.psxM[next_dest + i] == 0xcc);
	void *token = NULL; size_t used = 123;
	psxRegs.cpuInRecursion = 1;
	assert(!pcsx_pico_state_begin(bad, bytes, PCSX_STATE_WRITE, &token));
	assert(pcsx_pico_mdec_snapshot_capture(token) == PCSX_MDEC_BUSY);
	assert(pcsx_pico_mdec_snapshot_restore(record, bytes) == PCSX_MDEC_BUSY);
	assert(!pcsx_pico_state_finish(token, &used) && !used); psxRegs.cpuInRecursion = 0;
	assert(!pcsx_pico_state_begin(bad, bytes - 1, PCSX_STATE_WRITE, &token)); used = 123;
	assert(pcsx_pico_mdec_snapshot_capture(token) == PCSX_MDEC_ENGINE);
	assert(pcsx_pico_state_finish(token, &used) == PCSX_STATE_BOUNDS && used == 123);
	assert(!pcsx_pico_state_begin(record, bytes, PCSX_STATE_READ, &token)); used = 123;
	assert(pcsx_pico_mdec_snapshot_capture(token) == PCSX_MDEC_ENGINE);
	assert(pcsx_pico_state_finish(token, &used) == PCSX_STATE_ARGUMENT && used == 123);
	mdecWrite1(0x80000000u); tables_value(255); typed_capture(current, bytes); /* maximal real uploaded tables */
	assert(!pcsx_pico_timing_reset(0, 0)); typed_capture(current, bytes); /* cold zero tables */
	for (unsigned i = 0; i < 13; i++) assert(raw[i] == 0xcc);
	for (size_t i = 13 + bytes; i < bytes + 32; i++) assert(raw[i] == 0xcc);
	printf("PCSX typed MDEC exact pixel/quantization continuation, pending/partial DMA IRQ, end-of-RAM, malformed nonmutation and ownership guards passed: rgb=%u deferred=%u\n", rgb24 ? 24 : 15, deferred);
	free(raw); free(bad); free(current); free(hardware);
}
void pcsx_probe_mdec_test(fat_vol *vol)
{
	picture_test(vol, 0, 0, 0, 0); picture_test(vol, 1, 0, 0, 1);
	picture_test(vol, 0, 1, 0, 1); picture_test(vol, 1, 1, 0, 0);
	picture_test(vol, 0, 0, 1, 0);
	partial_and_bounds(0); partial_and_bounds(1);
	for (unsigned rgb = 0; rgb < 2; rgb++) for (unsigned deferred = 0; deferred < 2; deferred++)
		typed_continuation(rgb, deferred);
}
