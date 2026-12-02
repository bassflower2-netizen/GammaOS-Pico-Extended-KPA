/* SPDX-License-Identifier: GPL-2.0-or-later
 * Original MIPS serial program and original card contents; no game/BIOS data. */
#include "pcsx_io.h"
#include "pcsx_exe.h"
#include "pcsx_bios.h"
#include "pcsx_gpu.h"
#include "pcsx_spu.h"
#include "pcsx_timing.h"
#include "probe_services.h"
#include "../../emu/ps1/ps1_cards.h"
#include "../../emu/gba/fat_wr.h"
#include "sio.h"
#include "psxevents.h"
#include "psxinterpreter.h"
#include "psxhw.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void put32(uint8_t *p, u32 v)
{ p[0] = (u8)v; p[1] = (u8)(v >> 8); p[2] = (u8)(v >> 16); p[3] = (u8)(v >> 24); }
static void emit(uint8_t *data, unsigned *n, u32 op)
{ assert(*n < 2048); put32(data + PS1_EXE_HEADER_BYTES + (*n)++ * 4, op); }

static void serial_program(fat_vol *vol, fat_file *file, unsigned slot, const uint8_t *tx, unsigned count)
{
	uint8_t data[PS1_EXE_HEADER_BYTES + 8192] = {0};
	unsigned n = 0;
	assert(count <= 140 && slot < 2);
	memcpy(data, "PS-X EXE", 8); put32(data + 0x10, 0x80010000u);
	put32(data + 0x18, 0x80010000u); put32(data + 0x1c, 8192);
	emit(data, &n, 0x3c081f80u); /* t0 = MMIO base */
	emit(data, &n, 0x3c108001u); emit(data, &n, 0x36108000u); /* s0 = results at 0x18000 */
	emit(data, &n, 0xa500104au); /* deselect cancels the last transaction */
	emit(data, &n, 0x34091003u | (slot << 13)); emit(data, &n, 0xa509104au); /* select, ACK IRQ */
	for (unsigned i = 0; i < count; i++) {
		emit(data, &n, 0x34090000u | tx[i]); emit(data, &n, 0xa1091040u); /* sb TX */
		emit(data, &n, 0x340a0190u); /* 400 iterations: cross real SIO IRQ deadline */
		emit(data, &n, 0x254affffu); emit(data, &n, 0x1540fffeu); emit(data, &n, 0);
		emit(data, &n, 0x910b1040u); emit(data, &n, 0); /* lbu RX, load delay */
		emit(data, &n, 0xa20b0000u | i);
	}
	emit(data, &n, 0x3411beefu); emit(data, &n, 0x1000ffffu); emit(data, &n, 0);
	assert(!fat_wr_put(vol, "/roms/ps1", "SERIAL.EXE", data, sizeof(data)));
	assert(!fat_open(vol, "/roms/ps1/SERIAL.EXE", file));
}
static void run(fat_vol *vol, unsigned slot, const uint8_t *tx, unsigned count)
{
	fat_file file;
	serial_program(vol, &file, slot, tx, count);
	memset(psxRegs.ptrs.psxM + 0x18000, 0xee, 256);
	assert(!pcsx_pico_load_exe(&file)); psxRegs.GPR.r[17] = 0;
	for (unsigned i = 0; i < 100000 && psxRegs.GPR.r[17] != 0xbeef; i++)
		psxInt.ExecuteBlock(&psxRegs, EXEC_CALLER_OTHER);
	assert(psxRegs.GPR.r[17] == 0xbeef);
	assert(psxHu32(0x1070) & 0x80); /* actual scheduled SIO interrupt */
}
static void write_card(fat_vol *vol, unsigned slot, unsigned sector, const uint8_t *data, int corrupt)
{
	uint8_t tx[138] = {0x81, 0x57, 0, 0};
	tx[4] = sector >> 8; tx[5] = sector;
	memcpy(tx + 6, data, 128); tx[134] = tx[4] ^ tx[5];
	for (unsigned i = 0; i < 128; i++) tx[134] ^= data[i];
	tx[134] ^= !!corrupt;
	run(vol, slot, tx, sizeof(tx));
	assert(psxMu8(0x18089) == (corrupt ? 0x4e : 0x47));
}
static void read_card(fat_vol *vol, unsigned slot, unsigned sector, const uint8_t *expected)
{
	uint8_t tx[140] = {0x81, 0x52, 0, 0};
	uint8_t checksum = (uint8_t)(sector >> 8) ^ (uint8_t)sector;
	tx[4] = sector >> 8; tx[5] = sector;
	run(vol, slot, tx, sizeof(tx));
	assert(psxMu8(0x18006) == 0x5c && psxMu8(0x18007) == 0x5d);
	assert(!memcmp(psxRegs.ptrs.psxM + 0x1800a, expected, 128));
	for (unsigned i = 0; i < 128; i++) checksum ^= expected[i];
	assert(psxMu8(0x1808a) == checksum && psxMu8(0x1808b) == 0x47);
}
static void audio(void *ctx, const int16_t *samples, unsigned frames)
{ (void)ctx; (void)samples; (void)frames; assert(pcsx_pico_io_close(1) == PCSX_IO_BUSY); }
static void video(void *ctx, const struct pcsx_pico_frame *frame)
{ (void)ctx; (void)frame; assert(pcsx_pico_pad_set(0, 0, 1) == PCSX_IO_BUSY); }
struct short_read {
	fat_read_fn rd;
	void *ctx;
	uintptr_t lo;
	unsigned hits;
};
static unsigned short_card_read(void *ctx, uint32_t lba, uint32_t count, void *dst)
{
	struct short_read *f = ctx;
	uintptr_t p = (uintptr_t)dst;
	if (p >= f->lo && p - f->lo < PCSX_CARD_BYTES) { f->hits++; return 0; }
	return f->rd(f->ctx, lba, count, dst);
}

