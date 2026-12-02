/* SPDX-License-Identifier: GPL-2.0-or-later
 * Original MIPS CD-command program and synthetic Mode-2/Form-1 sectors only. */
#include "pcsx_cd.h"
#include "pcsx_exe.h"
#include "pcsx_timing.h"
#include "pcsx_gpu.h"
#include "pcsx_spu.h"
#include "probe_services.h"
#include "../../emu/gba/fat_wr.h"
#include "cdrom.h"
#include "cdrom-async.h"
#include "misc.h"
#include "psxevents.h"
#include "psxinterpreter.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SECTORS 8u
#define DEST 0x14000u
static unsigned bcd(unsigned value) { return value / 10u * 16u + value % 10u; }
static uint8_t sample(unsigned lba, unsigned i) { return (uint8_t)(lba * 29u + i * 7u + 3u); }
static void disc_fixture(fat_vol *vol, fat_file *file)
{
	uint8_t *data = calloc(SECTORS, PS1_DISC_SECTOR_BYTES);
	assert(data);
	for (unsigned lba = 0; lba < SECTORS; lba++) {
		uint8_t *p = data + lba * PS1_DISC_SECTOR_BYTES;
		memset(p + 1, 0xff, 10); p[12] = 0; p[13] = 2; p[14] = bcd(lba); p[15] = 2;
		p[18] = p[22] = 8; /* duplicated data/Form-1 subheader */
		for (unsigned i = 0; i < 2048; i++) p[24 + i] = sample(lba, i);
	}
	assert(!fat_wr_put(vol, "/roms/ps1", "DATA.BIN", data, SECTORS * PS1_DISC_SECTOR_BYTES));
	assert(!fat_open(vol, "/roms/ps1/DATA.BIN", file));
	data[15] = 1;
	assert(!fat_wr_put(vol, "/roms/ps1", "BADCD.BIN", data, SECTORS * PS1_DISC_SECTOR_BYTES));
	free(data);
}
static void put32(uint8_t *p, u32 v)
{ p[0] = (u8)v; p[1] = (u8)(v >> 8); p[2] = (u8)(v >> 16); p[3] = (u8)(v >> 24); }
static void emit(uint8_t *data, unsigned *n, u32 op)
{ assert(*n < 1024); put32(data + PS1_EXE_HEADER_BYTES + (*n)++ * 4, op); }
static void byte(uint8_t *data, unsigned *n, unsigned reg, unsigned value)
{ emit(data, n, 0x34090000u | value); emit(data, n, 0xa1090000u | reg); }
static void word(uint8_t *data, unsigned *n, unsigned reg, u32 value)
{
	emit(data, n, 0x3c090000u | (value >> 16)); emit(data, n, 0x35290000u | (value & 0xffffu));
	emit(data, n, 0xad090000u | reg);
}
static void irq(uint8_t *data, unsigned *n, unsigned wanted)
{
	byte(data, n, 0x1800, 1);
	emit(data, n, 0x91091803u); emit(data, n, 0); emit(data, n, 0x31290007u);
	emit(data, n, 0x240a0000u | wanted); emit(data, n, 0x152afffbu); emit(data, n, 0);
}
static void response(uint8_t *data, unsigned *n, unsigned offset)
{ emit(data, n, 0x91091801u); emit(data, n, 0); emit(data, n, 0xa2090000u | offset); }
static void ack(uint8_t *data, unsigned *n)
{ byte(data, n, 0x1803, 0x1f); byte(data, n, 0x1800, 0); }
static void command(uint8_t *data, unsigned *n, unsigned cmd, unsigned offset)
{
	byte(data, n, 0x1801, cmd); irq(data, n, 3); response(data, n, offset); ack(data, n);
}
static void program(fat_vol *vol, fat_file *file, unsigned lba, int fail)
{
	uint8_t data[PS1_EXE_HEADER_BYTES + 4096] = {0};
	unsigned n = 0;
	memcpy(data, "PS-X EXE", 8); put32(data + 0x10, 0x80010000u);
	put32(data + 0x18, 0x80010000u); put32(data + 0x1c, 4096);
	emit(data, &n, 0x3c081f80u); emit(data, &n, 0x3c108001u); emit(data, &n, 0x36103000u); /* MMIO/results */
	byte(data, &n, 0x1800, 1); byte(data, &n, 0x1802, 0x1f); byte(data, &n, 0x1800, 0); /* IRQ mask */
	command(data, &n, 1, 0); /* Nop clears sticky shell status */
	byte(data, &n, 0x1801, 19); irq(data, &n, 3); /* actual GetTN */
	response(data, &n, 1); response(data, &n, 2); response(data, &n, 3); ack(data, &n);
	byte(data, &n, 0x1802, 0); command(data, &n, 14, 4); /* 2048-byte mode */
	byte(data, &n, 0x1802, 0); byte(data, &n, 0x1802, 2); byte(data, &n, 0x1802, bcd(lba));
	command(data, &n, 2, 5); command(data, &n, 6, 6); /* Setloc, ReadN acknowledgement */
	irq(data, &n, fail ? 5 : 1); response(data, &n, 7); ack(data, &n); /* DiskError or DataReady */
	if (!fail) {
		byte(data, &n, 0x1803, 0x80); /* enable actual sector FIFO */
		word(data, &n, 0x10f0, 0x8000); word(data, &n, 0x10f4, 0x7f880000u);
		word(data, &n, 0x10b0, DEST); word(data, &n, 0x10b4, 512); word(data, &n, 0x10b8, 0x11000000u);
		emit(data, &n, 0x8d0910b8u); emit(data, &n, 0); emit(data, &n, 0x3c0a0100u);
		emit(data, &n, 0x012a4824u); emit(data, &n, 0x1520fffbu); emit(data, &n, 0);
	}
	emit(data, &n, 0x3411beefu); emit(data, &n, 0x1000ffffu); emit(data, &n, 0);
	assert(!fat_wr_put(vol, "/roms/ps1", "CDREAD.EXE", data, sizeof(data)));
	assert(!fat_open(vol, "/roms/ps1/CDREAD.EXE", file));
}
struct fault { fat_read_fn rd; void *ctx; int fail; unsigned hits; };
static unsigned failing_read(void *ctx, uint32_t lba, uint32_t n, void *dst)
{
	struct fault *f = ctx;
	if (f->fail) { f->hits++; return 0; }
	return f->rd(f->ctx, lba, n, dst);
}
static void video(void *ctx, const struct pcsx_pico_frame *frame)
{ (void)ctx; (void)frame; assert(pcsx_pico_cd_close() == PCSX_CD_BUSY); }
static void audio(void *ctx, const int16_t *samples, unsigned frames)
{ (void)ctx; (void)samples; (void)frames; assert(pcsx_pico_cd_close() == PCSX_CD_BUSY); }

