/* SPDX-License-Identifier: GPL-2.0-or-later
 * Original MIPS HLE-service program, generated EXE and synthetic FAT only. */
#include "pcsx_bios.h"
#include "pcsx_exe.h"
#include "pcsx_gpu.h"
#include "pcsx_spu.h"
#include "../../emu/gba/fat_wr.h"
#include "psxbios.h"
#include "psxinterpreter.h"
#include "../../include/lib/zlib.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char message[] = "PCSX HLE on the real MIPS interpreter";
static void put32(uint8_t *p, u32 v)
{ p[0] = (u8)v; p[1] = (u8)(v >> 8); p[2] = (u8)(v >> 16); p[3] = (u8)(v >> 24); }
static void emit(uint8_t *data, unsigned *n, u32 op)
{ assert(*n < 512); put32(data + PS1_EXE_HEADER_BYTES + (*n)++ * 4, op); }
static void imm(uint8_t *data, unsigned *n, unsigned reg, u32 value)
{
	emit(data, n, 0x3c000000u | (reg << 16) | (value >> 16));
	emit(data, n, 0x34000000u | (reg << 21) | (reg << 16) | (value & 0xffffu));
}
static void call(uint8_t *data, unsigned *n, unsigned table, unsigned id)
{
	emit(data, n, 0x24090000u | id); /* t1 = service ID */
	emit(data, n, 0x0c000000u | (table >> 2)); /* jal 0x800000a0/b0 */
	emit(data, n, 0); /* delay slot */
}
static void result(uint8_t *data, unsigned *n, unsigned offset)
{ emit(data, n, 0xae020000u | offset); /* sw v0, offset(s0) */ }
static void argument(uint8_t *data, unsigned *n, unsigned saved)
{ emit(data, n, (saved << 21) | (4u << 11) | 0x21u); /* addu a0, saved, zero */ }
static void program(fat_vol *vol, fat_file *file)
{
	uint8_t data[PS1_EXE_HEADER_BYTES + 4096] = {0};
	unsigned n = 0;
	memcpy(data, "PS-X EXE", 8); put32(data + 0x10, 0x80010000u);
	put32(data + 0x18, 0x80010000u); put32(data + 0x1c, 4096);
	imm(data, &n, 16, 0x80010000u); /* s0 = payload/results base */
	imm(data, &n, 4, 0x80010800u);
	call(data, &n, 0xa0, 0x1b); result(data, &n, 0x900); /* strlen */
	imm(data, &n, 4, 0x80010840u); imm(data, &n, 5, 0x80010800u);
	imm(data, &n, 6, sizeof(message));
	call(data, &n, 0xa0, 0x2a); result(data, &n, 0x904); /* memcpy */
	imm(data, &n, 4, 0x80020000u); imm(data, &n, 5, 0x1000);
	call(data, &n, 0xa0, 0x39); /* InitHeap in emulated RAM */
	imm(data, &n, 4, 32); call(data, &n, 0xa0, 0x33); result(data, &n, 0x908);
	emit(data, &n, 0x00408821u); /* s1 = malloc result */
	argument(data, &n, 17); imm(data, &n, 5, 0x5a); imm(data, &n, 6, 32);
	call(data, &n, 0xa0, 0x2b); result(data, &n, 0x90c); /* memset */
	argument(data, &n, 17); call(data, &n, 0xa0, 0x34); /* free */
	imm(data, &n, 4, 32); call(data, &n, 0xa0, 0x33); result(data, &n, 0x910);
	imm(data, &n, 4, 0xf0000010u); imm(data, &n, 5, 0x1000);
	imm(data, &n, 6, 0x2000); imm(data, &n, 7, 0); /* mark mode, no callback */
	call(data, &n, 0xb0, 8); result(data, &n, 0x918); emit(data, &n, 0x00409021u); /* s2 = event */
	argument(data, &n, 18); call(data, &n, 0xb0, 0x0c); result(data, &n, 0x91c); /* enable */
	argument(data, &n, 18); call(data, &n, 0xb0, 0x0b); result(data, &n, 0x920); /* test empty */
	imm(data, &n, 4, 0xf0000010u); imm(data, &n, 5, 0x1000); call(data, &n, 0xb0, 7); /* deliver */
	argument(data, &n, 18); call(data, &n, 0xb0, 0x0b); result(data, &n, 0x924); /* consume */
	argument(data, &n, 18); call(data, &n, 0xb0, 0x0b); result(data, &n, 0x928); /* empty again */
	argument(data, &n, 18); call(data, &n, 0xb0, 9); result(data, &n, 0x92c); /* close */
	/* Actual HLE trampolines, including malformed guest console pointers.
	 * No terminal exists: getchar=0x7f, gets=0 without buffer writes, output
	 * is discarded. printf cannot access an unterminated format or stack. */
	call(data, &n, 0xa0, 0x3b); result(data, &n, 0x940);
	call(data, &n, 0xb0, 0x3c); result(data, &n, 0x944);
	imm(data, &n, 4, 0x801fffffu); call(data, &n, 0xa0, 0x3d); result(data, &n, 0x948);
	imm(data, &n, 4, 0xffffffffu); call(data, &n, 0xb0, 0x3e); result(data, &n, 0x94c);
	imm(data, &n, 29, 0x801ffffcu); imm(data, &n, 4, 0x801fffffu);
	call(data, &n, 0xa0, 0x3f); /* unterminated format at RAM end; SP+16 out of RAM */
	imm(data, &n, 4, 0xffffffffu); call(data, &n, 0xa0, 0x3f); /* unmapped format */
	call(data, &n, 0xa0, 0x3e); call(data, &n, 0xb0, 0x3f); /* unmapped puts */
	imm(data, &n, 4, 1); imm(data, &n, 5, 0x801fffffu); imm(data, &n, 6, 0xffffffffu);
	call(data, &n, 0xa0, 3); result(data, &n, 0x950); /* disabled stdout byte count */
	imm(data, &n, 4, 0x41); imm(data, &n, 5, 1);
	call(data, &n, 0xa0, 9); result(data, &n, 0x954); /* putc's pinned disabled result */
	imm(data, &n, 29, 0x801fff00u);
	imm(data, &n, 4, 0x03000000u); call(data, &n, 0xa0, 0x48); /* actual GP1 display enable */
	call(data, &n, 0xa0, 0x4d); result(data, &n, 0x930); /* actual GPU status */
	imm(data, &n, 19, 0xbeef); emit(data, &n, 0x1000ffffu); emit(data, &n, 0);
	memcpy(data + PS1_EXE_HEADER_BYTES + 0x800, message, sizeof(message));
	assert(!fat_wr_put(vol, "/roms/ps1", "HLE.EXE", data, sizeof(data)));
	assert(!fat_open(vol, "/roms/ps1/HLE.EXE", file));
}
static void audio(void *ctx, const int16_t *samples, unsigned frames)
{
	(void)ctx; (void)samples; (void)frames;
	assert(pcsx_pico_bios_close() == PCSX_BIOS_BUSY);
	assert(pcsx_pico_bios_boot_state() == PCSX_BIOS_BUSY);
}
static void video(void *ctx, const struct pcsx_pico_frame *frame)
{
	(void)ctx; (void)frame;
	assert(pcsx_pico_bios_close() == PCSX_BIOS_BUSY);
	assert(pcsx_pico_bios_boot_state() == PCSX_BIOS_BUSY);
}
static void unchanged(psxRegisters *old, PcsxConfig *config)
{
	assert(!memcmp(old, &psxRegs, sizeof(*old)));
	assert(!memcmp(config, &Config, sizeof(*config)));
}

