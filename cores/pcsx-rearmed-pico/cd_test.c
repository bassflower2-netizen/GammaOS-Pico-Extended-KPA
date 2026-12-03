/* SPDX-License-Identifier: GPL-2.0-or-later
 * Original MIPS CD-command program and synthetic raw Mode-1/2 data sectors. */
#include "pcsx_cd.h"
#include "pcsx_state.h"
#include "cd_state_layout.h"
#include "cdrom_state_layout.h"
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
#include "cooked_vectors.h"

#define SECTORS 8u
#define DEST 0x14000u
#define COOKED 3u /* harness selection; production disc mode remains Mode-1 */
static unsigned bcd(unsigned value) { return value / 10u * 16u + value % 10u; }
static uint8_t sample(unsigned lba, unsigned i)
{ return i == 2 ? 0x44 : (uint8_t)(lba * 29u + i * 7u + 3u); } /* payload must not be an XA filter */
static void disc_fixture(fat_vol *vol, fat_file *file)
{
	uint8_t *data = calloc(SECTORS, PS1_DISC_SECTOR_BYTES);
	assert(data);
	for (unsigned lba = 0; lba < SECTORS; lba++) {
		uint8_t *p = data + lba * PS1_DISC_SECTOR_BYTES;
		memset(p + 1, 0xff, 10); p[12] = 0; p[13] = 2; p[14] = bcd(lba); p[15] = 2;
		p[18] = p[22] = 8; /* duplicated data/Form-1 subheader */
		for (unsigned i = 0; i < 2048; i++) p[24 + i] = sample(lba, i);
		for (unsigned i = 2072; i < PS1_DISC_SECTOR_BYTES; i++) p[i] = sample(lba, i);
	}
	assert(!fat_wr_put(vol, "/roms/ps1", "DATA.BIN", data, SECTORS * PS1_DISC_SECTOR_BYTES));
	assert(!fat_open(vol, "/roms/ps1/DATA.BIN", file));
	data[15] = 0;
	assert(!fat_wr_put(vol, "/roms/ps1", "BADCD.BIN", data, SECTORS * PS1_DISC_SECTOR_BYTES));
	data[15] = 2;
	for (unsigned lba = 0; lba < SECTORS; lba++) {
		uint8_t *p = data + lba * PS1_DISC_SECTOR_BYTES;
		memmove(p + 16, p + 24, 2048); p[15] = 1;
		memset(p + 2068, 0, 8); /* Mode-1 reserved bytes */
	}
	assert(!fat_wr_put(vol, "/roms/ps1", "DATA1.BIN", data, SECTORS * PS1_DISC_SECTOR_BYTES));
	static const char cue[] = "FILE DATA1.BIN BINARY\nTRACK 01 MODE1/2352\nINDEX 01 00:00:00\n";
	assert(!fat_wr_put(vol, "/roms/ps1", "DATA1.CUE", cue, sizeof(cue) - 1));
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
static void program(fat_vol *vol, fat_file *file, unsigned lba, int fail, unsigned mode, unsigned pio)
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
	byte(data, &n, 0x1802, mode); command(data, &n, 14, 4);
	byte(data, &n, 0x1802, 0); byte(data, &n, 0x1802, 2); byte(data, &n, 0x1802, bcd(lba));
	command(data, &n, 2, 5); command(data, &n, 6, 6); /* Setloc, ReadN acknowledgement */
	irq(data, &n, fail ? 5 : 1); response(data, &n, 7); ack(data, &n); /* DiskError or DataReady */
	if (!fail) {
		byte(data, &n, 0x1803, 0x80); /* enable actual sector FIFO */
		for (unsigned i = 0; i < pio; i++) {
			emit(data, &n, 0x91091802u); emit(data, &n, 0); emit(data, &n, 0xa2091000u | i);
		}
		word(data, &n, 0x10f0, 0x8000); word(data, &n, 0x10f4, 0x7f880000u);
		unsigned bytes = mode & 0x20 ? 2340u : 2048u;
		word(data, &n, 0x10b0, DEST + pio); word(data, &n, 0x10b4, (bytes - pio) / 4u); word(data, &n, 0x10b8, 0x11000000u);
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
static unsigned cd_callbacks;
static void video(void *ctx, const struct pcsx_pico_frame *frame)
{
	(void)ctx; (void)frame; cd_callbacks++;
	assert(pcsx_pico_cd_close() == PCSX_CD_BUSY);
	assert(pcsx_pico_cd_capture(NULL) == PCSX_CD_BUSY);
	assert(pcsx_pico_cd_snapshot_restore(NULL, 0) == PCSX_CD_BUSY);
}
static void audio(void *ctx, const int16_t *samples, unsigned frames)
{
	(void)ctx; (void)samples; (void)frames; cd_callbacks++;
	assert(pcsx_pico_cd_close() == PCSX_CD_BUSY);
	assert(pcsx_pico_cd_capture(NULL) == PCSX_CD_BUSY);
	assert(pcsx_pico_cd_snapshot_restore(NULL, 0) == PCSX_CD_BUSY);
}

static uint32_t checksum(const uint8_t *data, unsigned bytes)
{
	uint32_t crc = 0xffffffffu;
	for (unsigned i = 0; i < bytes; i++) {
		crc ^= data[i];
		for (unsigned bit = 0; bit < 8; bit++) crc = (crc >> 1) ^ ((crc & 1u) ? 0xedb88320u : 0);
	}
	return ~crc;
}
static void cooked_media(fat_vol *vol)
{
	const unsigned sectors = 76, prefix = 2;
	uint8_t *data = calloc(sectors + prefix, PS1_DISC_DATA_BYTES); assert(data);
	for (unsigned lba = 0; lba < sectors; lba++)
		for (unsigned i = 0; i < PS1_DISC_DATA_BYTES; i++) data[(lba + prefix) * PS1_DISC_DATA_BYTES + i] = sample(lba, i);
	assert(!fat_wr_put(vol, "/roms/ps1", "DATA.ISO", data + prefix * PS1_DISC_DATA_BYTES, sectors * PS1_DISC_DATA_BYTES));
	assert(!fat_wr_put(vol, "/roms/ps1", "ZERO.ISO", data, PS1_DISC_DATA_BYTES));
	memset(data, 0xa5, prefix * PS1_DISC_DATA_BYTES);
	assert(!fat_wr_put(vol, "/roms/ps1", "SLICE.BIN", data, (sectors + prefix) * PS1_DISC_DATA_BYTES));
	static const char cue[] = "FILE SLICE.BIN BINARY\nTRACK 01 MODE1/2048\nINDEX 01 00:00:02\n";
	assert(!fat_wr_put(vol, "/roms/ps1", "COOKED.CUE", cue, sizeof(cue) - 1)); free(data);
	struct ps1_disc disc, old;
	uint8_t raw[PS1_DISC_SECTOR_BYTES + 32], sliced[PS1_DISC_SECTOR_BYTES];
	for (unsigned n = 0; n < sizeof(cooked_vectors) / sizeof(cooked_vectors[0]); n++) {
		unsigned lba = cooked_vectors[n].lba;
		assert(!ps1_media_open(vol, cooked_vectors[n].pattern ? "/roms/ps1/DATA.ISO" : "/roms/ps1/ZERO.ISO", &disc));
		assert(disc.mode == PS1_DISC_MODE1 && disc.source_bytes == PS1_DISC_DATA_BYTES && !disc.first_sector);
		memset(raw, 0xcc, sizeof(raw)); assert(!ps1_disc_read(&disc, lba, raw + 16, PS1_DISC_SECTOR_BYTES));
		uint8_t *p = raw + 16;
		uint32_t edc = (uint32_t)p[2064] | (uint32_t)p[2065] << 8 | (uint32_t)p[2066] << 16 | (uint32_t)p[2067] << 24;
		assert(edc == cooked_vectors[n].edc && checksum(p, PS1_DISC_SECTOR_BYTES) == cooked_vectors[n].crc);
		for (unsigned i = 0; i < 16; i++) assert(raw[i] == 0xcc && raw[sizeof(raw) - 1 - i] == 0xcc);
		if (cooked_vectors[n].pattern) {
			assert(!ps1_media_open(vol, "/roms/ps1/COOKED.CUE", &disc));
			assert(disc.first_sector == prefix && disc.sectors == sectors && disc.source_bytes == PS1_DISC_DATA_BYTES);
			assert(!ps1_disc_read(&disc, lba, sliced, sizeof(sliced)) && !memcmp(sliced, p, sizeof(sliced)));
		}
	}
	old = disc;
	assert(ps1_disc_read(&disc, sectors, raw + 16, PS1_DISC_SECTOR_BYTES) == PS1_DISC_ARGUMENT);
	for (unsigned i = 16; i < sizeof(raw) - 16; i++) assert(!raw[i]);
	fat_file file, bad; assert(!fat_open(vol, "/roms/ps1/DATA.ISO", &file)); bad = file; bad.size--;
	assert(ps1_disc_open_cooked(&bad, 0, sectors, &disc) == PS1_DISC_FORMAT && !memcmp(&disc, &old, sizeof(disc)));
	assert(ps1_disc_open_cooked(&file, sectors, 1, &disc) == PS1_DISC_FORMAT && !memcmp(&disc, &old, sizeof(disc)));
	assert(ps1_disc_open_cooked(&file, 1, sectors, &disc) == PS1_DISC_FORMAT && !memcmp(&disc, &old, sizeof(disc)));
	assert(ps1_disc_open_cooked(&file, 0, 0, &disc) == PS1_DISC_FORMAT && !memcmp(&disc, &old, sizeof(disc)));
	struct fault fault = {vol->rd, vol->ctx, 1, 0}; fat_vol broken = *vol; broken.rd = failing_read; broken.ctx = &fault; file.v = &broken;
	assert(!ps1_disc_open_cooked(&file, 0, sectors, &disc));
	memset(raw, 0xcc, sizeof(raw)); assert(ps1_disc_read(&disc, 1, raw + 16, PS1_DISC_SECTOR_BYTES) == PS1_DISC_IO && fault.hits);
	for (unsigned i = 16; i < sizeof(raw) - 16; i++) assert(!raw[i]);
	for (unsigned i = 0; i < 16; i++) assert(raw[i] == 0xcc && raw[sizeof(raw) - 1 - i] == 0xcc);
	disc.source_bytes = 0; assert(ps1_disc_read(&disc, 0, raw + 16, PS1_DISC_SECTOR_BYTES) == PS1_DISC_ARGUMENT);
	puts("PS1 cooked ISO/CUE slices, EDC/P/Q golden sectors, MSF carry, read bounds and failure clearing passed");
}
/* Trusted state emitted by this exact controller, through production transport.
 * External state/container validation remains separate. */
static void exhausted_fifo_replay(void)
{
 uint8_t *bytes = malloc(65536); void *token; size_t size = 0, consumed = 0;
 assert(bytes && !pcsx_pico_state_begin(bytes, 65536, PCSX_STATE_WRITE, &token));
 assert(!(cdrRead0() & 0x40)); assert(!cdrFreeze(token, 1));
 assert(!pcsx_pico_state_finish(token, &size));
 cdrWrite0(0); cdrWrite3(0);
 assert(!pcsx_pico_state_begin(bytes, size, PCSX_STATE_READ, &token));
 assert(!cdrFreeze(token, 0) && !pcsx_pico_state_finish(token, &consumed) && consumed == size && !(cdrRead0() & 0x40));
 free(bytes);
}
static void machine(fat_vol *vol, const fat_file *disc, unsigned lba, int fail,
	unsigned format, unsigned mode, unsigned pio)
{
	size_t sb = pcsx_pico_spu_bytes(), gb = pcsx_pico_gpu_bytes();
	uint8_t *sraw = malloc(sb + 32), *graw = malloc(gb + 128);
	void *sound = (void *)(((uintptr_t)sraw + 31u) & ~(uintptr_t)15u);
	void *graphics = (void *)(((uintptr_t)graw + 127u) & ~(uintptr_t)63u);
	fat_file exe;
	unsigned bytes = mode & 0x20 ? 2340u : 2048u;
	assert(sraw && graw); program(vol, &exe, lba, fail, mode, pio); assert(!pcsx_pico_boot_exe(&exe, 0, 0));
	assert(pcsx_pico_cd_open(disc) == PCSX_CD_ARGUMENT);
	assert(!pcsx_pico_spu_open(sound, sb, audio, NULL)); assert(!pcsx_pico_gpu_open(graphics, gb, video, NULL));
	fat_file malformed;
	assert(!fat_open(vol, "/roms/ps1/BADCD.BIN", &malformed));
	assert(pcsx_pico_cd_open(&malformed) == PCSX_CD_MEDIA && !pcsx_pico_cd_live());
	assert(!(format == COOKED ? pcsx_pico_cd_open_path(disc->v, "/roms/ps1/DATA.ISO") :
		format == PS1_DISC_MODE1 ? pcsx_pico_cd_open_path(disc->v, "/roms/ps1/DATA1.CUE") : pcsx_pico_cd_open(disc)));
	struct CdrStat status; assert(!cdra_getStatus(&status) && status.mode1 == (format != PS1_DISC_MODE2));
	pcsx_probe_allow_frames(1);
	assert(pcsx_pico_cd_open(disc) == PCSX_CD_BUSY);
	assert(pcsx_pico_spu_close() == PCSX_SPU_BUSY && pcsx_pico_gpu_close() == PCSX_GPU_BUSY);
	assert(pcsx_pico_boot_exe(&exe, 0, 0) == PS1_EXE_ARGUMENT && pcsx_pico_timing_reset(0, 0) < 0);
	if (fail) ((struct fault *)disc->v->ctx)->fail = 1; /* fail only after first-sector validation */
	memset(psxRegs.ptrs.psxM + DEST - 16, 0xcc, bytes + 32);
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
		for (unsigned i = 0; i < bytes; i++) assert(psxMu8(DEST + i) == 0xcc);
		((struct fault *)disc->v->ctx)->fail = 0;
	} else {
		assert(!(psxMu8(0x13007) & 1) && (psxMu8(0x13007) & 0x20));
		if (mode & 0x20) {
			fat_file original; uint8_t raw[PS1_DISC_SECTOR_BYTES];
			if (format == COOKED) {
				assert(lba == 1); memset(raw, 0, sizeof(raw)); memset(raw + 1, 0xff, 10);
				memcpy(raw + 12, psxRegs.ptrs.psxM + DEST, bytes);
				assert(checksum(raw, sizeof(raw)) == cooked_vectors[2].crc);
			} else {
				assert(!fat_open(disc->v, format == PS1_DISC_MODE1 ? "/roms/ps1/DATA1.BIN" : "/roms/ps1/DATA.BIN", &original));
				assert(fat_read(&original, lba * sizeof(raw), raw, sizeof(raw)) == sizeof(raw));
				assert(!memcmp(psxRegs.ptrs.psxM + DEST, raw + 12, bytes));
			}
		} else for (unsigned i = 0; i < bytes; i++) assert(psxMu8(DEST + i) == sample(lba, i));
		exhausted_fifo_replay(); /* Mode-1 restore must not expose eight phantom bytes */
		assert(!(psxHu32(0x10b8) & 0x01000000u) && (psxHu32(0x10f4) & (1u << 27)));
		memset(psxRegs.ptrs.psxM + 0x1ffffc, 0x5c, 68);
		psxMemWrite32(&psxRegs, 0x1f8010b0, 0x1ffffc); psxMemWrite32(&psxRegs, 0x1f8010b4, 2);
		psxMemWrite32(&psxRegs, 0x1f8010b8, 0x11000000u);
		for (unsigned i = 0; i < 68; i++) assert(psxRegs.ptrs.psxM[0x1ffffc + i] == 0x5c);
	}
	for (unsigned i = 0; i < 16; i++) assert(psxMu8(DEST - 16 + i) == 0xcc && psxMu8(DEST + bytes + i) == 0xcc);
	assert(!pcsx_pico_spu_flush(psxRegs.cycle));
	psxRegs.interrupt |= (1u << PSXINT_CDRDMA) | (1u << PSXINT_GPUDMA);
	HW_DMA_ICR = SWAPu32((1u << 27) | (1u << 26)); psxHu32ref(0x1070) |= SWAPu32(0x14);
	assert(!pcsx_pico_cd_close()); assert(!pcsx_pico_cd_live() && !cdra_getBuffer());
	assert(!(psxRegs.interrupt & (1u << PSXINT_CDRDMA)) && (psxRegs.interrupt & (1u << PSXINT_GPUDMA)));
	assert((psxHu32(0x10f4) & ((1u << 27) | (1u << 26))) == (1u << 26));
	assert((psxHu32(0x1070) & 0x14) == 0x10);
	assert(!pcsx_pico_gpu_close()); assert(!pcsx_pico_spu_close());
	printf("PCSX real MIPS CD commands/FIFO/IRQ/DMA3 passed: LBA=%u error=%d format=%u mode=%02x bytes=%u PIO=%u\n",
		lba, fail, format, mode, bytes, pio);
	free(sraw); free(graw);
}
static void cd_out(unsigned reg, unsigned value) { psxMemWrite8(&psxRegs, 0x1f801800u + reg, value); }
static uint8_t cd_in(unsigned reg) { return psxMemRead8(&psxRegs, 0x1f801800u + reg); }
static void cd_step(unsigned event)
{
	assert(psxRegs.interrupt & (1u << event));
	psxRegs.cycle = psxRegs.event_cycles[event]; gen_interupt(&psxRegs.CP0);
}
static void cd_wait(unsigned wanted)
{
	for (unsigned i = 0; i < 100; i++) {
		cd_out(0, 1);
		if ((cd_in(3) & 7) == wanted) return;
		if (psxRegs.interrupt & (1u << PSXINT_CDR)) cd_step(PSXINT_CDR);
		else cd_step(PSXINT_CDREAD);
	}
	assert(0 && "actual CD event did not produce expected IRQ");
}
static void cd_ack(void)
{
	cd_out(0, 1); cd_out(3, 0x5f); cd_out(0, 0); psxHwWriteIstat(~4u);
}
static void cd_command(unsigned cmd, const uint8_t *params, unsigned count)
{
	cd_ack();
	for (unsigned i = 0; i < count; i++) cd_out(2, params[i]);
	cd_out(1, cmd); cd_wait(3);
}
static void capture_cd(uint8_t *record, size_t n)
{
	void *token = NULL; size_t used = 0;
	assert(!pcsx_pico_state_begin(record, n, PCSX_STATE_WRITE, &token));
	assert(!pcsx_pico_cd_capture(token) && !pcsx_pico_state_finish(token, &used) && used == n);
	assert(!pcsx_pico_cd_snapshot_check(record, n));
}
static void restore_cd(const uint8_t *record, size_t n, const psxRegisters *cpu, const uint8_t *hw,
	struct fault *fault)
{
	unsigned calls = cd_callbacks, hits = fault->hits;
	psxRegs = *cpu; memcpy(psxRegs.ptrs.psxH, hw, 0x10000);
	PcsxConfig config = Config;
	fault->fail = 1;
	assert(!pcsx_pico_cd_snapshot_restore(record, n));
	assert(fault->hits == hits && cd_callbacks == calls && !memcmp(cpu, &psxRegs, sizeof(*cpu)));
	assert(!memcmp(hw, psxRegs.ptrs.psxH, 0x10000) && !memcmp(&config, &Config, sizeof(config)));
	/* The restored cache is immediately available without any file access. */
	PcsxNativeCdState h; memcpy(&h, record, sizeof(h));
	if (h.cached) assert(cdra_getBuffer() &&
		!memcmp(cdra_getBuffer(), record + sizeof(h) + 12, DATA_SIZE));
	else assert(!cdra_getBuffer());
}
static void reject_cd(const uint8_t *record, size_t n, int rc, uint8_t *before, uint8_t *after)
{
	size_t bytes = pcsx_pico_cd_snapshot_bytes();
	capture_cd(before, bytes); psxRegisters cpu = psxRegs;
	assert(pcsx_pico_cd_snapshot_restore(record, n) == rc);
	capture_cd(after, bytes);
	assert(!memcmp(before, after, bytes) && !memcmp(&cpu, &psxRegs, sizeof(cpu)));
}
static int snapshot_open(fat_vol *vol, const fat_file *file, unsigned format)
{
	return format == COOKED ? pcsx_pico_cd_open_path(vol, "/roms/ps1/DATA.ISO") :
		format == PS1_DISC_MODE1 ? pcsx_pico_cd_open_path(vol, "/roms/ps1/DATA1.CUE") : pcsx_pico_cd_open(file);
}
static void cd_snapshot_machine(fat_vol *vol, const fat_file *file, unsigned format, unsigned mode)
{
	size_t sb = pcsx_pico_spu_bytes(), gb = pcsx_pico_gpu_bytes(), n = pcsx_pico_cd_snapshot_bytes();
	uint8_t *sraw = malloc(sb + 32), *graw = malloc(gb + 128), *raw = malloc(n + 2);
	uint8_t *record = raw ? raw + 1 : NULL, *before = malloc(n), *after = malloc(n), *bad = malloc(n);
	uint8_t *hw = malloc(0x10000), gold[2340], prefix[256];
	assert(sraw && graw && raw && before && after && bad && hw);
	void *sound = (void *)(((uintptr_t)sraw + 31u) & ~(uintptr_t)15u);
	void *graphics = (void *)(((uintptr_t)graw + 127u) & ~(uintptr_t)63u);
	fat_file exe; program(vol, &exe, 1, 0, mode, 0);
	assert(!pcsx_pico_boot_exe(&exe, 0, 0));
	assert(!pcsx_pico_spu_open(sound, sb, audio, NULL) && !pcsx_pico_gpu_open(graphics, gb, video, NULL));
	assert(!snapshot_open(vol, file, format)); pcsx_probe_allow_frames(1);
	struct fault fault = {vol->rd, vol->ctx, 0, 0}; vol->rd = failing_read; vol->ctx = &fault;
	raw[0] = raw[n + 1] = 0xcc;
	psxRegs.stop = 1; /* component admission supports a CPU parked by its owner */
	cd_out(0, 1); cd_out(2, 0x1f); cd_out(0, 0);
	cd_out(1, 19); /* GetTN: pending real command deadline, no response yet */
	capture_cd(record, n);
	psxRegisters cpu = psxRegs; memcpy(hw, psxRegs.ptrs.psxH, 0x10000);
	cd_wait(3);
	for (unsigned i = 0; i < 3; i++) gold[i] = cd_in(1);
	cd_command(1, NULL, 0); (void)cd_in(1); cd_ack();
	restore_cd(record, n, &cpu, hw, &fault);
	cd_wait(3);
	for (unsigned i = 0; i < 3; i++) assert(cd_in(1) == gold[i]);
	assert(!fault.hits); fault.fail = 0;
	/* Preserve a partially consumed response and its actual modulo cursor. */
	cd_command(19, NULL, 0); (void)cd_in(1);
	capture_cd(record, n); cpu = psxRegs; memcpy(hw, psxRegs.ptrs.psxH, 0x10000);
	gold[0] = cd_in(1); gold[1] = cd_in(1);
	cd_command(1, NULL, 0); (void)cd_in(1); cd_ack();
	restore_cd(record, n, &cpu, hw, &fault);
	assert(cd_in(1) == gold[0] && cd_in(1) == gold[1] && !fault.hits); fault.fail = 0; cd_ack();
	/* Real ReadN produces the sector; eight PIO bytes and a first 256-byte
	 * DMA leave an exact continuation with DMA3 completion still pending. */
	uint8_t params[] = {mode}; cd_command(14, params, 1); (void)cd_in(1);
	const uint8_t loc[] = {0, 2, 1};
	cd_command(2, loc, 3); (void)cd_in(1);
	cd_command(6, NULL, 0); (void)cd_in(1); cd_ack(); cd_wait(1); (void)cd_in(1); cd_ack();
	cd_out(3, 0x80);
	for (unsigned i = 0; i < 8; i++) gold[i] = cd_in(2);
	psxMemWrite32(&psxRegs, 0x1f8010f0, 0x8000);
	psxMemWrite32(&psxRegs, 0x1f8010f4, 0x7f880000u);
	psxMemWrite32(&psxRegs, 0x1f8010b0, 0x16000);
	psxMemWrite32(&psxRegs, 0x1f8010b4, 64);
	psxMemWrite32(&psxRegs, 0x1f8010b8, 0x11000100u);
	assert(psxRegs.interrupt & (1u << PSXINT_CDRDMA));
	memcpy(prefix, psxRegs.ptrs.psxM + 0x16000, sizeof(prefix));
	capture_cd(record, n); cpu = psxRegs; memcpy(hw, psxRegs.ptrs.psxH, 0x10000);
	unsigned bytes = mode & 0x20 ? 2340u : 2048u, remaining = bytes - 8 - sizeof(prefix);
	cd_step(PSXINT_CDRDMA);
	psxMemWrite32(&psxRegs, 0x1f8010b0, 0x16100);
	psxMemWrite32(&psxRegs, 0x1f8010b4, remaining / 4u);
	psxMemWrite32(&psxRegs, 0x1f8010b8, 0x11000100u);
	cd_step(PSXINT_CDRDMA);
	memcpy(gold + 8, psxRegs.ptrs.psxM + 0x16000, bytes - 8);
	unsigned dma_irq = psxHu32(0x10f4), dma_chcr = psxHu32(0x10b8);
	const uint8_t different[] = {0, 2, 0};
	assert(!cdra_readTrack(different)); /* destroys frontend sector cache */
	cd_out(0, 0); cd_out(3, 0); /* destroys native FIFO offset */
	memset(psxRegs.ptrs.psxM + 0x16000, 0xcc, bytes - 8);
	memcpy(psxRegs.ptrs.psxM + 0x16000, prefix, sizeof(prefix)); /* caller restores RAM separately */
	unsigned old_hits = fault.hits;
	restore_cd(record, n, &cpu, hw, &fault);
	cd_step(PSXINT_CDRDMA);
	psxMemWrite32(&psxRegs, 0x1f8010b0, 0x16100);
	psxMemWrite32(&psxRegs, 0x1f8010b4, remaining / 4u);
	psxMemWrite32(&psxRegs, 0x1f8010b8, 0x11000100u);
	cd_step(PSXINT_CDRDMA);
	assert(!memcmp(psxRegs.ptrs.psxM + 0x16000, gold + 8, bytes - 8));
	assert(psxHu32(0x10f4) == dma_irq && psxHu32(0x10b8) == dma_chcr && fault.hits == old_hits);
	assert(!(cd_in(0) & 0x40)); fault.fail = 0;
	/* A two-part GetID retains its delayed second response and command flag. */
	cd_command(26, NULL, 0); (void)cd_in(1); cd_ack();
	capture_cd(record, n); cpu = psxRegs; memcpy(hw, psxRegs.ptrs.psxH, 0x10000);
	/* Original synthetic data has no licensed disc identity: native GetID
	 * correctly completes with DiskError plus its eight result bytes. */
	cd_wait(5); for (unsigned i = 0; i < 8; i++) gold[i] = cd_in(1);
	cd_command(1, NULL, 0); (void)cd_in(1); cd_ack();
	restore_cd(record, n, &cpu, hw, &fault); cd_wait(5);
	for (unsigned i = 0; i < 8; i++) assert(cd_in(1) == gold[i]);
	assert(fault.hits == old_hits); fault.fail = 0; cd_ack();
	/* Delay data acknowledgement across two more sectors: Irq1Pending must
	 * deliver the latest cached sector, not the older Transfer buffer. */
	cd_wait(1); /* next actual sector after the completed DMA */
	cd_step(PSXINT_CDREAD); /* data IRQ remains outstanding */
	capture_cd(record, n); cpu = psxRegs; memcpy(hw, psxRegs.ptrs.psxH, 0x10000);
	size_t engine_at = sizeof(PcsxNativeCdState) + PS1_DISC_SECTOR_BYTES +
		sizeof(PcsxNativeCdControllerHeader);
	PcsxNativeCdController controller; memcpy(&controller, record + engine_at, sizeof(controller));
	assert(controller.Irq1Pending);
	cd_ack(); cd_wait(1); (void)cd_in(1); cd_out(0, 0); cd_out(3, 0x80);
	for (unsigned i = 0; i < 64; i++) gold[i] = cd_in(2);
	assert(!cdra_readTrack(different)); cd_out(3, 0);
	old_hits = fault.hits;
	restore_cd(record, n, &cpu, hw, &fault);
	cd_ack(); cd_wait(1); (void)cd_in(1); cd_out(0, 0); cd_out(3, 0x80);
	for (unsigned i = 0; i < 64; i++) assert(cd_in(2) == gold[i]);
	assert(fault.hits == old_hits); fault.fail = 0;
	capture_cd(record, n);
	/* Reject malformed typed metadata without replacing a different live
	 * controller. Getparam changes response state without consuming sectors. */
	cd_command(15, NULL, 0);
	const struct { size_t offset; u32 value; } invalid[] = {
		{0, 0}, {4, 2}, {8, 0xffffffffu}, {12, PCSX_CD_BOOT_LOADING}, {16, 1}, {20, 1},
		{24, 1}, {28, 1}, {32, 0}, {36, 0}, {44, 3}, {48, 0}, {52, 100}, {56, 100},
		{sizeof(PcsxNativeCdState) + PS1_DISC_SECTOR_BYTES, 0},
		{engine_at + offsetof(PcsxNativeCdController, Reading), 2},
		{engine_at + offsetof(PcsxNativeCdController, CurTrack), 0},
		{engine_at + offsetof(PcsxNativeCdController, FilterFile), 256}
	};
	for (unsigned i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++) {
		memcpy(bad, record, n); memcpy(bad + invalid[i].offset, &invalid[i].value, 4);
		assert(pcsx_pico_cd_snapshot_check(bad, n) == PCSX_CD_FORMAT);
		reject_cd(bad, n, PCSX_CD_FORMAT, before, after);
	}
	const size_t invalid_byte[] = {sizeof(PcsxNativeCdState), sizeof(PcsxNativeCdState) + 15,
		offsetof(PcsxNativeCdState, reserved1), engine_at + offsetof(PcsxNativeCdController, ResultC),
		engine_at + offsetof(PcsxNativeCdController, ParamC),
		engine_at + offsetof(PcsxNativeCdController, DriveState),
		engine_at + offsetof(PcsxNativeCdController, FifoOffset) + 1,
		engine_at + offsetof(PcsxNativeCdController, FifoSize) + 1,
		engine_at + offsetof(PcsxNativeCdController, AdpcmActive),
		engine_at + offsetof(PcsxNativeCdController, Xa)};
	for (unsigned i = 0; i < sizeof(invalid_byte) / sizeof(invalid_byte[0]); i++) {
		memcpy(bad, record, n); bad[invalid_byte[i]] = 0x80;
		reject_cd(bad, n, PCSX_CD_FORMAT, before, after);
	}
	memcpy(bad, record, n); bad[offsetof(PcsxNativeCdState, toc_crc)] ^= 1;
	assert(!pcsx_pico_cd_snapshot_check(bad, n)); reject_cd(bad, n, PCSX_CD_ARGUMENT, before, after);
	memcpy(bad, record, n); bad[offsetof(PcsxNativeCdState, selection)] ^= 0x80;
	assert(!pcsx_pico_cd_snapshot_check(bad, n)); reject_cd(bad, n, PCSX_CD_ARGUMENT, before, after);
	memcpy(bad, record, n); put32(bad + offsetof(PcsxNativeCdState, boot_phase), PCSX_CD_BOOT_COMPLETE);
	assert(!pcsx_pico_cd_snapshot_check(bad, n)); reject_cd(bad, n, PCSX_CD_ARGUMENT, before, after);
	reject_cd(record, n - 1, PCSX_CD_ARGUMENT, before, after);
	void *token = NULL; size_t used = 123;
	assert(pcsx_pico_state_begin(CdromId, sizeof(CdromId), PCSX_STATE_WRITE, &token) == PCSX_STATE_ARGUMENT);
	assert(pcsx_pico_state_begin(cdra_getBuffer(), 16, PCSX_STATE_WRITE, &token) == PCSX_STATE_ARGUMENT);
	assert(pcsx_pico_cd_snapshot_restore(CdromLabel, n) == PCSX_CD_ARGUMENT);
	assert(pcsx_pico_cd_snapshot_restore(psxRegs.ptrs.psxM, n) == PCSX_CD_ARGUMENT);
	assert(pcsx_pico_cd_snapshot_restore(vol, n) == PCSX_CD_ARGUMENT);
	assert(!pcsx_pico_state_begin(bad, 16, PCSX_STATE_WRITE, &token));
	assert(pcsx_pico_state_scratch(CdromLabel, sizeof(CdromLabel)) == PCSX_STATE_ARGUMENT);
	assert(pcsx_pico_cd_snapshot_restore(record, n) == PCSX_CD_BUSY);
	assert(pcsx_pico_cd_capture(token) == PCSX_CD_ENGINE);
	assert(pcsx_pico_state_finish(token, &used) == PCSX_STATE_BOUNDS && used == 123);
	assert(!pcsx_pico_state_begin(bad, n, PCSX_STATE_READ, &token));
	assert(pcsx_pico_cd_capture(token) == PCSX_CD_ENGINE);
	assert(pcsx_pico_state_finish(token, &used) == PCSX_STATE_ARGUMENT);
	psxRegs.cpuInRecursion = 1;
	assert(pcsx_pico_cd_capture(NULL) == PCSX_CD_BUSY &&
		pcsx_pico_cd_snapshot_restore(record, n) == PCSX_CD_BUSY);
	psxRegs.cpuInRecursion = 0;
	/* Real failure/clear-cache path, followed by restore with every SD read
	 * blocked. A missing cache must remain absent rather than reread disk. */
	const uint8_t invalid_time[] = {100, 0, 0};
	assert(cdra_readTrack(invalid_time) < 0 && !cdra_getBuffer());
	capture_cd(record, n); cpu = psxRegs; memcpy(hw, psxRegs.ptrs.psxH, 0x10000);
	memcpy(bad, record, n); bad[sizeof(PcsxNativeCdState) + 24] = 1;
	reject_cd(bad, n, PCSX_CD_FORMAT, before, after);
	assert(!cdra_readTrack(different));
	restore_cd(record, n, &cpu, hw, &fault); assert(!cdra_getBuffer()); fault.fail = 0;
	/* A guest seek outside this tiny fixture still exercises the real
	 * failed-read/Pause path at 01:00:00. One-sector backup is 00:59:74,
	 * never 00:60:74. No large disc or ROM fixture is required. */
	const uint8_t minute[] = {1, 0, 0};
	cd_command(2, minute, 3); (void)cd_in(1);
	cd_command(6, NULL, 0); (void)cd_in(1); cd_ack(); cd_wait(5);
	(void)cd_in(1); (void)cd_in(1); cd_ack();
	cd_command(9, NULL, 0); (void)cd_in(1);
	capture_cd(record, n); memcpy(&controller, record + engine_at, sizeof(controller));
	assert(controller.SetSectorPlay[0] == 0 && controller.SetSectorPlay[1] == 59 && controller.SetSectorPlay[2] == 74);
	assert(raw[0] == 0xcc && raw[n + 1] == 0xcc);
	/* A matching file reopened later is a new selection, not permission to
	 * apply old native state without whole-machine media identity/rebind. */
	assert(!pcsx_pico_cd_close() && !snapshot_open(vol, file, format));
	reject_cd(record, n, PCSX_CD_ARGUMENT, before, after);
	vol->rd = fault.rd; vol->ctx = fault.ctx;
	assert(!pcsx_pico_cd_close() && !pcsx_pico_gpu_close() && !pcsx_pico_spu_close());
	printf("PCSX typed CD pending-command/response/FIFO/DMA/IRQ/cache continuation passed: format=%u mode=%02x bytes=%zu\n",
		format, mode, n);
	free(sraw); free(graw); free(raw); free(before); free(after); free(bad); free(hw);
}
static const char mixed_cue[] = "FILE MIXED.BIN BINARY\nTRACK 01 MODE2/2352\nINDEX 01 00:00:02\n"
	"TRACK 02 AUDIO\nINDEX 01 00:00:10\nTRACK 03 AUDIO\nINDEX 01 00:00:14\n";
static const char *const mixed_paths[] = {"/roms/ps1/MIXED.CUE", "/roms/ps1/SPLIT.CUE", "/roms/ps1/PERTRACK.CUE",
	"/roms/ps1/STORED.CUE", "/roms/ps1/STOREDF.CUE", "/roms/ps1/VIRTUAL.CUE", "/roms/ps1/VIRTUALF.CUE"};
static const char *const gap_cues[] = {
	"FILE MIXED.BIN BINARY\nTRACK 01 MODE2/2352\nINDEX 01 00:00:02\n"
	"TRACK 02 AUDIO\nINDEX 00 00:00:10\nINDEX 01 00:00:12\nTRACK 03 AUDIO\nINDEX 00 00:00:14\nINDEX 01 00:00:16\n",
	"FILE MFONLY.BIN BINARY\nTRACK 01 MODE2/2352\nINDEX 01 00:00:02\n"
	"FILE AUDIO2.BIN BINARY\nTRACK 02 AUDIO\nINDEX 00 00:00:00\nINDEX 01 00:00:02\n"
	"FILE \"Tracks/Audio Three.bin\" BINARY\nTRACK 03 AUDIO\nINDEX 00 00:00:03\nINDEX 01 00:00:05\n",
	"FILE MIXED.BIN BINARY\nTRACK 01 MODE2/2352\nINDEX 01 00:00:02\n"
	"TRACK 02 AUDIO\nPREGAP 00:00:02\nINDEX 01 00:00:10\nTRACK 03 AUDIO\nPREGAP 00:00:02\nINDEX 01 00:00:14\n",
	"FILE MFONLY.BIN BINARY\nTRACK 01 MODE2/2352\nINDEX 01 00:00:02\n"
	"FILE AUDIO2.BIN BINARY\nTRACK 02 AUDIO\nPREGAP 00:00:02\nINDEX 01 00:00:00\n"
	"FILE \"Tracks/Audio Three.bin\" BINARY\nTRACK 03 AUDIO\nPREGAP 00:00:02\nINDEX 01 00:00:03\n",
};
static void mixed_media(fat_vol *vol)
{
	const unsigned prefix = 2, total = 16;
	uint8_t *data = calloc(prefix + total, PS1_DISC_SECTOR_BYTES); assert(data);
	memset(data, 0xa5, prefix * PS1_DISC_SECTOR_BYTES);
	fat_file file; assert(!fat_open(vol, "/roms/ps1/DATA.BIN", &file));
	assert(fat_read(&file, 0, data + prefix * PS1_DISC_SECTOR_BYTES, SECTORS * PS1_DISC_SECTOR_BYTES) == SECTORS * PS1_DISC_SECTOR_BYTES);
	for (unsigned lba = 8; lba < total; lba++) {
		uint8_t *p = data + (prefix + lba) * PS1_DISC_SECTOR_BYTES;
		unsigned left = (uint16_t)(lba < 12 ? 2000 : -6000), right = (uint16_t)(lba < 12 ? -4000 : 3000);
		for (unsigned i = 0; i < PS1_DISC_SECTOR_BYTES; i += 4) {
			p[i] = left; p[i + 1] = left >> 8; p[i + 2] = right; p[i + 3] = right >> 8;
		}
	}
	assert(!fat_wr_put(vol, "/roms/ps1", "MIXED.BIN", data, (prefix + total) * PS1_DISC_SECTOR_BYTES));
	assert(!fat_wr_put(vol, "/roms/ps1", "MIXED.CUE", mixed_cue, sizeof(mixed_cue) - 1));
	assert(!fat_wr_mkpath(vol, "/roms/ps1/Tracks"));
	assert(!fat_wr_put(vol, "/roms/ps1", "MFDATA.BIN", data, (prefix + 12u) * PS1_DISC_SECTOR_BYTES));
	assert(!fat_wr_put(vol, "/roms/ps1", "MFONLY.BIN", data, (prefix + SECTORS) * PS1_DISC_SECTOR_BYTES));
	uint8_t *part = malloc(7u * PS1_DISC_SECTOR_BYTES); assert(part);
	memset(part, 0x5c, 3u * PS1_DISC_SECTOR_BYTES);
	memcpy(part + 3u * PS1_DISC_SECTOR_BYTES, data + (prefix + 12u) * PS1_DISC_SECTOR_BYTES, 4u * PS1_DISC_SECTOR_BYTES);
	assert(!fat_wr_put(vol, "/roms/ps1/Tracks", "Audio Three.bin", part, 7u * PS1_DISC_SECTOR_BYTES));
	memcpy(part, data + (prefix + 8u) * PS1_DISC_SECTOR_BYTES, 4u * PS1_DISC_SECTOR_BYTES);
	assert(!fat_wr_put(vol, "/roms/ps1", "AUDIO2.BIN", part, 4u * PS1_DISC_SECTOR_BYTES)); free(part);
	static const char split[] = "FILE MFDATA.BIN BINARY\nTRACK 01 MODE2/2352\nINDEX 01 00:00:02\nTRACK 02 AUDIO\nINDEX 01 00:00:10\n"
		"FILE \"Tracks\\Audio Three.bin\" BINARY\nTRACK 03 AUDIO\nINDEX 01 00:00:03\n";
	static const char pertrack[] = "FILE MFONLY.BIN BINARY\nTRACK 01 MODE2/2352\nINDEX 01 00:00:02\n"
		"FILE AUDIO2.BIN BINARY\nTRACK 02 AUDIO\nINDEX 01 00:00:00\nFILE \"Tracks/Audio Three.bin\" BINARY\nTRACK 03 AUDIO\nINDEX 01 00:00:03\n";
	assert(!fat_wr_put(vol, "/roms/ps1", "SPLIT.CUE", split, sizeof(split) - 1));
	assert(!fat_wr_put(vol, "/roms/ps1", "PERTRACK.CUE", pertrack, sizeof(pertrack) - 1));
	for (unsigned i = 0; i < 4; i++)
		assert(!fat_wr_put(vol, "/roms/ps1", strrchr(mixed_paths[i + 3], '/') + 1, gap_cues[i], strlen(gap_cues[i])));
	struct ps1_media media, old;
	assert(!ps1_media_open_toc(vol, "/roms/ps1/MIXED.CUE", &media));
	assert(media.track_count == 3 && media.sectors == total && media.data.sectors == 8 && media.data.first_sector == prefix);
	assert(media.track[1].start == 8 && media.track[1].sectors == 4 && media.track[1].mode == PS1_MEDIA_AUDIO);
	assert(media.track[2].start == 12 && media.track[2].sectors == 4 && media.track[2].mode == PS1_MEDIA_AUDIO);
	uint8_t guarded[PS1_DISC_SECTOR_BYTES + 32]; memset(guarded, 0xcc, sizeof(guarded));
	for (unsigned lba = 8; lba < total; lba++) {
		assert(!ps1_media_read_cdda(&media, lba, guarded + 16, PS1_DISC_SECTOR_BYTES));
		assert(!memcmp(guarded + 16, data + (prefix + lba) * PS1_DISC_SECTOR_BYTES, PS1_DISC_SECTOR_BYTES));
	}
	static const char *const layouts[] = {"/roms/ps1/SPLIT.CUE", "/roms/ps1/PERTRACK.CUE"};
	for (unsigned layout = 0; layout < 2; layout++) {
		assert(!ps1_media_open_toc(vol, layouts[layout], &media) && media.file_count == layout + 2u);
		assert(media.sectors == total && media.data.sectors == 8 && media.track[2].start == 12);
		assert(media.track[2].first_sector == 3 && media.track[2].file_index == layout + 1u);
		for (unsigned lba = 8; lba < total; lba++) {
			assert(!ps1_media_read_cdda(&media, lba, guarded + 16, PS1_DISC_SECTOR_BYTES));
			assert(!memcmp(guarded + 16, data + (prefix + lba) * PS1_DISC_SECTOR_BYTES, PS1_DISC_SECTOR_BYTES));
		}
	}
	assert(!ps1_media_open_toc(vol, "/roms/ps1/MIXED.CUE", &media));
	assert(ps1_media_read_cdda(&media, 7, guarded + 16, PS1_DISC_SECTOR_BYTES) == PS1_ISO_ARGUMENT);
	for (unsigned i = 16; i < sizeof(guarded) - 16; i++) assert(!guarded[i]);
	assert(ps1_media_read_cdda(&media, total, guarded + 16, PS1_DISC_SECTOR_BYTES) == PS1_ISO_ARGUMENT);
	for (unsigned i = 0; i < 16; i++) assert(guarded[i] == 0xcc && guarded[sizeof(guarded) - 1 - i] == 0xcc);
	old = media; media.track[1].start++;
	assert(ps1_media_read_cdda(&media, 8, guarded + 16, PS1_DISC_SECTOR_BYTES) == PS1_ISO_ARGUMENT); media = old;
	struct fault fault = {vol->rd, vol->ctx, 1, 0}; fat_vol broken = *vol; broken.rd = failing_read; broken.ctx = &fault;
	media.data.file.v = &broken;
	media.source[0].file.v = &broken;
	assert(ps1_media_read_cdda(&media, 8, guarded + 16, PS1_DISC_SECTOR_BYTES) == PS1_ISO_IO && fault.hits);
	for (unsigned i = 16; i < sizeof(guarded) - 16; i++) assert(!guarded[i]);
	media = old;
	for (unsigned layout = 3; layout < 7; layout++) {
		int stored = layout < 5;
		assert(!ps1_media_open_toc(vol, mixed_paths[layout], &media));
		assert(media.data.sectors == 8 && media.track[1].start == 10 && media.track[1].pregap == 2);
		assert(media.track[1].stored_pregap == (stored ? 2u : 0u) && media.track[1].sectors == (stored ? 2u : 4u));
		assert(media.track[2].start == (stored ? 14u : 16u) && media.track[2].pregap == 2);
		assert(media.sectors == (stored ? 16u : 20u));
		for (unsigned lba = 8; lba < media.sectors; lba++) {
			memset(guarded + 16, 0xcc, PS1_DISC_SECTOR_BYTES);
			assert(!ps1_media_read_cdda(&media, lba, guarded + 16, PS1_DISC_SECTOR_BYTES));
			if (stored) assert(!memcmp(guarded + 16, data + (prefix + lba) * PS1_DISC_SECTOR_BYTES, PS1_DISC_SECTOR_BYTES));
			else if (lba < 10 || (lba >= 14 && lba < 16)) {
				for (unsigned j = 16; j < sizeof(guarded) - 16; j++) assert(!guarded[j]);
			} else {
				unsigned source = lba - (lba < 14 ? 2u : 4u);
				assert(!memcmp(guarded + 16, data + (prefix + source) * PS1_DISC_SECTOR_BYTES, PS1_DISC_SECTOR_BYTES));
			}
		}
		struct ps1_media valid = media;
		media.track[1].stored_pregap = media.track[1].first_sector + 1u;
		assert(ps1_media_read_cdda(&media, 8, guarded + 16, PS1_DISC_SECTOR_BYTES) == PS1_ISO_ARGUMENT); media = valid;
		media.track[1].pregap++;
		assert(ps1_media_read_cdda(&media, 8, guarded + 16, PS1_DISC_SECTOR_BYTES) == PS1_ISO_ARGUMENT); media = valid;
		/* Virtual silence is successful without any disk read, including on an SD fault. */
		fault.hits = 0;
		for (unsigned i = 0; i < media.file_count; i++) media.source[i].file.v = &broken;
		media.data.file.v = &broken;
		assert(ps1_media_read_cdda(&media, 8, guarded + 16, PS1_DISC_SECTOR_BYTES) == (stored ? PS1_ISO_IO : PS1_ISO_OK));
		assert(stored ? fault.hits != 0 : fault.hits == 0);
		for (unsigned j = 16; j < sizeof(guarded) - 16; j++) assert(!guarded[j]);
	}
	media = old;
	static const char bad_cue[] = "FILE MIXED.BIN BINARY\nTRACK 01 MODE2/2352\nINDEX 01 00:00:02\nTRACK 02 AUDIO\nINDEX 01 00:00:18\n";
	assert(!fat_wr_put(vol, "/roms/ps1", "BADTOC.CUE", bad_cue, sizeof(bad_cue) - 1));
	assert(ps1_media_open_toc(vol, "/roms/ps1/BADTOC.CUE", &media) == PS1_ISO_FORMAT && !memcmp(&media, &old, sizeof(media)));
	static const char missing[] = "FILE MFONLY.BIN BINARY\nTRACK 01 MODE2/2352\nINDEX 01 00:00:02\nFILE MISSING.BIN BINARY\nTRACK 02 AUDIO\nINDEX 01 00:00:00\n";
	assert(!fat_wr_put(vol, "/roms/ps1", "MISSING.CUE", missing, sizeof(missing) - 1));
	assert(ps1_media_open_toc(vol, "/roms/ps1/MISSING.CUE", &media) == PS1_ISO_IO && !memcmp(&media, &old, sizeof(media)));
	static const char misaligned[] = "FILE MFONLY.BIN BINARY\nTRACK 01 MODE2/2352\nINDEX 01 00:00:02\nFILE BADAUDIO.BIN BINARY\nTRACK 02 AUDIO\nINDEX 01 00:00:00\n";
	assert(!fat_wr_put(vol, "/roms/ps1", "BADAUDIO.BIN", data, PS1_DISC_SECTOR_BYTES - 1));
	assert(!fat_wr_put(vol, "/roms/ps1", "MISALIGNED.CUE", misaligned, sizeof(misaligned) - 1));
	assert(ps1_media_open_toc(vol, "/roms/ps1/MISALIGNED.CUE", &media) == PS1_ISO_FORMAT && !memcmp(&media, &old, sizeof(media)));
	static const char overflow_gap[] = "FILE MFONLY.BIN BINARY\nTRACK 01 MODE2/2352\nINDEX 01 00:00:02\n"
		"FILE AUDIO2.BIN BINARY\nTRACK 02 AUDIO\nPREGAP 99:59:74\nINDEX 01 00:00:00\n";
	static const char eof_gap[] = "FILE MIXED.BIN BINARY\nTRACK 01 MODE2/2352\nINDEX 01 00:00:02\n"
		"TRACK 02 AUDIO\nINDEX 00 00:00:10\nINDEX 01 00:00:18\n";
	const char *const invalid_gaps[] = {overflow_gap, eof_gap};
	for (unsigned i = 0; i < 2; i++) {
		assert(!fat_wr_put(vol, "/roms/ps1", "BADGAP.CUE", invalid_gaps[i], strlen(invalid_gaps[i])));
		assert(ps1_media_open_toc(vol, "/roms/ps1/BADGAP.CUE", &media) == PS1_ISO_FORMAT && !memcmp(&media, &old, sizeof(media)));
	}
	const unsigned cap_sectors = SECTORS + PS1_MEDIA_MAX_TRACKS - 1u;
	uint8_t *cap = calloc(prefix + cap_sectors, PS1_DISC_SECTOR_BYTES); assert(cap);
	memcpy(cap, data, (prefix + SECTORS) * PS1_DISC_SECTOR_BYTES);
	assert(!fat_wr_put(vol, "/roms/ps1", "CAP.BIN", cap, (prefix + cap_sectors) * PS1_DISC_SECTOR_BYTES)); free(cap);
	char cue[PS1_CUE_MAX_BYTES]; unsigned used = (unsigned)snprintf(cue, sizeof(cue), "FILE CAP.BIN BINARY\n");
	for (unsigned track = 1; track <= PS1_MEDIA_MAX_TRACKS; track++) {
		unsigned frame = prefix + (track == 1 ? 0 : SECTORS + track - 2u);
		used += (unsigned)snprintf(cue + used, sizeof(cue) - used, "TRACK %02u %s\nINDEX 01 00:%02u:%02u\n",
			track, track == 1 ? "MODE2/2352" : "AUDIO", frame / 75u, frame % 75u);
	}
	assert(used < sizeof(cue) && !fat_wr_put(vol, "/roms/ps1", "CAP.CUE", cue, used));
	assert(!ps1_media_open_toc(vol, "/roms/ps1/CAP.CUE", &media) && media.track_count == 99 && media.sectors == cap_sectors);
	assert(!ps1_media_read_cdda(&media, cap_sectors - 1u, guarded + 16, PS1_DISC_SECTOR_BYTES));
	free(data); puts("PS1 mixed data/audio TOC, file prefixes, stored/virtual gaps, exact CDDA/silence and failed-output isolation passed");
}
struct cdda_capture { unsigned frames, nonzero, callbacks, positive_left, negative_left, positive_right, negative_right; };
static void cdda_audio(void *ctx, const int16_t *samples, unsigned frames)
{
	assert(pcsx_pico_cd_capture(NULL) == PCSX_CD_BUSY);
	assert(pcsx_pico_cd_snapshot_restore(NULL, 0) == PCSX_CD_BUSY);
	struct cdda_capture *p = ctx;
	p->frames += frames; p->callbacks++;
	for (unsigned i = 0; i < frames * 2u; i++) p->nonzero += samples[i] != 0;
	for (unsigned i = 0; i < frames; i++) {
		p->positive_left |= samples[i * 2] > 0; p->negative_left |= samples[i * 2] < 0;
		p->positive_right |= samples[i * 2 + 1] > 0; p->negative_right |= samples[i * 2 + 1] < 0;
	}
	uint8_t raw[PS1_DISC_SECTOR_BYTES]; memset(raw, 0xcc, sizeof(raw));
	const unsigned char time[] = {0, 2, 8};
	assert(cdra_readCDDA(time, raw) < 0 && pcsx_pico_cd_close() == PCSX_CD_BUSY);
	for (unsigned i = 0; i < sizeof(raw); i++) assert(!raw[i]);
}
static void half(uint8_t *data, unsigned *n, unsigned reg, unsigned value)
{ emit(data, n, 0x34090000u | value); emit(data, n, 0xa5090000u | reg); }
static void getloc(uint8_t *data, unsigned *n, unsigned offset)
{
	byte(data, n, 0x1801, 0x11); irq(data, n, 3);
	for (unsigned i = 0; i < 8; i++) response(data, n, offset + i);
	ack(data, n);
}
static void seek_play(uint8_t *data, unsigned *n, unsigned frame, unsigned result)
{
	byte(data, n, 0x1802, 0); byte(data, n, 0x1802, 2); byte(data, n, 0x1802, bcd(frame));
	command(data, n, 2, 31); command(data, n, 3, 31); getloc(data, n, result);
}
static void cdda_program(fat_vol *vol, fat_file *file, unsigned layout)
{
	uint8_t data[PS1_EXE_HEADER_BYTES + 4096] = {0}; unsigned n = 0;
	memcpy(data, "PS-X EXE", 8); put32(data + 0x10, 0x80010000u); put32(data + 0x18, 0x80010000u); put32(data + 0x1c, 4096);
	emit(data, &n, 0x3c081f80u); emit(data, &n, 0x3c108001u); emit(data, &n, 0x36103000u);
	half(data, &n, 0x1d80, 0x3fff); half(data, &n, 0x1d82, 0x3fff);
	half(data, &n, 0x1db0, 0x7fff); half(data, &n, 0x1db2, 0x7fff); half(data, &n, 0x1daa, 0xc001);
	byte(data, &n, 0x1800, 1); byte(data, &n, 0x1802, 0x1f); byte(data, &n, 0x1800, 0); command(data, &n, 1, 30);
	byte(data, &n, 0x1801, 0x13); irq(data, &n, 3);
	for (unsigned i = 0; i < 3; i++) response(data, &n, i);
	ack(data, &n);
	byte(data, &n, 0x1802, 2); command(data, &n, 14, 3); /* autopause at actual track ownership */
	if (layout >= 3) {
		seek_play(data, &n, 9, 48); /* last INDEX 00 frame */
		seek_play(data, &n, 10, 56); /* exact INDEX 01 */
		seek_play(data, &n, 8, 32); /* backwards seek to first INDEX 00, then play */
	} else { byte(data, &n, 0x1802, 2); command(data, &n, 3, 4); }
	irq(data, &n, 4); response(data, &n, 5); ack(data, &n); getloc(data, &n, 6);
	if (layout >= 3) seek_play(data, &n, layout < 5 ? 12 : 14, 40);
	else { byte(data, &n, 0x1802, 3); command(data, &n, 3, 14); } /* track 3 to lead-out */
	irq(data, &n, 4); response(data, &n, 15); ack(data, &n); getloc(data, &n, 16);
	emit(data, &n, 0x3411beefu); emit(data, &n, 0x1000ffffu); emit(data, &n, 0);
	assert(!fat_wr_put(vol, "/roms/ps1", "CDDA.EXE", data, sizeof(data))); assert(!fat_open(vol, "/roms/ps1/CDDA.EXE", file));
}
static void cdda_machine(fat_vol *vol, int fail, unsigned layout)
{
	size_t sb = pcsx_pico_spu_bytes(), gb = pcsx_pico_gpu_bytes();
	uint8_t *sraw = malloc(sb + 32), *graw = malloc(gb + 128); assert(sraw && graw);
	void *sound = (void *)(((uintptr_t)sraw + 31u) & ~(uintptr_t)15u), *graphics = (void *)(((uintptr_t)graw + 127u) & ~(uintptr_t)63u);
	fat_file exe; cdda_program(vol, &exe, layout); assert(!pcsx_pico_boot_exe(&exe, 0, 0)); Config.Cdda = 0;
	struct cdda_capture capture = {0};
	assert(!pcsx_pico_spu_open(sound, sb, cdda_audio, &capture)); assert(!pcsx_pico_gpu_open(graphics, gb, video, NULL));
	assert(!pcsx_pico_cd_open_path(vol, "/roms/ps1/CAP.CUE"));
	unsigned char cap_tn[2], cap_td[3];
	assert(!cdra_getTN(cap_tn) && cap_tn[1] == 99 && !cdra_getTD(99, cap_td));
	assert(cap_td[0] == 0 && cap_td[1] == 3 && cap_td[2] == 30); assert(!pcsx_pico_cd_close());
	assert(!pcsx_pico_cd_open_path(vol, mixed_paths[layout]));
	unsigned gaps = layout >= 3, stored = gaps && layout < 5;
	unsigned char tn[2], td[3]; assert(!cdra_getTN(tn) && tn[0] == 1 && tn[1] == 3);
	assert(!cdra_getTD(2, td) && td[0] == 0 && td[1] == 2 && td[2] == (gaps ? 10 : 8));
	assert(!cdra_getTD(3, td) && td[2] == (stored ? 14 : gaps ? 16 : 12));
	assert(!cdra_getTD(0, td) && td[2] == (gaps && !stored ? 20 : 16));
	assert(pcsx_pico_cd_pregap(1) == 0 && pcsx_pico_cd_pregap(2) == (gaps ? 2 : 0) && pcsx_pico_cd_pregap(4) == 0);
	assert(cdra_getTD(4, td) < 0 && cdra_prefetch(0, 2, 8, 1) == 0 && cdra_prefetch(0, 2, 8, 0) < 0);
	const unsigned char audio_time[] = {0, 2, 8};
	assert(cdra_readTrack(audio_time) < 0 && !cdra_getBuffer());
	struct fault fault = {vol->rd, vol->ctx, fail, 0}; vol->rd = failing_read; vol->ctx = &fault; pcsx_probe_allow_frames(1);
	size_t state_bytes = pcsx_pico_cd_snapshot_bytes();
	uint8_t *state = malloc(state_bytes), *replay = malloc(state_bytes);
	assert(state && replay);
	unsigned state_replayed = 0;
	for (unsigned i = 0; i < 60000 && psxRegs.GPR.r[17] != 0xbeef; i++) {
		psxInt.ExecuteBlock(&psxRegs, EXEC_CALLER_OTHER);
		if ((s32)(psxRegs.next_interupt - psxRegs.cycle) > 0) psxRegs.cycle = psxRegs.next_interupt;
		gen_interupt(&psxRegs.CP0);
		if (!state_replayed && (psxRegs.interrupt & (1u << PSXINT_CDREAD))) {
			capture_cd(state, state_bytes);
			size_t at = sizeof(PcsxNativeCdState) + PS1_DISC_SECTOR_BYTES + sizeof(PcsxNativeCdControllerHeader);
			PcsxNativeCdController controller; memcpy(&controller, state + at, sizeof(controller));
			if (controller.Play && (psxRegs.interrupt & (1u << PSXINT_CDREAD))) {
				psxRegisters cpu = psxRegs; uint8_t hw[4]; memcpy(hw, psxRegs.ptrs.psxH + 0x1800, sizeof(hw));
				unsigned hits = fault.hits; int failed = fault.fail; fault.fail = 1;
				/* Perturb actual controller index, parameter FIFO, sector FIFO
				 * and shadow attenuators without applying SPU volume. */
				cd_out(0, 0); cd_out(2, 0x99); cd_out(3, 0);
				cd_out(0, 3); cd_out(1, 0x35); cd_out(2, 0x53);
				assert(!pcsx_pico_cd_snapshot_restore(state, state_bytes));
				assert(fault.hits == hits && !memcmp(&cpu, &psxRegs, sizeof(cpu)) &&
					!memcmp(hw, psxRegs.ptrs.psxH + 0x1800, sizeof(hw)));
				fault.fail = failed;
				capture_cd(replay, state_bytes); assert(!memcmp(state, replay, state_bytes));
				state_replayed = 1;
			}
		}
	}
	assert(state_replayed); free(state); free(replay);
	assert(psxRegs.GPR.r[17] == 0xbeef && psxMu8(0x13001) == 1 && psxMu8(0x13002) == 3);
	assert(psxMu8(0x13006) == 3 && psxMu8(0x13007) == (gaps ? 0 : 1) && psxMu8(0x13010) == 0xaa);
	if (gaps) {
		static const uint8_t expected[][8] = {
			{2, 0, 0, 0, 2, 0, 2, 8}, {3, 0, 0, 0, 2, 0, 2, 0x12},
			{2, 0, 0, 0, 1, 0, 2, 9}, {2, 1, 0, 0, 0, 0, 2, 0x10},
		};
		for (unsigned i = 0; i < 4; i++) for (unsigned j = 0; j < 8; j++) {
			unsigned value = expected[i][j];
			if (i == 1 && j == 7 && !stored) value = 0x14;
			assert(psxMu8(0x13020 + i * 8 + j) == value);
		}
	}
	assert(!pcsx_pico_spu_flush(psxRegs.cycle) && capture.callbacks && capture.frames);
	assert(fail ? fault.hits && !capture.nonzero : capture.nonzero > 500);
	if (!fail) assert(capture.positive_left && capture.negative_left && capture.positive_right && capture.negative_right);
	vol->rd = fault.rd; vol->ctx = fault.ctx;
	assert(!pcsx_pico_cd_close() && cdra_getTN(tn) < 0 && !pcsx_pico_cd_pregap(2));
	assert(!pcsx_pico_gpu_close()); assert(!pcsx_pico_spu_close());
	printf("PCSX real MIPS mixed TOC/GetTN/Play/GetlocP/autopause/lead-out/CDDA-SPU passed: error=%d layout=%u frames=%u nonzero=%u\n", fail, layout, capture.frames, capture.nonzero);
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
	saved = image;
	assert(ps1_disc_open_track(&file, 0, SECTORS, 0, &image) == PS1_DISC_ARGUMENT && !memcmp(&saved, &image, sizeof(image)));
	assert(ps1_disc_open_track(&file, SECTORS, 1, PS1_DISC_MODE1, &image) == PS1_DISC_FORMAT && !memcmp(&saved, &image, sizeof(image)));
	assert(ps1_disc_open_track(&file, 1, SECTORS, PS1_DISC_MODE1, &image) == PS1_DISC_FORMAT && !memcmp(&saved, &image, sizeof(image)));
	assert(ps1_disc_open_track(&file, 0, 0, PS1_DISC_MODE1, &image) == PS1_DISC_FORMAT && !memcmp(&saved, &image, sizeof(image)));
	assert(!ps1_disc_open_track(&file, 0, SECTORS, PS1_DISC_MODE1, &image));
	assert(ps1_disc_read(&image, 0, raw, sizeof(raw)) == PS1_DISC_FORMAT);
	for (unsigned i = 0; i < sizeof(raw); i++) assert(!raw[i]);
	assert(!fat_open(vol, "/roms/ps1/DATA1.BIN", &bad));
	assert(!ps1_disc_open_track(&bad, 0, SECTORS, PS1_DISC_MODE1, &image));
	uint8_t original[PS1_DISC_SECTOR_BYTES];
	assert(fat_read(&bad, (SECTORS - 1) * sizeof(original), original, sizeof(original)) == sizeof(original));
	assert(!ps1_disc_read(&image, SECTORS - 1, raw, sizeof(raw)) && !memcmp(raw, original, sizeof(raw)));
	cooked_media(vol);
	mixed_media(vol);
	for (unsigned format = 1; format <= 3; format++) for (unsigned mode = 0; mode <= 0x20; mode += 0x20)
		cd_snapshot_machine(vol, &file, format, mode);
	machine(vol, &file, 1, 0, PS1_DISC_MODE2, 0, 0); machine(vol, &file, 7, 0, PS1_DISC_MODE2, 0, 0); /* clean reopen */
	machine(vol, &file, 7, 0, PS1_DISC_MODE2, 0x20, 4); /* raw header/data/trailer retained */
	machine(vol, &file, 0, 0, PS1_DISC_MODE1, 0, 0);
	machine(vol, &file, 1, 0, PS1_DISC_MODE1, 0x48, 8); /* XA filter/sound must not consume Mode-1 payload */
	machine(vol, &file, 7, 0, PS1_DISC_MODE1, 0x20, 4);
	machine(vol, &file, 1, 0, COOKED, 0x48, 8);
	machine(vol, &file, 1, 0, COOKED, 0x20, 4);
	fat_vol broken = *vol; struct fault fault = {vol->rd, vol->ctx, 0, 0};
	broken.rd = failing_read; broken.ctx = &fault; file.v = &broken;
	machine(vol, &file, 1, 1, PS1_DISC_MODE2, 0, 0); assert(fault.hits);
	machine(vol, &file, 1, 1, PS1_DISC_MODE1, 0, 0); assert(fault.hits);
	machine(vol, &file, 1, 1, COOKED, 0, 0); assert(fault.hits);
	for (unsigned layout = 0; layout < 7; layout++) { cdda_machine(vol, 0, layout); cdda_machine(vol, 1, layout); }
}