static void machine(fat_vol *vol, const fat_file *disc, unsigned lba, int fail)
{
	size_t sb = pcsx_pico_spu_bytes(), gb = pcsx_pico_gpu_bytes();
	uint8_t *sraw = malloc(sb + 32), *graw = malloc(gb + 128);
	void *sound = (void *)(((uintptr_t)sraw + 31u) & ~(uintptr_t)15u);
	void *graphics = (void *)(((uintptr_t)graw + 127u) & ~(uintptr_t)63u);
	fat_file exe;
	assert(sraw && graw); program(vol, &exe, lba, fail); assert(!pcsx_pico_boot_exe(&exe, 0, 0));
	assert(pcsx_pico_cd_open(disc) == PCSX_CD_ARGUMENT);
	assert(!pcsx_pico_spu_open(sound, sb, audio, NULL)); assert(!pcsx_pico_gpu_open(graphics, gb, video, NULL));
	fat_file malformed;
	assert(!fat_open(vol, "/roms/ps1/BADCD.BIN", &malformed));
	assert(pcsx_pico_cd_open(&malformed) == PCSX_CD_MEDIA && !pcsx_pico_cd_live());
	assert(!pcsx_pico_cd_open(disc)); pcsx_probe_allow_frames(1);
	assert(pcsx_pico_cd_open(disc) == PCSX_CD_BUSY);
	assert(pcsx_pico_spu_close() == PCSX_SPU_BUSY && pcsx_pico_gpu_close() == PCSX_GPU_BUSY);
	assert(pcsx_pico_boot_exe(&exe, 0, 0) == PS1_EXE_ARGUMENT && pcsx_pico_timing_reset(0, 0) < 0);
	if (fail) ((struct fault *)disc->v->ctx)->fail = 1; /* fail only after first-sector validation */
	memset(psxRegs.ptrs.psxM + DEST - 16, 0xcc, 2080);
	for (unsigned i = 0; i < 60000 && psxRegs.GPR.r[17] != 0xbeef; i++) {
		psxInt.ExecuteBlock(&psxRegs, EXEC_CALLER_OTHER);
		/* Idle polling advances to the real next device deadline, dispatching
		 * actual CD/root-counter/GPU/SPU events rather than faking responses. */
		if ((s32)(psxRegs.next_interupt - psxRegs.cycle) > 0) psxRegs.cycle = psxRegs.next_interupt;
		gen_interupt(&psxRegs.CP0);
	}
	assert(psxRegs.GPR.r[17] == 0xbeef && psxMu8(0x13002) == 1 && psxMu8(0x13003) == 1);
	assert(psxHu32(0x1070) & 4); /* actual CD command/data IRQ */
	if (fail) {
		assert(psxMu8(0x13007) & 1); assert(!cdra_getBuffer());
		for (unsigned i = 0; i < 2048; i++) assert(psxMu8(DEST + i) == 0xcc);
		((struct fault *)disc->v->ctx)->fail = 0;
	} else {
		assert(!(psxMu8(0x13007) & 1) && (psxMu8(0x13007) & 0x20));
		for (unsigned i = 0; i < 2048; i++) assert(psxMu8(DEST + i) == sample(lba, i));
		assert(!(psxHu32(0x10b8) & 0x01000000u) && (psxHu32(0x10f4) & (1u << 27)));
		memset(psxRegs.ptrs.psxM + 0x1ffffc, 0x5c, 68);
		psxMemWrite32(&psxRegs, 0x1f8010b0, 0x1ffffc); psxMemWrite32(&psxRegs, 0x1f8010b4, 2);
		psxMemWrite32(&psxRegs, 0x1f8010b8, 0x11000000u);
		for (unsigned i = 0; i < 68; i++) assert(psxRegs.ptrs.psxM[0x1ffffc + i] == 0x5c);
	}
	for (unsigned i = 0; i < 16; i++) assert(psxMu8(DEST - 16 + i) == 0xcc && psxMu8(DEST + 2048 + i) == 0xcc);
	assert(!pcsx_pico_spu_flush(psxRegs.cycle));
	psxRegs.interrupt |= (1u << PSXINT_CDRDMA) | (1u << PSXINT_GPUDMA);
	HW_DMA_ICR = SWAPu32((1u << 27) | (1u << 26)); psxHu32ref(0x1070) |= SWAPu32(0x14);
	assert(!pcsx_pico_cd_close()); assert(!pcsx_pico_cd_live() && !cdra_getBuffer());
	assert(!(psxRegs.interrupt & (1u << PSXINT_CDRDMA)) && (psxRegs.interrupt & (1u << PSXINT_GPUDMA)));
	assert((psxHu32(0x10f4) & ((1u << 27) | (1u << 26))) == (1u << 26));
	assert((psxHu32(0x1070) & 0x14) == 0x10);
	assert(!pcsx_pico_gpu_close()); assert(!pcsx_pico_spu_close());
	printf("PCSX real MIPS CD commands/FIFO/IRQ/DMA3 passed: LBA=%u error=%d\n", lba, fail);
	free(sraw); free(graw);
}
void pcsx_probe_cd_test(fat_vol *vol)
{
	uint8_t raw[PS1_DISC_SECTOR_BYTES];
	fat_file file, bad;
	struct ps1_disc image, saved;
	disc_fixture(vol, &file); memset(&image, 0x5c, sizeof(image)); saved = image;
	bad = file; bad.size--;
	assert(ps1_disc_open(&bad, &image) == PS1_DISC_FORMAT && !memcmp(&saved, &image, sizeof(image)));
	assert(!ps1_disc_open(&file, &image) && image.sectors == SECTORS);
	assert(!ps1_disc_read(&image, SECTORS - 1, raw, sizeof(raw)) && raw[24] == sample(SECTORS - 1, 0));
	assert(ps1_disc_read(&image, SECTORS, raw, sizeof(raw)) == PS1_DISC_ARGUMENT);
	for (unsigned i = 0; i < sizeof(raw); i++) assert(!raw[i]);
	assert(!fat_open(vol, "/roms/ps1/BADCD.BIN", &bad));
	assert(!ps1_disc_open(&bad, &image) && ps1_disc_read(&image, 0, raw, sizeof(raw)) == PS1_DISC_FORMAT);
	for (unsigned i = 0; i < sizeof(raw); i++) assert(!raw[i]);
	assert(calcCrc((const u8 *)"123456789", 9) == 0xce3cu);
	machine(vol, &file, 1, 0); machine(vol, &file, 7, 0); /* also clean reopen */
	fat_vol broken = *vol; struct fault fault = {vol->rd, vol->ctx, 0, 0};
	broken.rd = failing_read; broken.ctx = &fault; file.v = &broken;
	machine(vol, &file, 1, 1); assert(fault.hits);
}