void pcsx_probe_io_test(fat_vol *vol)
{
	const uint8_t poll[] = {1, 0x42, 0, 0, 0};
	uint8_t pattern[128], other[128], bad[128], *images[2];
	uint64_t revision, stale;
	size_t sound_bytes = pcsx_pico_spu_bytes(), gpu_bytes = pcsx_pico_gpu_bytes();
	uint8_t *sraw = malloc(sound_bytes + 32), *graw = malloc(gpu_bytes + 128);
	void *sound = (void *)(((uintptr_t)sraw + 31u) & ~(uintptr_t)15u);
	void *graphics = (void *)(((uintptr_t)graw + 127u) & ~(uintptr_t)63u);
	fat_file file;
	fat_write_fn writer = vol->wr;
	images[0] = malloc(PCSX_CARD_BYTES); images[1] = malloc(PCSX_CARD_BYTES);
	assert(sraw && graw && images[0] && images[1]);
	for (unsigned i = 0; i < 128; i++) { pattern[i] = (uint8_t)(i * 13 + 7); other[i] = ~pattern[i]; bad[i] = pattern[i] ^ 0x5a; }
	serial_program(vol, &file, 0, poll, sizeof(poll));
	assert(!pcsx_pico_boot_exe(&file, 0, 0));
	assert(pcsx_pico_io_open(NULL, NULL, PCSX_CARD_BYTES - 1, 3) == PCSX_IO_ARGUMENT);
	assert(pcsx_pico_io_open(NULL, NULL, PCSX_CARD_BYTES, 4) == PCSX_IO_ARGUMENT);
	assert(!pcsx_pico_io_live() && !pcsx_pico_card_dirty());
	assert(!pcsx_pico_io_open(NULL, NULL, PCSX_CARD_BYTES, 3));
	assert(pcsx_pico_card_dirty() == 3 && Mcd1Data[0] == 'M' && Mcd1Data[1] == 'C');
	assert(pcsx_pico_io_open(NULL, NULL, PCSX_CARD_BYTES, 3) == PCSX_IO_BUSY);
	assert(pcsx_pico_io_close(0) == PCSX_IO_DIRTY);
	assert(pcsx_pico_boot_exe(&file, 0, 0) == PS1_EXE_ARGUMENT);
	assert(pcsx_pico_timing_reset(0, 0) < 0);
	assert(pcsx_pico_bios_prepare(sound, sound_bytes, 0, 0) == PCSX_BIOS_BUSY);
	assert(!pcsx_pico_spu_open(sound, sound_bytes, audio, NULL));
	assert(!pcsx_pico_gpu_open(graphics, gpu_bytes, video, NULL));
	pcsx_probe_allow_frames(1);
	assert(pcsx_pico_pad_set(2, 0, 1) == PCSX_IO_ARGUMENT);
	assert(!pcsx_pico_pad_set(0, 0x4018, 1)); assert(!pcsx_pico_pad_set(1, 0x2020, 1));
	run(vol, 0, poll, sizeof(poll));
	assert(psxMu8(0x18000) == 0xff && psxMu8(0x18001) == 0x41 && psxMu8(0x18002) == 0x5a);
	assert(psxMu8(0x18003) == 0xe7 && psxMu8(0x18004) == 0xbf);
	run(vol, 1, poll, sizeof(poll)); assert(psxMu8(0x18003) == 0xdf && psxMu8(0x18004) == 0xdf);
	assert(!pcsx_pico_pad_set(1, 0, 0)); run(vol, 1, poll, sizeof(poll)); assert(psxMu8(0x18001) == 0xff);
	assert(!pcsx_pico_card_copy(0, images[0], PCSX_CARD_BYTES, &stale));
	write_card(vol, 0, 1023, pattern, 0); read_card(vol, 0, 1023, pattern);
	assert(pcsx_pico_card_ack(0, stale) == PCSX_IO_DIRTY);
	assert(!pcsx_pico_card_copy(0, images[0], PCSX_CARD_BYTES, &revision));
	write_card(vol, 0, 1023, bad, 1); read_card(vol, 0, 1023, pattern);
	assert(!pcsx_pico_card_ack(0, revision)); /* bad checksum did not create a revision */
	assert(pcsx_pico_card_dirty() == 2);
	const uint8_t invalid[] = {0x81, 0x52, 0, 0, 4, 0, 0};
	run(vol, 0, invalid, sizeof(invalid)); assert(psxMu8(0x18005) == 0xff && psxMu8(0x18006) == 0xff);
	assert(!memcmp(Mcd1Data + 1023 * 128, pattern, 128));
	write_card(vol, 1, 1, other, 0); read_card(vol, 1, 1, other);
	for (unsigned slot = 0; slot < 2; slot++) {
		assert(!pcsx_pico_card_copy(slot, images[slot], PCSX_CARD_BYTES, &revision));
		unsigned old_dirty = pcsx_pico_card_dirty();
		fat_set_writer(vol, NULL);
		assert(ps1_card_sd_write(vol, slot, images[slot], PCSX_CARD_BYTES) == PS1_CARD_IO);
		assert(pcsx_pico_card_dirty() == old_dirty);
		fat_set_writer(vol, writer);
		assert(!ps1_card_sd_write(vol, slot, images[slot], PCSX_CARD_BYTES));
		assert(!pcsx_pico_card_ack(slot, revision));
		memset(images[slot], 0xcc, PCSX_CARD_BYTES);
		assert(!ps1_card_sd_read(vol, slot, images[slot], PCSX_CARD_BYTES));
		assert(!memcmp(images[slot], slot ? Mcd2Data : Mcd1Data, PCSX_CARD_BYTES));
	}
	assert(!pcsx_pico_card_dirty());
	{
		fat_vol broken = *vol;
		struct short_read failure = {vol->rd, vol->ctx, (uintptr_t)images[0], 0};
		broken.rd = short_card_read; broken.ctx = &failure;
		assert(ps1_card_sd_read(&broken, 0, images[0], PCSX_CARD_BYTES) == PS1_CARD_IO);
		assert(failure.hits);
		for (unsigned i = 0; i < PCSX_CARD_BYTES; i++) assert(!images[0][i]);
	}
	/* Bad card size rejects before replacing RAM or formatting anything. */
	assert(!fat_wr_put(vol, "/saves/ps1", "CARD1.MCD", pattern, 128));
	memset(images[0], 0xcc, PCSX_CARD_BYTES);
	assert(ps1_card_sd_read(vol, 0, images[0], PCSX_CARD_BYTES) == PS1_CARD_FORMAT);
	for (unsigned i = 0; i < PCSX_CARD_BYTES; i++) assert(images[0][i] == 0xcc);
	assert(!pcsx_pico_card_copy(0, images[0], PCSX_CARD_BYTES, &revision));
	assert(!ps1_card_sd_write(vol, 0, images[0], PCSX_CARD_BYTES));
	psxMemWrite16(&psxRegs, 0x1f80104a, 0); psxMemWrite16(&psxRegs, 0x1f80104a, 0x1003);
	psxMemWrite8(&psxRegs, 0x1f801040, 1); /* close during a partial poll */
	assert(psxRegs.interrupt & (1u << PSXINT_SIO));
	psxHu32ref(0x1070) |= SWAPu32(0x90);
	psxHwWriteImask(0x80); psxRegs.CP0.n.Cause |= 0x400;
	assert(!pcsx_pico_io_close(0));
	assert(!(psxRegs.interrupt & (1u << PSXINT_SIO)) && (psxHu32(0x1070) & 0x90) == 0x10);
	assert(!(psxRegs.CP0.n.Cause & 0x400)); psxHwWriteImask(0);
	assert(!pcsx_pico_io_open(images[0], images[1], PCSX_CARD_BYTES, 3));
	assert(!pcsx_pico_card_dirty()); read_card(vol, 0, 1023, pattern); read_card(vol, 1, 1, other);
	run(vol, 0, poll, sizeof(poll)); assert(psxMu8(0x18001) == 0xff); /* no stuck input on reuse */
	assert(!pcsx_pico_io_close(0));
	assert(!pcsx_pico_gpu_close()); assert(!pcsx_pico_spu_close());
	printf("PCSX real MIPS SIO pads/IRQ and two raw FAT cards passed: checksum/bounds/revisions/reopen\n");
	free(images[0]); free(images[1]); free(sraw); free(graw);
}