void pcsx_probe_bios_test(fat_vol *vol)
{
	size_t bytes = pcsx_pico_bios_bytes(), spu_bytes = pcsx_pico_spu_bytes(), gpu_bytes = pcsx_pico_gpu_bytes();
	uint8_t *raw = malloc(bytes + 32), *sraw = malloc(spu_bytes + 32), *graw = malloc(gpu_bytes + 128);
	uint8_t *scratch, *sound, *graphics;
	fat_file file;
	assert(raw && sraw && graw && bytes == 65536);
	assert(crc32(0, (const Bytef *)"123456789", 9) == 0xcbf43926u);
	assert(crc32(crc32(0, (const Bytef *)"1234", 4), (const Bytef *)"56789", 5) == 0xcbf43926u);
	scratch = (void *)(((uintptr_t)raw + 31u) & ~(uintptr_t)15u);
	sound = (void *)(((uintptr_t)sraw + 31u) & ~(uintptr_t)15u);
	graphics = (void *)(((uintptr_t)graw + 127u) & ~(uintptr_t)63u);
	program(vol, &file);
	psxRegisters old = psxRegs; PcsxConfig config = Config;
	memset(raw, 0xcc, bytes + 32);
	assert(pcsx_pico_bios_boot_state() == PCSX_BIOS_ARGUMENT);
	assert(pcsx_pico_bios_prepare(NULL, bytes, 0, 0) == PCSX_BIOS_ARGUMENT);
	assert(pcsx_pico_bios_prepare(scratch, bytes - 1, 0, 0) == PCSX_BIOS_ARGUMENT);
	assert(pcsx_pico_bios_prepare(scratch + 1, bytes, 0, 0) == PCSX_BIOS_ARGUMENT);
	assert(pcsx_pico_bios_prepare((void *)((uintptr_t)-16), bytes, 0, 0) == PCSX_BIOS_ARGUMENT);
	assert(pcsx_pico_bios_prepare(scratch, bytes, 2, 0) == PCSX_BIOS_ARGUMENT);
	assert(pcsx_pico_bios_prepare(scratch, bytes, 0, 2) == PCSX_BIOS_ARGUMENT);
	assert(pcsx_pico_bios_prepare(psxRegs.ptrs.psxM, bytes, 0, 0) == PCSX_BIOS_ARGUMENT);
	assert(pcsx_pico_bios_prepare(psxRegs.ptrs.psxR, bytes, 0, 0) == PCSX_BIOS_ARGUMENT);
	void *alias = (void *)(((uintptr_t)psxRegs.ptrs.memRLUT + 15u) & ~(uintptr_t)15u);
	assert(pcsx_pico_bios_prepare(alias, bytes, 0, 0) == PCSX_BIOS_ARGUMENT);
	unchanged(&old, &config);
	for (size_t i = 0; i < bytes + 32; i++) assert(raw[i] == 0xcc);
	for (unsigned region = 0; region < 2; region++) {
		Config.PsxStdIn = Config.PsxStdOut = region; /* accidental debug flags must not open host I/O */
		Config.PreciseExceptions = 1; Config.icache_emulation = region;
		psxMemOnIsolate(1); /* old session's cached RAM write LUT is disabled */
		memset(psxRegs.ptrs.psxR, 0xa7, 0x80000);
		assert(!pcsx_pico_bios_prepare(scratch, bytes, region, region));
		psxMemWrite32(&psxRegs, 0x80030000u, 0x1234abcd);
		assert(psxMu32(0x30000) == 0x1234abcdu);
		assert(psxRegs.ptrs.psxM[0x200000] == 0xff);
		assert(Config.HLE && Config.PsxType == region && Config.FractionalFramerate == (int)region);
		assert(pcsx_pico_bios_state() == PCSX_BIOS_PREPARED);
		assert(!strcmp((char *)psxRegs.ptrs.psxR + 0x12c, "CEX-3000 PCSX HLE"));
		assert(psxMu32(0xa0) >> 26 == 0x3b && psxMu32(0xb0) >> 26 == 0x3b);
		unsigned font_pixels = 0;
		for (unsigned i = 0x66000; i < 0x7f000; i++) font_pixels += psxRegs.ptrs.psxR[i] != 0;
		assert(font_pixels > 10000);
		/* The scratch lease ended; its contents are no longer part of HLE state. */
		memset(scratch, 0x5c, bytes);
		assert(pcsx_pico_bios_prepare(scratch, bytes, region, region) == PCSX_BIOS_BUSY);
		assert(pcsx_pico_boot_exe(&file, region, 0) == PS1_EXE_ARGUMENT);
		assert(pcsx_pico_bios_boot_state() == PCSX_BIOS_ARGUMENT);
		assert(!pcsx_pico_spu_open(sound, spu_bytes, audio, NULL));
		assert(pcsx_pico_bios_boot_state() == PCSX_BIOS_ARGUMENT);
		assert(!pcsx_pico_gpu_open(graphics, gpu_bytes, video, NULL));
		assert(!pcsx_pico_bios_boot_state());
		assert(pcsx_pico_bios_state() == PCSX_BIOS_READY);
		assert(pcsx_pico_bios_boot_state() == PCSX_BIOS_ARGUMENT);
		assert(pcsx_pico_bios_close() == PCSX_BIOS_BUSY);
		assert(!pcsx_pico_load_exe(&file));
		memset(psxRegs.ptrs.psxM + 0x1ffff0u, 0xcc, 16);
		assert(Config.HLE && psxRegs.pc == 0x80010000u && psxRegs.GPR.n.sp == 0x801fff00u);
		for (unsigned i = 0; i < 256 && psxRegs.GPR.r[19] != 0xbeef; i++)
			psxInt.ExecuteBlock(&psxRegs, EXEC_CALLER_OTHER);
		assert(psxRegs.GPR.r[19] == 0xbeef);
		assert(psxMu32(0x10940) == 0x7f && psxMu32(0x10944) == 0x7f);
		assert(!psxMu32(0x10948) && !psxMu32(0x1094c));
		assert(psxMu32(0x10950) == 0xffffffffu && psxMu32(0x10954) == 0xffffffffu);
		for (unsigned i = 0; i < 16; i++) assert(psxMu8(0x1ffff0u + i) == 0xcc);
		assert(psxRegs.ptrs.psxP[0] == 0xff && psxRegs.ptrs.psxP[15] == 0xff);
		assert(psxMu32(0x10900) == sizeof(message) - 1);
		assert(psxMu32(0x10904) == 0x80010840u);
		assert(!memcmp(psxRegs.ptrs.psxM + 0x10840, message, sizeof(message)));
		assert(psxMu32(0x10908) == 0x80020004u && psxMu32(0x1090c) == 0x80020004u);
		assert(psxMu32(0x10910) == 0x80020004u);
		for (unsigned i = 0; i < 32; i++) assert(psxMu8(0x20004 + i) == 0x5a);
		assert((psxMu32(0x10918) & 0xffff0000u) == 0xf1000000u);
		assert(psxMu32(0x1091c) == 1 && psxMu32(0x10920) == 0);
		assert(psxMu32(0x10924) == 1 && psxMu32(0x10928) == 0 && psxMu32(0x1092c) == 1);
		assert(!(psxMu32(0x10930) & (1u << 23)));
		assert(!pcsx_pico_gpu_present()); /* real callback rejects HLE lifecycle reentry */
		assert(!pcsx_pico_gpu_close()); assert(!pcsx_pico_spu_close());
		assert(!pcsx_pico_bios_close() && !Config.HLE && pcsx_pico_bios_state() == PCSX_BIOS_CLOSED);
		for (size_t i = 0; i < bytes; i++) assert(scratch[i] == 0x5c);
		for (uint8_t *p = raw; p < scratch; p++) assert(*p == 0xcc);
		for (uint8_t *p = scratch + bytes; p < raw + bytes + 32; p++) assert(*p == 0xcc);
		printf("PCSX real BIOS HLE passed: region=%u strlen/memcpy/heap/events/GPU/native-no-terminal, %u font bytes\n", region, font_pixels);
	}
	Config.PsxStdIn = Config.PsxStdOut = 0;
	free(raw); free(sraw); free(graw);
}
