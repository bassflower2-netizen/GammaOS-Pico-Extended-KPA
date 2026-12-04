/* SPDX-License-Identifier: GPL-2.0-or-later
 * Original ISO tree, SYSTEM.CNF, raw sectors and MIPS program; no game/BIOS. */
#include "pcsx_cd.h"
#include "pcsx_bios.h"
#include "pcsx_mdec.h"
#include "mdec_state_layout.h"
#include "pcsx_gpu.h"
#include "pcsx_spu.h"
#include "spu_audio_state.h"
#include "pcsx_snapshot.h"
#include "pcsx_machine.h"
#include "pcsx_cache.h"
#include "pcsx_cpu.h"
#include "pcsx_state.h"
#include "pcsx_memory.h"
#include "pcsx_runtime.h"
#include "pcsx_io.h"
#include "io_state_layout.h"
#include "sio_state_layout.h"
#include "cd_state_layout.h"
#include "cdrom_state_layout.h"
#include "timer_state_layout.h"
#include "../../include/lib/zlib.h"
#include "r3000a.h"
#include "gpu.h"
#include "mdec.h"
#include "sio.h"
#include "psxmem.h"
#include "psxinterpreter.h"
#include "psxevents.h"
#include "psxhle.h"
#include "cdrom-async.h"
#include "misc.h"
#include "probe_services.h"
#include "../../emu/gba/fat_wr.h"
#include "../../emu/ps1/ps1_cards.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SECTORS 48u
#define RAW_BYTES (SECTORS * PS1_DISC_SECTOR_BYTES)
#define ROOT 20u
#define SUBDIR 22u
#define CNF 23u
#define EXE 26u
#define LOAD 0x10000u
#define TEXT 4096u
static const char message[] = "Original MIPS booted from a FAT-backed ISO tree";
static const char config[] = "TCB = 4\r\nEVENT = 10\r\nSTACK = 801F0000\r\nBOOT = cdrom:\\bIn\\boOt.ExE;1\r\n";
static const char duplicate[] = "BOOT=cdrom:BIN/BOOT.EXE;1\nBOOT=cdrom:BIN/BOOT.EXE;1\n";
static uint8_t *sector(uint8_t *raw, unsigned lba) { return raw + lba * PS1_DISC_SECTOR_BYTES + 24; }
static void put32(uint8_t *p, uint32_t v)
{ for (unsigned i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8u * i)); }
static void dual(uint8_t *p, uint32_t v, unsigned n)
{
	for (unsigned i = 0; i < n; i++) { p[i] = (uint8_t)(v >> (8u * i)); p[n + i] = (uint8_t)(v >> (8u * (n - 1u - i))); }
}
static unsigned entry(uint8_t *p, const char *name, unsigned len, unsigned lba, unsigned bytes, int dir)
{
	unsigned n = 33u + len + !(len & 1u);
	memset(p, 0, n); p[0] = n; dual(p + 2, lba, 4); dual(p + 10, bytes, 4);
	p[25] = dir ? 2 : 0; dual(p + 28, 1, 2); p[32] = len; memcpy(p + 33, name, len);
	return n;
}
static void fixture(uint8_t *raw)
{
	memset(raw, 0, RAW_BYTES);
	for (unsigned i = 0; i < SECTORS; i++) {
		uint8_t *p = raw + i * PS1_DISC_SECTOR_BYTES;
		memset(p + 1, 0xff, 10); p[13] = 2; p[14] = (i / 10u) * 16u + i % 10u;
		p[15] = 2; p[18] = p[22] = 8;
	}
	uint8_t *p = sector(raw, 16);
	p[0] = 1; memcpy(p + 1, "CD001", 5); p[6] = 1;
	dual(p + 80, SECTORS, 4); dual(p + 120, 1, 2); dual(p + 124, 1, 2);
	dual(p + 128, 2048, 2); p[881] = 1;
	entry(p + 156, "\0", 1, ROOT, 4096, 1);
	p = sector(raw, 17); p[0] = 255; memcpy(p + 1, "CD001", 5); p[6] = 1;
	p = sector(raw, ROOT);
	unsigned n = entry(p, "\0", 1, ROOT, 4096, 1);
	n += entry(p + n, "\1", 1, ROOT, 4096, 1);
	entry(p + n, "BIN", 3, SUBDIR, 2048, 1);
	/* CNF and fallback EXE follow zero padding in the first directory block. */
	p = sector(raw, ROOT + 1);
	n = entry(p, "SYSTEM.CNF;1", 12, CNF, sizeof(config) - 1, 0);
	entry(p + n, "PSX.EXE;1", 9, EXE, 2048 + TEXT, 0);
	p = sector(raw, SUBDIR);
	n = entry(p, "\0", 1, SUBDIR, 2048, 1);
	n += entry(p + n, "\1", 1, ROOT, 4096, 1);
	entry(p + n, "BOOT.EXE;1", 10, EXE, 2048 + TEXT, 0);
	entry(p + n + 44, "SECOND.EXE;1", 12, 30, 4096, 0);
	memcpy(sector(raw, CNF), config, sizeof(config) - 1);
	p = sector(raw, EXE); memcpy(p, "PS-X EXE", 8);
	put32(p + 0x10, 0x80010000u); put32(p + 0x14, 0x80018000u);
	put32(p + 0x18, 0x80010000u); put32(p + 0x1c, TEXT);
	const uint32_t ops[] = {
		0x3c048001u, 0x34840800u, 0x2409001bu, 0x0c000028u, 0,
		0x3c088001u, 0xad020900u,
		/* A0 LoadHeader, then check that text RAM was not loaded. */
		0x3c048001u, 0x34840880u, 0x3c058001u, 0x34a53000u, 0x24090041u, 0x0c000028u, 0,
		0x3c088001u, 0xad020904u, 0x3c0a8002u, 0x8d4b0000u, 0, 0xad0b0908u,
		/* A0 Load uses the same path and real controller seek completion. */
		0x3c048001u, 0x34840880u, 0x3c058001u, 0x34a53000u, 0x24090042u, 0x0c000028u, 0,
		0x3c088001u, 0xad02090cu,
		/* A missing file returns failure, without an invalid follow-up seek. */
		0x3c048001u, 0x348408c0u, 0x3c058001u, 0x34a53000u, 0x24090042u, 0x0c000028u, 0,
		0x3c088001u, 0xad020910u,
		/* Unterminated RAM-end path and truncated EXEC output reject early. */
		0x3c04801fu, 0x3484fffeu, 0x3c058001u, 0x34a53000u, 0x24090041u, 0x0c000028u, 0,
		0x3c088001u, 0xad020914u,
		0x3c048001u, 0x34840880u, 0x3c05801fu, 0x34a5fff0u, 0x24090041u, 0x0c000028u, 0,
		0x3c088001u, 0xad020918u, 0x3411beefu, 0x1000ffffu, 0
	};
	p = sector(raw, EXE + 1);
	for (unsigned i = 0; i < sizeof(ops) / sizeof(ops[0]); i++) put32(p + i * 4, ops[i]);
	memset(sector(raw, EXE + 2), 0x6a, 2048);
	memcpy(sector(raw, EXE + 2), message, sizeof(message));
	memcpy(sector(raw, EXE + 2) + 0x80, "cdrom:\\BIN\\SECOND.EXE;1", 24);
	memcpy(sector(raw, EXE + 2) + 0xc0, "cdrom:\\MISSING.EXE;1", 21);
	p = sector(raw, 30); memcpy(p, "PS-X EXE", 8);
	put32(p + 0x10, 0x80020000u); put32(p + 0x18, 0x80020000u); put32(p + 0x1c, 2048);
	put32(sector(raw, 31), 0x241255aau); put32(sector(raw, 31) + 4, 0x1000ffffu);
}
static void persist(fat_vol *vol, uint8_t *raw, fat_file *file)
{
	assert(!fat_wr_put(vol, "/roms/ps1", "ISO.BIN", raw, RAW_BYTES));
	assert(!fat_open(vol, "/roms/ps1/ISO.BIN", file));
}
static int mount_file(const fat_file *file, struct ps1_iso *iso)
{
	struct ps1_disc disc;
	assert(!ps1_disc_open(file, &disc)); return ps1_iso_mount(&disc, iso);
}
static void rejected_mount(fat_vol *vol, uint8_t *raw, int expected)
{
	fat_file file;
	struct ps1_iso iso, old;
	persist(vol, raw, &file); memset(&iso, 0x5c, sizeof(iso)); old = iso;
	assert(mount_file(&file, &iso) == expected && !memcmp(&iso, &old, sizeof(iso)));
}
static void rejected_boot(fat_vol *vol, uint8_t *raw, uint8_t *ram, int expected, int body)
{
	fat_file file;
	struct ps1_iso iso;
	ps1_exe_info info, old;
	persist(vol, raw, &file); assert(!mount_file(&file, &iso));
	memset(ram, 0xcc, PS1_RAM_BYTES); memset(&info, 0x5c, sizeof(info)); old = info;
	assert(ps1_iso_load_boot(&iso, ram, PS1_RAM_BYTES, &info) == expected);
	assert(!memcmp(&info, &old, sizeof(info)));
	for (unsigned i = 0; i < PS1_RAM_BYTES; i++)
		assert(ram[i] == (body && i >= LOAD && i < LOAD + TEXT ? 0 : 0xcc));
}
struct fault { fat_read_fn rd; void *ctx; unsigned hits; };
static unsigned failed(void *ctx, uint32_t lba, uint32_t n, void *dst)
{
	struct fault *f = ctx;
	(void)lba; (void)n; (void)dst; f->hits++; return 0;
}
static void parser_tests(fat_vol *vol, uint8_t *raw, uint8_t *ram)
{
	fat_file file;
	struct ps1_iso iso;
	struct ps1_iso_extent extent, old;
	ps1_exe_info info;
	fixture(raw); persist(vol, raw, &file); assert(!mount_file(&file, &iso));
	assert(!ps1_iso_find(&iso, "\\bin/boot.exe", &extent) && extent.lba == EXE && extent.bytes == 6144);
	old = extent;
	assert(ps1_iso_find(&iso, "BIN/../BOOT.EXE", &extent) == PS1_ISO_ARGUMENT && !memcmp(&old, &extent, sizeof(old)));
	assert(ps1_iso_find(&iso, "BIN//BOOT.EXE", &extent) == PS1_ISO_ARGUMENT);
	assert(ps1_iso_find(&iso, "BIN/", &extent) == PS1_ISO_ARGUMENT);
	assert(ps1_iso_find(&iso, "/", &extent) == PS1_ISO_ARGUMENT);
	assert(ps1_iso_find(&iso, "BIN/BOOT.EXE;2", &extent) == PS1_ISO_NOT_FOUND);
	char long_path[PS1_ISO_PATH_BYTES + 1]; memset(long_path, 'A', sizeof(long_path)); long_path[sizeof(long_path) - 1] = 0;
	assert(ps1_iso_find(&iso, long_path, &extent) == PS1_ISO_ARGUMENT);
	uint8_t bytes[128]; memset(bytes, 0xcc, sizeof(bytes));
	assert(!ps1_iso_read(&iso, &extent, 2048 + 2030, bytes, sizeof(bytes)));
	assert(!memcmp(bytes + 18, message, sizeof(message)));
	assert(ps1_iso_read(&iso, &extent, extent.bytes - 2, bytes, 3) == PS1_ISO_ARGUMENT);
	assert(!ps1_iso_load_boot(&iso, ram, PS1_RAM_BYTES, &info) && info.sp == 0x801f0000u);
	assert(!memcmp(ram + LOAD + 2048, message, sizeof(message)));
	fixture(raw); sector(raw, ROOT + 1)[33] = 'X'; persist(vol, raw, &file);
	assert(!mount_file(&file, &iso) && !ps1_iso_load_boot(&iso, ram, PS1_RAM_BYTES, &info));
	assert(info.sp == 0x801fff00u); /* missing CNF selects the real fallback file */
	fixture(raw); sector(raw, 16)[84] ^= 1; rejected_mount(vol, raw, PS1_ISO_FORMAT);
	fixture(raw); dual(sector(raw, 16) + 128, 1024, 2); rejected_mount(vol, raw, PS1_ISO_FORMAT);
	fixture(raw); dual(sector(raw, 16) + 80, SECTORS + 1, 4); rejected_mount(vol, raw, PS1_ISO_FORMAT);
	fixture(raw); sector(raw, 17)[0] = 1; rejected_mount(vol, raw, PS1_ISO_FORMAT);
	fixture(raw); dual(sector(raw, 16) + 158, SECTORS - 1, 4); rejected_mount(vol, raw, PS1_ISO_FORMAT);
	fixture(raw); sector(raw, ROOT + 1)[0] = 33; rejected_boot(vol, raw, ram, PS1_ISO_FORMAT, 0);
	fixture(raw); sector(raw, ROOT + 1)[32] = 255; rejected_boot(vol, raw, ram, PS1_ISO_FORMAT, 0);
	fixture(raw);
	for (unsigned at = 0; at < 2032; at += 254) {
		entry(sector(raw, ROOT) + at, "\0", 1, ROOT, 4096, 1); sector(raw, ROOT)[at] = 254;
	}
	sector(raw, ROOT)[2032] = 34; /* a record cannot straddle a logical block */
	rejected_boot(vol, raw, ram, PS1_ISO_FORMAT, 0);
	fixture(raw); sector(raw, ROOT + 1)[25] = 0x80; rejected_boot(vol, raw, ram, PS1_ISO_UNSUPPORTED, 0);
	fixture(raw); sector(raw, ROOT + 1)[26] = 1; rejected_boot(vol, raw, ram, PS1_ISO_UNSUPPORTED, 0);
	fixture(raw); sector(raw, ROOT + 1)[6] ^= 1; rejected_boot(vol, raw, ram, PS1_ISO_FORMAT, 0);
	fixture(raw); entry(sector(raw, ROOT + 1) + 46, "SYSTEM.CNF;1", 12, CNF, sizeof(config) - 1, 0);
	rejected_boot(vol, raw, ram, PS1_ISO_FORMAT, 0);
	fixture(raw); memcpy(sector(raw, CNF), "BORK", 4); rejected_boot(vol, raw, ram, PS1_ISO_UNSUPPORTED, 0);
	fixture(raw); sector(raw, CNF)[6] = '8'; rejected_boot(vol, raw, ram, PS1_ISO_UNSUPPORTED, 0);
	fixture(raw); memset(sector(raw, CNF), 0, 2048);
	memcpy(sector(raw, CNF), duplicate, sizeof(duplicate) - 1);
	rejected_boot(vol, raw, ram, PS1_ISO_FORMAT, 0);
	fixture(raw); memset(sector(raw, CNF), 0, 2048); memcpy(sector(raw, CNF), "TCB=4\n", 6);
	rejected_boot(vol, raw, ram, PS1_ISO_FORMAT, 0); /* malformed CNF never selects PSX.EXE */
	fixture(raw); dual(sector(raw, ROOT + 1) + 10, 2049, 4); rejected_boot(vol, raw, ram, PS1_ISO_UNSUPPORTED, 0);
	fixture(raw); sector(raw, EXE)[0] = 'X'; rejected_boot(vol, raw, ram, PS1_ISO_EXE, 0);
	fixture(raw); put32(sector(raw, EXE) + 0x18, 0x801ff000u); rejected_boot(vol, raw, ram, PS1_ISO_EXE, 0);
	fixture(raw); raw[(EXE + 2) * PS1_DISC_SECTOR_BYTES + 15] = 1;
	rejected_boot(vol, raw, ram, PS1_ISO_FORMAT, 1); /* error after the first payload block */
	fixture(raw); persist(vol, raw, &file); assert(!mount_file(&file, &iso));
	memset(sector(raw, SUBDIR) + 112, 0, 2048 - 112);
	entry(sector(raw, SUBDIR) + 112, "LOOP", 4, SUBDIR, 2048, 1); persist(vol, raw, &file);
	assert(!mount_file(&file, &iso));
	assert(ps1_iso_find(&iso, "BIN/LOOP/LOOP/LOOP/LOOP/LOOP/LOOP/LOOP/BOOT.EXE", &extent) == PS1_ISO_ARGUMENT);
	fat_vol broken = *vol; struct fault fault = {vol->rd, vol->ctx, 0};
	broken.rd = failed; broken.ctx = &fault; iso.disc.file.v = &broken;
	assert(ps1_iso_find(&iso, NULL, &extent) == PS1_ISO_ARGUMENT && !fault.hits);
	memset(bytes, 0xcc, sizeof(bytes));
	assert(ps1_iso_read(&iso, &old, 0, bytes, sizeof(bytes)) == PS1_ISO_IO && fault.hits);
	for (unsigned i = 0; i < sizeof(bytes); i++) assert(!bytes[i]);
	puts("PS1 ISO primary tree/CNF/extent/EXE bounds, fallback and partial-read rejection passed");
}
static struct output_trace { unsigned video, audio, samples, lit, nonzero; uint32_t pixels, pcm; } trace;
static void video(void *ctx, const struct pcsx_pico_frame *frame)
{
	assert(pcsx_pico_machine_close(1) == PCSX_MACHINE_BUSY);
	EXE_HEADER head;
	(void)ctx; assert(pcsx_pico_cd_load_boot() == PS1_ISO_ARGUMENT);
	assert(pcsx_pico_snapshot_restore(NULL, 0, NULL, 0, NULL) == PCSX_SNAPSHOT_BUSY);
	trace.video++;
	unsigned fields[] = {frame->stride_bytes, frame->bgr24, frame->x, frame->y,
		frame->w, frame->h, frame->output_w, frame->output_h, frame->pixels != NULL};
	trace.pixels = crc32(trace.pixels, (const uint8_t *)fields, sizeof(fields));
	if (frame->pixels) for (unsigned y = 0; y < frame->h; y++) {
		trace.pixels = crc32(trace.pixels, frame->pixels + y * frame->stride_bytes, frame->w * (frame->bgr24 ? 3u : 2u));
		for (unsigned x = 0; x < frame->w * (frame->bgr24 ? 3u : 2u); x++) trace.lit += frame->pixels[y * frame->stride_bytes + x] != 0;
	}
	assert(LoadCdromFile("BIN/SECOND.EXE;1", 1, &head, NULL) < 0);
	assert(CheckCdrom() < 0);
	assert(pcsx_pico_cd_boot_begin() == PS1_ISO_ARGUMENT);
	assert(LoadCdromMainExe(NULL) < 0);
	assert(pcsx_pico_cd_open_path(NULL, NULL) == PCSX_CD_BUSY);
}
static void audio(void *ctx, const int16_t *samples, unsigned frames)
{
	assert(pcsx_pico_machine_close(1) == PCSX_MACHINE_BUSY);
	(void)ctx; assert(pcsx_pico_cd_load_boot() == PS1_ISO_ARGUMENT);
	assert(pcsx_pico_snapshot_restore(NULL, 0, NULL, 0, NULL) == PCSX_SNAPSHOT_BUSY);
	trace.audio++; trace.samples += frames; trace.pcm = crc32(trace.pcm, (const uint8_t *)samples, frames * 4u);
	for (unsigned i = 0; i < frames * 2u; i++) trace.nonzero += samples[i] != 0;
}
static void machine(fat_vol *vol, uint8_t *raw, unsigned region)
{
	size_t hb = pcsx_pico_bios_bytes(), sb = pcsx_pico_spu_bytes(), gb = pcsx_pico_gpu_bytes();
	uint8_t *hraw = malloc(hb + 32), *sraw = malloc(sb + 32), *graw = malloc(gb + 128);
	assert(hraw && sraw && graw);
	void *scratch = (void *)(((uintptr_t)hraw + 31u) & ~(uintptr_t)15u);
	void *sound = (void *)(((uintptr_t)sraw + 31u) & ~(uintptr_t)15u);
	void *graphics = (void *)(((uintptr_t)graw + 127u) & ~(uintptr_t)63u);
	fat_file file;
	fixture(raw); persist(vol, raw, &file);
	assert(pcsx_pico_cd_load_boot() == PS1_ISO_ARGUMENT);
	assert(!pcsx_pico_bios_prepare(scratch, hb, region, region));
	assert(!pcsx_pico_spu_open(sound, sb, audio, NULL)); assert(!pcsx_pico_gpu_open(graphics, gb, video, NULL));
	assert(!pcsx_pico_cd_open(&file));
	assert(pcsx_pico_cd_load_boot() == PS1_ISO_ARGUMENT); /* HLE is not READY */
	assert(!pcsx_pico_bios_boot_state());
	Config.HLE = 0; assert(pcsx_pico_cd_load_boot() == PS1_ISO_ARGUMENT); Config.HLE = 1;
	u32 cycle = psxRegs.cycle, interrupts = psxRegs.interrupt;
	assert(!pcsx_pico_cd_load_boot());
	assert(Config.HLE && Config.PsxType == region && Config.FractionalFramerate == (int)region);
	assert(psxRegs.cycle == cycle && psxRegs.interrupt == interrupts);
	assert(psxRegs.pc == 0x80010000u && psxRegs.GPR.n.gp == 0x80018000u);
	assert(psxRegs.GPR.n.sp == 0x801f0000u && psxRegs.GPR.n.fp == psxRegs.GPR.n.sp);
	assert(psxRegs.GPR.n.t0 == psxRegs.GPR.n.sp && psxRegs.GPR.n.t3 == psxRegs.pc);
	assert(psxMu32(0xa0) >> 26 == 0x3b); /* actual HLE trampolines survived */
	memset(psxRegs.ptrs.psxM + 0x20000, 0xcc, 2048);
	psxRegs.ptrs.psxM[0x1ffffe] = 'A'; psxRegs.ptrs.psxM[0x1fffff] = 'B';
	pcsx_probe_allow_frames(1);
	char path[128], saved[128]; memset(path, 0x5c, sizeof(path)); memcpy(saved, path, sizeof(path));
	assert(pcsx_pico_cd_guest_path(0x801ffffeu, 0x80013000u, 60, "", 1, path, sizeof(path)) < 0);
	assert(!memcmp(path, saved, sizeof(path)));
	memcpy(psxRegs.ptrs.psxM + 0x12000, "SECOND.EXE;1", 13);
	assert(!pcsx_pico_cd_guest_path(0xa0012000u, 0xa0013000u, 60, "BIN", 4, path, sizeof(path)));
	assert(!strcmp(path, "BIN/SECOND.EXE;1"));
	assert(!pcsx_pico_cd_guest_path(0x80012000u, 0x80013000u, 60, "BIN\\", 5, path, sizeof(path)));
	assert(!strcmp(path, "BIN/SECOND.EXE;1"));
	EXE_HEADER header, old_header; u8 time[3] = {0x5c,0x5c,0x5c};
	memset(&header, 0x5c, sizeof(header)); old_header = header;
	assert(LoadCdromFile("MISSING.EXE;1", 1, &header, time) < 0 && !memcmp(&header, &old_header, sizeof(header)));
	assert(time[0] == 0x5c && time[1] == 0x5c && time[2] == 0x5c);
	for (unsigned i = 0; i < 1024 && psxRegs.GPR.r[17] != 0xbeef; i++)
		psxInt.ExecuteBlock(&psxRegs, EXEC_CALLER_OTHER);
	assert(psxRegs.GPR.r[17] == 0xbeef && psxMu32(LOAD + 0x900) == sizeof(message) - 1);
	assert(psxMu32(LOAD + 0x904) == 1 && psxMu32(LOAD + 0x908) == 0xccccccccu);
	assert(psxMu32(LOAD + 0x90c) == 1 && !psxMu32(LOAD + 0x910));
	assert(!psxMu32(LOAD + 0x914) && !psxMu32(LOAD + 0x918));
	assert(psxMu32(0x20000) == 0x241255aau && psxMu32(0x13000) == 0x80020000u);
	assert(!LoadCdromFile("BIN/SECOND.EXE;1", 0, &header, time));
	assert(time[0] == 0 && time[1] == 2 && time[2] == 0x31);
	assert(!LoadCdromFile("BIN/SECOND.EXE;1", 1, &header, time) && time[2] == 0x32);
	assert(!pcsx_pico_gpu_present());
	assert(!pcsx_pico_cd_close()); assert(!pcsx_pico_gpu_close()); assert(!pcsx_pico_spu_close());
	assert(!pcsx_pico_bios_close());
	/* A bad second payload block must not publish a new PC/GP/SP. */
	fixture(raw); raw[(EXE + 2) * PS1_DISC_SECTOR_BYTES + 15] = 1; persist(vol, raw, &file);
	assert(!pcsx_pico_bios_prepare(scratch, hb, region, region));
	assert(!pcsx_pico_spu_open(sound, sb, audio, NULL)); assert(!pcsx_pico_gpu_open(graphics, gb, video, NULL));
	assert(!pcsx_pico_bios_boot_state() && !pcsx_pico_cd_open(&file));
	psxRegisters old = psxRegs;
	assert(pcsx_pico_cd_load_boot() == PS1_ISO_FORMAT && !memcmp(&old, &psxRegs, sizeof(old)));
	for (unsigned i = 0; i < TEXT; i++) assert(!psxRegs.ptrs.psxM[LOAD + i]);
	memset(psxRegs.ptrs.psxM + LOAD, 0xcc, TEXT);
	memset(&header, 0x5c, sizeof(header)); old_header = header; memset(time, 0x5c, sizeof(time));
	assert(LoadCdromFile("BIN/BOOT.EXE;1", 1, &header, time) < 0);
	assert(!memcmp(&old, &psxRegs, sizeof(old)) && !memcmp(&header, &old_header, sizeof(header)));
	assert(time[0] == 0x5c && time[1] == 0x5c && time[2] == 0x5c);
	for (unsigned i = 0; i < TEXT; i++) assert(!psxRegs.ptrs.psxM[LOAD + i]);
	assert(!pcsx_pico_cd_close()); assert(!pcsx_pico_gpu_close()); assert(!pcsx_pico_spu_close());
	assert(!pcsx_pico_bios_close());
	printf("PCSX real MIPS ISO/CNF boot and HLE CD Load/LoadHeader/strlen passed: region=%u\n", region);
	free(hraw); free(sraw); free(graw);
}
static void id_emit(uint8_t *raw, unsigned *n, u32 op)
{ assert(*n < 512); put32(sector(raw, EXE + 1) + (*n)++ * 4, op); }
static void id_byte(uint8_t *raw, unsigned *n, unsigned reg, unsigned value)
{ id_emit(raw, n, 0x34090000u | value); id_emit(raw, n, 0xa1090000u | reg); }
static void id_irq(uint8_t *raw, unsigned *n, unsigned wanted)
{
	id_byte(raw, n, 0x1800, 1);
	id_emit(raw, n, 0x91091803u); id_emit(raw, n, 0); id_emit(raw, n, 0x31290007u);
	id_emit(raw, n, 0x240a0000u | wanted); id_emit(raw, n, 0x152afffbu); id_emit(raw, n, 0);
}
static void id_response(uint8_t *raw, unsigned *n, unsigned offset)
{ id_emit(raw, n, 0x91091801u); id_emit(raw, n, 0); id_emit(raw, n, 0xa2090000u | offset); }
static void id_ack(uint8_t *raw, unsigned *n)
{ id_byte(raw, n, 0x1803, 0x1f); id_byte(raw, n, 0x1800, 0); }
static void identity_fixture(uint8_t *raw, const char *name, const char *marker, int known)
{
	char cnf_text[256], filename[32];
	unsigned n = 0;
	fixture(raw);
	assert(snprintf(cnf_text, sizeof(cnf_text), "BOOT=cdrom:\\BIN\\%s;1\n", name) < (int)sizeof(cnf_text));
	assert(snprintf(filename, sizeof(filename), "%s;1", name) < (int)sizeof(filename));
	memset(sector(raw, SUBDIR), 0, 2048);
	n += entry(sector(raw, SUBDIR), "\0", 1, SUBDIR, 2048, 1);
	n += entry(sector(raw, SUBDIR) + n, "\1", 1, ROOT, 4096, 1);
	entry(sector(raw, SUBDIR) + n, filename, strlen(filename), EXE, 2048 + TEXT, 0);
	memset(sector(raw, CNF), 0, 2048); memcpy(sector(raw, CNF), cnf_text, strlen(cnf_text));
	dual(sector(raw, ROOT + 1) + 10, strlen(cnf_text), 4);
	memset(sector(raw, 16) + 40, ' ', 32); memcpy(sector(raw, 16) + 40, "ORIGINAL_DISC_FIXTURE", 21);
	if (marker) memcpy(sector(raw, 4) + 60, marker, strlen(marker));
	memset(sector(raw, EXE + 1), 0, 2048); memset(sector(raw, EXE + 2), 0, 2048); n = 0;
	id_emit(raw, &n, 0x3c081f80u); id_emit(raw, &n, 0x3c108001u); id_emit(raw, &n, 0x36103000u);
	id_byte(raw, &n, 0x1800, 1); id_byte(raw, &n, 0x1802, 0x1f); id_byte(raw, &n, 0x1800, 0);
	id_byte(raw, &n, 0x1801, 1); id_irq(raw, &n, 3); id_response(raw, &n, 8); id_ack(raw, &n);
	id_byte(raw, &n, 0x1801, 0x1a); id_irq(raw, &n, 3); id_response(raw, &n, 8); id_ack(raw, &n);
	id_irq(raw, &n, known ? 2 : 5);
	for (unsigned i = 0; i < 8; i++) id_response(raw, &n, i);
	id_ack(raw, &n); id_emit(raw, &n, 0x3411beefu); id_emit(raw, &n, 0x1000ffffu); id_emit(raw, &n, 0);
}
static void identity_rejections(fat_vol *vol, uint8_t *raw)
{
	fat_file file;
	struct ps1_iso_boot boot, old;
	identity_fixture(raw, "SLUS_000.00", "Inc.", 1); persist(vol, raw, &file);
	memset(&boot, 0x5c, sizeof(boot)); old = boot;
	assert(ps1_iso_probe(&file, &boot) == PS1_ISO_FORMAT && !memcmp(&boot, &old, sizeof(boot)));
	identity_fixture(raw, "SLES_000.00", "Euro pe", 1); sector(raw, 16)[40] = 0x1f;
	persist(vol, raw, &file); assert(ps1_iso_probe(&file, &boot) == PS1_ISO_FORMAT && !memcmp(&boot, &old, sizeof(boot)));
	identity_fixture(raw, "SLPS_000.00", "Inc.", 1); raw[4 * PS1_DISC_SECTOR_BYTES + 15] = 1;
	persist(vol, raw, &file); assert(ps1_iso_probe(&file, &boot) == PS1_ISO_FORMAT && !memcmp(&boot, &old, sizeof(boot)));
	fixture(raw); sector(raw, ROOT + 1)[33] = 'X'; persist(vol, raw, &file);
	assert(!ps1_iso_probe(&file, &boot) && !boot.id[0] && boot.region == PS1_ISO_REGION_UNKNOWN);
	/* The primary descriptor may follow a boot descriptor: label is not fixed at 16. */
	identity_fixture(raw, "SLES_000.00", "Euro pe", 1);
	memcpy(sector(raw, 18), sector(raw, 17), 2048); memcpy(sector(raw, 17), sector(raw, 16), 2048);
	memset(sector(raw, 16), 0, 2048); memcpy(sector(raw, 16) + 1, "CD001", 5); sector(raw, 16)[6] = 1;
	persist(vol, raw, &file); assert(!ps1_iso_probe(&file, &boot));
	assert(!strcmp(boot.label, "ORIGINAL_DISC_FIXTURE") && !strcmp(boot.id, "SLES00000"));
	identity_fixture(raw, "TEST_000.00", NULL, 0); persist(vol, raw, &file);
	assert(!ps1_iso_probe(&file, &boot) && !boot.id[0] && !boot.region);
	identity_fixture(raw, "sles_000.00", "Euro pe", 1); persist(vol, raw, &file);
	assert(!ps1_iso_probe(&file, &boot) && !strcmp(boot.id, "SLES00000") && boot.region == PS1_ISO_REGION_EU);
	struct fault fault = {vol->rd, vol->ctx, 0}; fat_vol broken = *vol;
	broken.rd = failed; broken.ctx = &fault; file.v = &broken; old = boot;
	assert(ps1_iso_probe(&file, &boot) == PS1_ISO_IO && fault.hits && !memcmp(&boot, &old, sizeof(boot)));
	puts("PS1 disc preflight rejected conflicting hints, bad label/sector and invented fallback identity; non-first PVD passed");
}
static const char selected_cue_path[] = "/roms/ps1/CUE/Game.cue";
static void selected_fixture(fat_vol *vol, const uint8_t *raw, unsigned mode);
static void identity_machine(fat_vol *vol, uint8_t *raw, unsigned region, unsigned mode)
{
	static const char *const names[] = {"BOOT.EXE", "SLUS_000.00", "SLPS_000.00", "SLES_000.00"};
	static const char *const markers[] = {NULL, "of America", "Inc.", "Euro pe"};
	static const char *const ids[] = {"", "SLUS00000", "SLPS00000", "SLES00000"};
	size_t hb = pcsx_pico_bios_bytes(), sb = pcsx_pico_spu_bytes(), gb = pcsx_pico_gpu_bytes();
	uint8_t *hraw = malloc(hb + 32), *sraw = malloc(sb + 32), *graw = malloc(gb + 128);
	assert(hraw && sraw && graw);
	void *scratch = (void *)(((uintptr_t)hraw + 31u) & ~(uintptr_t)15u);
	void *sound = (void *)(((uintptr_t)sraw + 31u) & ~(uintptr_t)15u);
	void *graphics = (void *)(((uintptr_t)graw + 127u) & ~(uintptr_t)63u);
	fat_file file;
	struct ps1_iso_boot boot;
	identity_fixture(raw, names[region], markers[region], region != 0); persist(vol, raw, &file);
	if (mode != PS1_DISC_MODE2) selected_fixture(vol, raw, mode);
	psxRegisters before = psxRegs; PcsxConfig config_before = Config;
	assert(!(mode != PS1_DISC_MODE2 ? ps1_media_probe(vol, selected_cue_path, &boot) : ps1_iso_probe(&file, &boot)));
	assert(boot.region == region && !strcmp(boot.id, ids[region]));
	assert(!memcmp(&before, &psxRegs, sizeof(before)) && !memcmp(&config_before, &Config, sizeof(Config)));
	assert(boot.exe.pc == 0x80010000u && boot.file.lba == EXE && !strcmp(boot.label, "ORIGINAL_DISC_FIXTURE"));
	unsigned pal = boot.region == PS1_ISO_REGION_EU;
	assert(!pcsx_pico_bios_prepare(scratch, hb, pal, 0));
	assert(!pcsx_pico_spu_open(sound, sb, audio, NULL)); assert(!pcsx_pico_gpu_open(graphics, gb, video, NULL));
	assert(!pcsx_pico_bios_boot_state());
	assert(!(mode != PS1_DISC_MODE2 ? pcsx_pico_cd_open_path(vol, selected_cue_path) : pcsx_pico_cd_open(&file)));
	Config.PsxAuto = 1; Config.PsxRegion = PSX_REGION_US;
	assert(!CdromId[0] && !CdromLabel[0]);
	before = psxRegs;
	if (region) {
		Config.PsxType = !pal;
		assert(CheckCdrom() < 0 && !CdromId[0] && !CdromLabel[0] && Config.PsxType == !pal);
		assert(!memcmp(&before, &psxRegs, sizeof(before))); Config.PsxType = pal;
	}
	assert(!CheckCdrom() && !strcmp(CdromId, ids[region]) && !strcmp(CdromLabel, boot.label));
	assert(!memcmp(&before, &psxRegs, sizeof(before)) && Config.PsxType == pal && !CdromFrontendId);
	assert(Config.PsxRegion == (region == PS1_ISO_REGION_JP ? PSX_REGION_JP : region == PS1_ISO_REGION_EU ? PSX_REGION_EU : PSX_REGION_US));
	struct fault fault = {vol->rd, vol->ctx, 0};
	vol->rd = failed; vol->ctx = &fault;
	assert(CheckCdrom() < 0 && fault.hits && !strcmp(CdromId, ids[region]) && !strcmp(CdromLabel, boot.label));
	assert(!memcmp(&before, &psxRegs, sizeof(before)) && Config.PsxType == pal);
	vol->rd = fault.rd; vol->ctx = fault.ctx;
	assert(!pcsx_pico_cd_load_boot()); pcsx_probe_allow_frames(1);
	for (unsigned i = 0; i < 60000 && psxRegs.GPR.r[17] != 0xbeef; i++) {
		psxInt.ExecuteBlock(&psxRegs, EXEC_CALLER_OTHER);
		if ((s32)(psxRegs.next_interupt - psxRegs.cycle) > 0) psxRegs.cycle = psxRegs.next_interupt;
		gen_interupt(&psxRegs.CP0);
	}
	assert(psxRegs.GPR.r[17] == 0xbeef);
	assert(!!(psxMu8(0x13001) & 0x80) == !region && !!(psxMu8(0x13000) & 8) == !region);
	assert(psxMu8(0x13002) == (region && mode == PS1_DISC_MODE2 ? 0x20 : 0));
	assert(psxMu8(0x13004) == 'S' && psxMu8(0x13005) == 'C' && psxMu8(0x13006) == 'E');
	assert(psxMu8(0x13007) == (pal ? 'E' : region == PS1_ISO_REGION_JP ? 'I' : 'A'));
	assert(!pcsx_pico_gpu_present());
	assert(!pcsx_pico_cd_close() && !CdromId[0] && !CdromLabel[0]);
	assert(!(mode != PS1_DISC_MODE2 ? pcsx_pico_cd_open_path(vol, selected_cue_path) : pcsx_pico_cd_open(&file)));
	assert(!CdromId[0] && !CdromLabel[0]); assert(!pcsx_pico_cd_close());
	assert(!pcsx_pico_gpu_close()); assert(!pcsx_pico_spu_close()); assert(!pcsx_pico_bios_close());
	printf("PCSX real MIPS disc CheckCdrom/GetID passed: region=%u serial=%s format=%u\n", region, ids[region], mode);
	free(hraw); free(sraw); free(graw);
}
static const char selected_cue[] = "REM Generated original fixture\r\nTITLE \"Data only\"\n"
	"FILE \"Tracks\\Data Track.bin\" BINARY\nTRACK 01 MODE2/2352\nINDEX 01 00:02:00\n";
static const char mode1_cue[] = "FILE \"Tracks/Data Track.bin\" BINARY\nTRACK 01 MODE1/2352\nINDEX 01 00:02:00\n";
static const char cooked_cue[] = "FILE \"Tracks/Data Track.bin\" BINARY\nTRACK 01 MODE1/2048\nINDEX 01 00:02:00\n";
static const char mixed_cue[] = "FILE \"Tracks/Data Track.bin\" BINARY\nTRACK 01 MODE2/2352\nINDEX 01 00:02:00\n"
	"TRACK 02 AUDIO\nINDEX 01 00:02:48\n";
static const char multi_raw_cue[] = "FILE \"Tracks/Data Track.bin\" BINARY\nTRACK 01 MODE2/2352\nINDEX 01 00:02:00\n"
	"FILE \"Tracks/Separate Audio.bin\" BINARY\nTRACK 02 AUDIO\nINDEX 01 00:00:02\n";
static const char multi_cooked_cue[] = "FILE \"Tracks/Data Track.bin\" BINARY\nTRACK 01 MODE1/2048\nINDEX 01 00:02:00\n"
	"FILE \"Tracks/Separate Audio.bin\" BINARY\nTRACK 02 AUDIO\nINDEX 01 00:00:02\n";
static const char stored_gap_cue[] = "FILE \"Tracks/Data Track.bin\" BINARY\nTRACK 01 MODE2/2352\nINDEX 01 00:02:00\n"
	"TRACK 02 AUDIO\nINDEX 00 00:02:48\nINDEX 01 00:02:50\n";
static const char virtual_gap_cue[] = "FILE \"Tracks/Data Track.bin\" BINARY\nTRACK 01 MODE1/2048\nINDEX 01 00:02:00\n"
	"FILE \"Tracks/Separate Audio.bin\" BINARY\nTRACK 02 AUDIO\nPREGAP 00:00:02\nINDEX 01 00:00:02\n";
static void selected_fixture(fat_vol *vol, const uint8_t *raw, unsigned mode)
{
	const unsigned stride = mode == 3 || mode == 6 || mode == 8 ? PS1_DISC_DATA_BYTES : PS1_DISC_SECTOR_BYTES;
	const unsigned prefix = 150u * stride, payload = SECTORS * stride + (mode == 4 || mode == 7 ? 4u * stride : 0);
	uint8_t *data = malloc(prefix + payload); assert(data);
	memset(data, 0xa5, prefix);
	if (mode == 3 || mode == 6 || mode == 8) for (unsigned lba = 0; lba < SECTORS; lba++)
		memcpy(data + prefix + lba * stride, raw + lba * PS1_DISC_SECTOR_BYTES + 24, stride);
	else {
		memcpy(data + prefix, raw, RAW_BYTES);
		if (mode == 4 || mode == 7) memset(data + prefix + RAW_BYTES, 0, 4u * stride); /* original silent audio */
	}
	if (mode == PS1_DISC_MODE1) for (unsigned lba = 0; lba < SECTORS; lba++) {
		uint8_t *p = data + prefix + lba * PS1_DISC_SECTOR_BYTES;
		memmove(p + 16, p + 24, 2048); memset(p + 2064, 0, PS1_DISC_SECTOR_BYTES - 2064);
		if (p[15] == 2) p[15] = 1; /* preserve an intentionally malformed header */
	}
	assert(!fat_wr_mkpath(vol, "/roms/ps1/CUE/Tracks"));
	assert(!fat_wr_put(vol, "/roms/ps1/CUE/Tracks", "Data Track.bin", data, prefix + payload));
	if (mode == 3) assert(!fat_wr_put(vol, "/roms/ps1/CUE", "BOOT.ISO", data + prefix, payload));
	if (mode == 5 || mode == 6 || mode == 8) {
		uint8_t *audio = calloc(6, PS1_DISC_SECTOR_BYTES); assert(audio);
		memset(audio, 0xa5, 2u * PS1_DISC_SECTOR_BYTES);
		assert(!fat_wr_put(vol, "/roms/ps1/CUE/Tracks", "Separate Audio.bin", audio, 6u * PS1_DISC_SECTOR_BYTES)); free(audio);
	}
	const char *cue = mode == 8 ? virtual_gap_cue : mode == 7 ? stored_gap_cue : mode == 6 ? multi_cooked_cue : mode == 5 ? multi_raw_cue : mode == 4 ? mixed_cue :
		mode == 3 ? cooked_cue : mode == PS1_DISC_MODE1 ? mode1_cue : selected_cue;
	assert(!fat_wr_put(vol, "/roms/ps1/CUE", "Game.cue", cue, strlen(cue)));
	free(data);
}
static void rejected_cue(const char *text, int expected)
{
	struct ps1_cue cue, old;
	memset(&cue, 0x5c, sizeof(cue)); old = cue;
	assert(ps1_cue_parse(text, strlen(text), &cue) == expected && !memcmp(&cue, &old, sizeof(cue)));
}
static void media_tests(fat_vol *vol, uint8_t *raw)
{
	struct ps1_cue cue, old_cue;
	assert(!ps1_cue_parse(selected_cue, sizeof(selected_cue) - 1, &cue));
	assert(cue.index01 == 150 && cue.mode == PS1_DISC_MODE2 && !strcmp(cue.file, "Tracks/Data Track.bin")); old_cue = cue;
	assert(ps1_cue_parse(selected_cue, sizeof(selected_cue), &cue) == PS1_ISO_FORMAT && !memcmp(&cue, &old_cue, sizeof(cue)));
	assert(ps1_cue_parse(selected_cue, PS1_CUE_MAX_BYTES + 1u, &cue) == PS1_ISO_UNSUPPORTED);
	static const char bom_cue[] = "\xef\xbb\xbf" "FILE A.BIN BINARY\rTRACK 01 MODE2/2352\rPREGAP 00:00:00\rINDEX 01 00:00:00";
	assert(!ps1_cue_parse(bom_cue, sizeof(bom_cue) - 1, &cue));
	assert(!ps1_cue_parse(mode1_cue, sizeof(mode1_cue) - 1, &cue) && cue.mode == PS1_DISC_MODE1 && cue.index01 == 150);
	assert(!ps1_cue_parse(cooked_cue, sizeof(cooked_cue) - 1, &cue) && cue.mode == PS1_DISC_MODE1 && cue.source_bytes == PS1_DISC_DATA_BYTES);
	assert(!ps1_cue_parse(multi_cooked_cue, sizeof(multi_cooked_cue) - 1, &cue) && cue.file_count == 2 && cue.track_count == 2);
	assert(cue.source_bytes == PS1_DISC_DATA_BYTES && cue.track[1].source_bytes == PS1_DISC_SECTOR_BYTES && cue.track[1].file_index == 1);
	assert(!ps1_cue_parse(stored_gap_cue, sizeof(stored_gap_cue) - 1, &cue) && cue.track[1].index00 == 198 && cue.track[1].index01 == 200);
	assert(!ps1_cue_parse(virtual_gap_cue, sizeof(virtual_gap_cue) - 1, &cue) && cue.track[1].pregap == 2 && cue.track[1].index00 == 2);
	static const char *const malformed_gaps[] = {
		"INDEX 00 00:00:02\nINDEX 00 00:00:03\nINDEX 01 00:00:04",
		"INDEX 01 00:00:04\nINDEX 00 00:00:02", "INDEX 00 00:00:04\nINDEX 01 00:00:03",
		"INDEX 00 00:00:00\nINDEX 01 00:00:01", "INDEX 00 00:00:02",
		"PREGAP 00:00:02\nPREGAP 00:00:02\nINDEX 01 00:00:04",
		"PREGAP 00:00:02\nINDEX 00 00:00:02\nINDEX 01 00:00:04",
		"INDEX 00 00:00:02\nPREGAP 00:00:02\nINDEX 01 00:00:04",
		"INDEX 01 00:00:04\nPREGAP 00:00:02",
	};
	for (unsigned i = 0; i < sizeof(malformed_gaps) / sizeof(malformed_gaps[0]); i++) {
		char text[256]; int n = snprintf(text, sizeof(text), "FILE A.BIN BINARY\nTRACK 01 MODE2/2352\nINDEX 01 00:00:00\nTRACK 02 AUDIO\n%s", malformed_gaps[i]);
		assert(n > 0 && (unsigned)n < sizeof(text)); rejected_cue(text, PS1_ISO_FORMAT);
	}
	char roster[PS1_CUE_MAX_BYTES]; unsigned used = (unsigned)snprintf(roster, sizeof(roster), "FILE A.BIN BINARY\n");
	for (unsigned track = 1; track <= PS1_MEDIA_MAX_TRACKS; track++)
		used += (unsigned)snprintf(roster + used, sizeof(roster) - used, "TRACK %02u %s\nINDEX 01 00:%02u:%02u\n",
			track, track == 1 ? "MODE2/2352" : "AUDIO", (track - 1) / 75u, (track - 1) % 75u);
	assert(used < sizeof(roster) && !ps1_cue_parse(roster, used, &cue) && cue.track_count == PS1_MEDIA_MAX_TRACKS);
	assert(cue.track[98].index01 == 98 && cue.track[98].mode == PS1_MEDIA_AUDIO); old_cue = cue;
	used += (unsigned)snprintf(roster + used, sizeof(roster) - used, "TRACK 100 AUDIO\nINDEX 01 00:01:24\n");
	assert(ps1_cue_parse(roster, used, &cue) == PS1_ISO_UNSUPPORTED && !memcmp(&cue, &old_cue, sizeof(cue)));
	rejected_cue("FILE A.BIN BINARY\nTRACK 01 MODE2/2048\nINDEX 01 00:00:00", PS1_ISO_UNSUPPORTED);
	rejected_cue("FILE A.BIN BINARY\nTRACK 01 MODE2/2336\nINDEX 01 00:00:00", PS1_ISO_UNSUPPORTED);
	rejected_cue("FILE A.BIN BINARY\nTRACK 01 AUDIO\nINDEX 01 00:00:00", PS1_ISO_UNSUPPORTED);
	rejected_cue("FILE A.BIN WAVE\nTRACK 01 MODE2/2352\nINDEX 01 00:00:00", PS1_ISO_UNSUPPORTED);
	rejected_cue("FILE A.BIN BINARY\nTRACK 01 MODE2/2352\nINDEX 01 00:60:00", PS1_ISO_FORMAT);
	rejected_cue("FILE A.BIN BINARY\nTRACK 01 MODE2/2352\nINDEX 01 00:00:75", PS1_ISO_FORMAT);
	rejected_cue("FILE A.BIN BINARY\nTRACK 01 MODE2/2352", PS1_ISO_FORMAT);
	rejected_cue("FILE A.BIN BINARY\nTRACK 01 MODE2/2352\nINDEX 01 00:00:00\nINDEX 01 00:00:00", PS1_ISO_FORMAT);
	rejected_cue("FILE A.BIN BINARY\nTRACK 01 MODE2/2352\nINDEX 01 00:00:00\nTRACK 02 MODE2/2352", PS1_ISO_UNSUPPORTED);
	rejected_cue("FILE A.BIN BINARY\nTRACK 01 MODE2/2352\nINDEX 01 00:00:00\nTRACK 02 AUDIO", PS1_ISO_FORMAT);
	rejected_cue("FILE A.BIN BINARY\nTRACK 01 MODE1/2048\nINDEX 01 00:00:00\nTRACK 02 AUDIO\nINDEX 01 00:00:10", PS1_ISO_UNSUPPORTED);
	rejected_cue("FILE A.BIN BINARY\nTRACK 01 MODE2/2352\nINDEX 01 00:00:10\nTRACK 02 AUDIO\nINDEX 01 00:00:10", PS1_ISO_FORMAT);
	rejected_cue("FILE A.BIN BINARY\nTRACK 01 MODE2/2352\nINDEX 01 00:00:10\nTRACK 03 AUDIO\nINDEX 01 00:00:11", PS1_ISO_UNSUPPORTED);
	rejected_cue("FILE A.BIN BINARY\nTRACK 01 MODE2/2352\nINDEX 01 00:00:00\nFILE B.BIN BINARY", PS1_ISO_FORMAT);
	rejected_cue("FILE A.BIN BINARY\nFILE B.BIN BINARY\nTRACK 01 MODE2/2352\nINDEX 01 00:00:00", PS1_ISO_FORMAT);
	rejected_cue("FILE A.BIN BINARY\nTRACK 01 MODE2/2352\nINDEX 01 00:00:00\nFILE ../B.BIN BINARY\nTRACK 02 AUDIO\nINDEX 01 00:00:00", PS1_ISO_FORMAT);
	rejected_cue("FILE A.BIN BINARY\nTRACK 01 MODE2/2352\nINDEX 00 00:00:00\nINDEX 01 00:02:00", PS1_ISO_UNSUPPORTED);
	rejected_cue("FILE A.BIN BINARY\nTRACK 01 MODE2/2352\nPREGAP 00:02:00\nINDEX 01 00:00:00", PS1_ISO_UNSUPPORTED);
	rejected_cue("FILE A.BIN BINARY\nTRACK 01 MODE2/2352\nFLAGS DCP\nINDEX 01 00:00:00", PS1_ISO_UNSUPPORTED);
	rejected_cue("FILE \"../A.BIN\" BINARY\nTRACK 01 MODE2/2352\nINDEX 01 00:00:00", PS1_ISO_FORMAT);
	rejected_cue("FILE \"Tracks/../A.BIN\" BINARY\nTRACK 01 MODE2/2352\nINDEX 01 00:00:00", PS1_ISO_FORMAT);
	rejected_cue("FILE \"/A.BIN\" BINARY\nTRACK 01 MODE2/2352\nINDEX 01 00:00:00", PS1_ISO_FORMAT);
	rejected_cue("FILE \"C:\\A.BIN\" BINARY\nTRACK 01 MODE2/2352\nINDEX 01 00:00:00", PS1_ISO_FORMAT);
	rejected_cue("FILE \"A.BIN BINARY\nTRACK 01 MODE2/2352\nINDEX 01 00:00:00", PS1_ISO_FORMAT);
	fixture(raw); selected_fixture(vol, raw, PS1_DISC_MODE2);
	struct ps1_disc disc, old;
	struct ps1_iso_boot boot;
	assert(!ps1_media_open(vol, selected_cue_path, &disc) && disc.first_sector == 150 && disc.sectors == SECTORS);
	assert(!ps1_media_probe(vol, selected_cue_path, &boot) && boot.exe.pc == 0x80010000u && boot.file.lba == EXE);
	uint8_t guarded[PS1_DISC_SECTOR_BYTES + 32]; memset(guarded, 0xcc, sizeof(guarded));
	assert(!ps1_disc_read(&disc, SECTORS - 1, guarded + 16, PS1_DISC_SECTOR_BYTES));
	assert(!memcmp(guarded + 16, raw + (SECTORS - 1) * PS1_DISC_SECTOR_BYTES, PS1_DISC_SECTOR_BYTES));
	assert(ps1_disc_read(&disc, SECTORS, guarded + 16, PS1_DISC_SECTOR_BYTES) == PS1_DISC_ARGUMENT);
	for (unsigned i = 16; i < sizeof(guarded) - 16; i++) assert(!guarded[i]);
	for (unsigned i = 0; i < 16; i++) assert(guarded[i] == 0xcc && guarded[sizeof(guarded) - 1 - i] == 0xcc);
	old = disc;
	assert(ps1_media_open(vol, "/roms/ps1/CUE/Tracks/Data Track.bin", &disc) == PS1_ISO_FORMAT && !memcmp(&disc, &old, sizeof(disc)));
	assert(ps1_media_open(vol, "/roms/ps1/CUE/../Game.cue", &disc) == PS1_ISO_ARGUMENT && !memcmp(&disc, &old, sizeof(disc)));
	const char out_of_range[] = "FILE \"Tracks/Data Track.bin\" BINARY\nTRACK 01 MODE2/2352\nINDEX 01 99:59:74";
	assert(!fat_wr_put(vol, "/roms/ps1/CUE", "Bad.cue", out_of_range, sizeof(out_of_range) - 1));
	assert(ps1_media_open(vol, "/roms/ps1/CUE/Bad.cue", &disc) == PS1_ISO_FORMAT && !memcmp(&disc, &old, sizeof(disc)));
	struct fault fault = {vol->rd, vol->ctx, 0}; fat_vol broken = *vol;
	broken.rd = failed; broken.ctx = &fault;
	assert(ps1_media_open(&broken, selected_cue_path, &disc) == PS1_ISO_IO && fault.hits && !memcmp(&disc, &old, sizeof(disc)));
	memset(sector(raw, SECTORS - 1), 0x6b, 2048);
	selected_fixture(vol, raw, PS1_DISC_MODE1);
	assert(!ps1_media_open(vol, selected_cue_path, &disc) && disc.mode == PS1_DISC_MODE1 && disc.first_sector == 150);
	assert(!ps1_media_probe(vol, selected_cue_path, &boot) && boot.exe.pc == 0x80010000u && boot.file.lba == EXE);
	assert(!ps1_disc_read(&disc, SECTORS - 1, guarded + 16, PS1_DISC_SECTOR_BYTES));
	assert(guarded[16 + 15] == 1 && !memcmp(guarded + 16 + 16, sector(raw, SECTORS - 1), 2048));
	old = disc;
	assert(!fat_wr_put(vol, "/roms/ps1/CUE", "Game.cue", selected_cue, sizeof(selected_cue) - 1));
	assert(ps1_media_open(vol, selected_cue_path, &disc) == PS1_ISO_FORMAT && !memcmp(&disc, &old, sizeof(disc)));
	fixture(raw); selected_fixture(vol, raw, 4);
	struct ps1_media mixed;
	assert(!ps1_media_open_toc(vol, selected_cue_path, &mixed) && mixed.track_count == 2 && mixed.sectors == SECTORS + 4);
	assert(mixed.data.sectors == SECTORS && !ps1_media_probe(vol, selected_cue_path, &boot) && boot.file.lba == EXE);
	for (unsigned layout = 5; layout <= 6; layout++) {
		selected_fixture(vol, raw, layout);
		assert(!ps1_media_open_toc(vol, selected_cue_path, &mixed) && mixed.file_count == 2 && mixed.track_count == 2);
		assert(mixed.data.sectors == SECTORS && mixed.track[1].start == SECTORS && mixed.track[1].first_sector == 2);
		assert(!ps1_media_probe(vol, selected_cue_path, &boot) && boot.file.lba == EXE && boot.exe.pc == 0x80010000u);
	}
	for (unsigned layout = 7; layout <= 8; layout++) {
		selected_fixture(vol, raw, layout);
		assert(!ps1_media_open_toc(vol, selected_cue_path, &mixed) && mixed.track[1].pregap == 2);
		assert(mixed.data.sectors == SECTORS && mixed.track[1].start == SECTORS + 2);
		assert(mixed.track[1].stored_pregap == (layout == 7 ? 2u : 0u));
		assert(!ps1_media_probe(vol, selected_cue_path, &boot) && boot.file.lba == EXE);
	}
	puts("PS1 bounded CUE grammar/relative paths/track slices/first-last sectors and media rejection passed");
}
struct bootstrap_reads { fat_read_fn rd; void *ctx; unsigned calls, loading; int fail; };
static uint32_t snapshot_word(const uint8_t *p)
{ return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
struct snapshot_call {
	uint8_t *record, *scratch;
	size_t scratch_bytes, result;
	struct pcsx_pico_snapshot_id id;
};
static void snapshot_frame(void *ctx, unsigned frame, unsigned cycle)
{
	assert(pcsx_pico_snapshot_restore(NULL, 0, NULL, 0, NULL) == PCSX_SNAPSHOT_BUSY);
	assert(pcsx_pico_timing_snapshot_capture(NULL) == PCSX_TIMING_BUSY);
	assert(pcsx_pico_timing_snapshot_restore(NULL, 0) == PCSX_TIMING_BUSY);
	assert(pcsx_pico_cd_capture(NULL) == PCSX_CD_BUSY);
	assert(pcsx_pico_cd_snapshot_restore(NULL, 0) == PCSX_CD_BUSY);
	assert(pcsx_pico_io_capture(NULL) == PCSX_IO_BUSY);
	assert(pcsx_pico_io_snapshot_restore(NULL, 0) == PCSX_IO_BUSY);
	assert(pcsx_pico_mdec_snapshot_capture(NULL) == PCSX_MDEC_BUSY);
	assert(pcsx_pico_cpu_capture(NULL) == PCSX_CPU_BUSY);
	assert(pcsx_pico_cpu_restore(NULL, 0) == PCSX_CPU_BUSY);
	assert(pcsx_pico_mdec_snapshot_restore(NULL, 0) == PCSX_MDEC_BUSY);
	struct snapshot_call *c = ctx; (void)frame; (void)cycle;
	assert(pcsx_pico_snapshot_capture(c->record, PCSX_SNAPSHOT_MIN_BYTES, c->scratch, c->scratch_bytes,
		&c->id, &c->result) == PCSX_SNAPSHOT_BUSY && c->result == 123);
}
void pcsx_probe_cpu_snapshot_test(const void *prefix, size_t bytes);
static void repair_section(uint8_t *p, unsigned section)
{
	uint8_t *d = p + 112 + section * 16u;
	put32(d + 12, crc32(0, p + snapshot_word(d + 4), snapshot_word(d + 8)));
	put32(p + 24, 0); put32(p + 24, crc32(0, p, 256));
}
static void snapshot_joint_test(const struct snapshot_call *c)
{
	uint8_t *bad = malloc(c->result + 1); assert(bad);
	unsigned cpu = snapshot_word(c->record + 112 + 4), cpu_bytes = snapshot_word(c->record + 112 + 8);
	unsigned memory = snapshot_word(c->record + 128 + 4), memory_bytes = snapshot_word(c->record + 128 + 8);
	unsigned cache = cpu + cpu_bytes - PCSX_CACHE_BYTES;
	assert(memory_bytes == 0x2a0000u);
	psxRegisters live = psxRegs; PcsxConfig cfg = Config; unsigned frame = frame_counter;
	uint8_t live_hw[8]; memcpy(live_hw, psxRegs.ptrs.psxH + 0x1070, sizeof(live_hw));
	/* Shift every subsequent section and recompute framing CRCs, so rejection
	 * exercises the actual memory extent rather than an incidental bad offset. */
	for (int delta = -1; delta <= 1; delta += 2) {
		memcpy(bad, c->record, c->result);
		unsigned tail = memory + memory_bytes;
		memmove(bad + tail + delta, bad + tail, c->result - tail);
		if (delta > 0) bad[tail] = 0xa5;
		put32(bad + 128 + 8, memory_bytes + delta);
		for (unsigned i = 2; i < PCSX_SNAPSHOT_SECTIONS; i++) {
			uint8_t *d = bad + 112 + i * 16u;
			put32(d + 4, snapshot_word(d + 4) + delta);
		}
		put32(bad + 12, c->result + delta); repair_section(bad, 1);
		assert(pcsx_pico_snapshot_check(bad, c->result + delta, &c->id) == PCSX_SNAPSHOT_FORMAT);
	}
	/* Both CPU prefix and cache tags pass their own typed checks. Their
	 * combined disabled-mode payload must still be the native all-ones image. */
	memcpy(bad, c->record, c->result);
	bad[cpu + offsetof(psxRegisters, ptrs) + offsetof(PcsxConfig, icache_emulation)] = 0;
	memset(bad + cache, 0xff, PCSX_CACHE_BYTES); put32(bad + cache, 0x80030000u);
	assert(!pcsx_pico_cpu_snapshot_check(bad + cpu, pcsx_pico_cpu_snapshot_bytes()));
	assert(!pcsx_pico_cache_check(bad + cache, PCSX_CACHE_BYTES)); repair_section(bad, 0);
	assert(pcsx_pico_snapshot_check(bad, c->result, &c->id) == PCSX_SNAPSHOT_FORMAT);
	bad[cpu + offsetof(psxRegisters, ptrs) + offsetof(PcsxConfig, icache_emulation)] = 1;
	repair_section(bad, 0); assert(!pcsx_pico_snapshot_check(bad, c->result, &c->id));
	bad[cpu + offsetof(psxRegisters, ptrs) + offsetof(PcsxConfig, icache_emulation)] = 0;
	memset(bad + cache, 0xff, PCSX_CACHE_BYTES); bad[cache + 4] = 0;
	assert(!pcsx_pico_cache_check(bad + cache, PCSX_CACHE_BYTES)); repair_section(bad, 0);
	assert(pcsx_pico_snapshot_check(bad, c->result, &c->id) == PCSX_SNAPSHOT_FORMAT);
	bad[cache + 4] = 0xff; repair_section(bad, 0);
	assert(!pcsx_pico_snapshot_check(bad, c->result, &c->id));
	/* irq_test/MMIO writes synchronize IP2, while a device assertion or the
	 * actual HLE StopRCnt direct mask clear can leave its CPU latch pending. */
	memcpy(bad, c->record, c->result);
	unsigned cause = cpu + offsetof(psxRegisters, CP0.n.Cause);
	unsigned branch = cpu + offsetof(psxRegisters, branchSeen);
	unsigned hw = memory + 0x210000u + 0x1070u;
	uint32_t saved_cause = snapshot_word(bad + cause);
	put32(bad + cause, saved_cause | 0x400u); bad[branch] = 0;
	put32(bad + hw, 0); put32(bad + hw + 4, 0);
	repair_section(bad, 0); repair_section(bad, 1);
	assert(!pcsx_pico_cpu_snapshot_check(bad + cpu, pcsx_pico_cpu_snapshot_bytes()));
	assert(pcsx_pico_snapshot_check(bad, c->result, &c->id) == PCSX_SNAPSHOT_FORMAT);
	put32(psxRegs.ptrs.psxH + 0x1070, 0x10); put32(psxRegs.ptrs.psxH + 0x1074, 0x10);
	assert(pcsx_pico_snapshot_check(bad, c->result, &c->id) == PCSX_SNAPSHOT_FORMAT);
	memcpy(psxRegs.ptrs.psxH + 0x1070, live_hw, sizeof(live_hw));
	bad[branch] = R3000A_BRANCH_HLE_RETURN; repair_section(bad, 0);
	assert(!pcsx_pico_snapshot_check(bad, c->result, &c->id)); /* native lazy clear */
	bad[branch] = 0; put32(bad + cause, saved_cause & ~0x400u);
	put32(bad + hw, 0x10); put32(bad + hw + 4, 0x10);
	repair_section(bad, 0); repair_section(bad, 1);
	assert(!pcsx_pico_snapshot_check(bad, c->result, &c->id)); /* native lazy assert */
	put32(bad + cause, saved_cause | 0x400u); repair_section(bad, 0);
	assert(!pcsx_pico_snapshot_check(bad, c->result, &c->id)); /* latched matching HW */
	assert(!memcmp(&live, &psxRegs, sizeof(live)) && !memcmp(&cfg, &Config, sizeof(cfg)) &&
		frame_counter == frame && !memcmp(live_hw, psxRegs.ptrs.psxH + 0x1070, sizeof(live_hw)));
	assert(!pcsx_pico_snapshot_check(c->record, c->result, &c->id));
	puts("PCSX joint CPU/cache-mode/exact-memory/IRQ-HW and native lazy-phase inspection passed");
	free(bad);
}
static void reject_restore(const struct snapshot_call *c, const void *record, size_t bytes,
	void *scratch, size_t scratch_bytes, const struct pcsx_pico_snapshot_id *id, int expected)
{
	psxRegisters cpu = psxRegs; PcsxConfig cfg = Config; unsigned frame = frame_counter;
	uint32_t ram = crc32(0, psxRegs.ptrs.psxM, 0x210000), hw = crc32(0, psxRegs.ptrs.psxH, 0x10000);
	uint32_t rom = crc32(0, psxRegs.ptrs.psxR, 0x80000);
	struct output_trace before = trace; unsigned notices = pcsx_probe_frame_counts.updates;
	(void)c;
	assert(pcsx_pico_snapshot_restore(record, bytes, scratch, scratch_bytes, id) == expected);
	assert(!memcmp(&cpu, &psxRegs, sizeof(cpu)) && !memcmp(&cfg, &Config, sizeof(cfg)) && frame == frame_counter &&
		ram == crc32(0, psxRegs.ptrs.psxM, 0x210000) && hw == crc32(0, psxRegs.ptrs.psxH, 0x10000) &&
		rom == crc32(0, psxRegs.ptrs.psxR, 0x80000) &&
		!memcmp(&before, &trace, sizeof(trace)) && notices == pcsx_probe_frame_counts.updates && !pcsx_pico_state_live());
}
static void compare_machine(const uint8_t *a, const uint8_t *b, size_t bytes)
{
	assert(snapshot_word(a + 12) == bytes && snapshot_word(b + 12) == bytes);
	for (unsigned i = 0; i < PCSX_SNAPSHOT_SECTIONS; i++) {
		const uint8_t *d = a + 112 + i * 16u, *e = b + 112 + i * 16u;
		unsigned at = snapshot_word(d + 4), n = snapshot_word(d + 8);
		assert(at == snapshot_word(e + 4) && n == snapshot_word(e + 8));
		if (i == 7) {
			/* Only persistence bookkeeping changes on load. Guest card bytes,
			 * SIO/pad continuation and input binding must be byte-exact. */
			PcsxNativeIoState x, y; memcpy(&x, a + at, sizeof(x)); memcpy(&y, b + at, sizeof(y));
			assert(y.meta[3] == y.meta[2]);
			for (unsigned slot = 0; slot < 2; slot++) assert(y.revisions[slot] >= x.revisions[slot]);
			x.meta[3] = y.meta[3] = x.meta[4] = y.meta[4] = 0;
			memset(x.revisions, 0, sizeof(x.revisions)); memset(y.revisions, 0, sizeof(y.revisions));
			assert(!memcmp(&x, &y, sizeof(x)) && !memcmp(a + at + sizeof(x), b + at + sizeof(x), n - sizeof(x)));
		} else if (memcmp(a + at, b + at, n)) {
			for (unsigned j = 0; j < n; j++) if (a[at + j] != b[at + j]) {
				fprintf(stderr, "machine section %u byte %u: %02x != %02x\n", i, j, a[at+j], b[at+j]); break;
			}
			assert(0 && "machine continuation differs");
		}
	}
}
static void machine_frame(void)
{
	unsigned start = frame_counter;
	psxRegs.stop = 0;
	/* A saved raster can already be past VBlankStart. Two frame wraps must
	 * cross a real EmuUpdate and audio delivery from every parked phase. */
	for (unsigned i = 0; i < 1000000 && frame_counter != start + 2 && !psxRegs.stop; i++)
		psxInt.ExecuteBlock(&psxRegs, EXEC_CALLER_OTHER);
	assert(!psxRegs.stop && frame_counter == start + 2);
	psxRegs.stop = 1;
	/* Complete the saved digital-pad transaction through actual MMIO. */
	assert(psxMemRead8(&psxRegs, 0x1f801040) == 0xff);
	psxMemWrite8(&psxRegs, 0x1f801040, 0x42);
	assert(psxMemRead8(&psxRegs, 0x1f801040) == 0x41);
	assert(!pcsx_pico_gpu_present());
}
enum { MACHINE_CD_COMMAND, MACHINE_CD_HELD_ACK, MACHINE_CD_RESPONSE, MACHINE_CD_DMA, MACHINE_CD_CANCELLED_DMA };
struct machine_cd_result { uint8_t bytes[16]; uint32_t irq, chcr, dicr, istat; };
static void machine_cd_out(unsigned reg, unsigned value) { psxMemWrite8(&psxRegs, 0x1f801800u + reg, value); }
static unsigned machine_cd_in(unsigned reg) { return psxMemRead8(&psxRegs, 0x1f801800u + reg); }
static unsigned machine_cd_wait_irq(unsigned wanted)
{
	unsigned irq = 0;
	machine_cd_out(0, 1); psxRegs.stop = 0;
	for (unsigned i = 0; i < 1000000 && !psxRegs.stop; i++) {
		irq = machine_cd_in(3) & 7u;
		if (irq) break;
		psxInt.ExecuteBlock(&psxRegs, EXEC_CALLER_OTHER);
	}
	assert(!psxRegs.stop && irq && (!wanted || irq == wanted));
	psxRegs.stop = 1;
	return irq;
}
static void machine_wait_event(unsigned event)
{
	psxRegs.stop = 0;
	for (unsigned i = 0; i < 1000000 && (psxRegs.interrupt & (1u << event)) && !psxRegs.stop; i++)
		psxInt.ExecuteBlock(&psxRegs, EXEC_CALLER_OTHER);
	assert(!psxRegs.stop && !(psxRegs.interrupt & (1u << event)));
	psxRegs.stop = 1;
}
static void machine_cd_ack(void) { machine_cd_out(0, 1); machine_cd_out(3, 0x1f); machine_cd_out(0, 0); }
static void machine_cd_command(unsigned command, const uint8_t *params, unsigned count)
{
	machine_cd_out(0, 0);
	for (unsigned i = 0; i < count; i++) machine_cd_out(2, params[i]);
	machine_cd_out(1, command);
	assert(machine_cd_wait_irq(3) == 3);
	(void)machine_cd_in(1); machine_cd_ack();
}
static void machine_cd_dma(unsigned address, unsigned words)
{
	psxMemWrite32(&psxRegs, 0x1f8010b0, address);
	psxMemWrite32(&psxRegs, 0x1f8010b4, words);
	psxMemWrite32(&psxRegs, 0x1f8010b8, 0x11000100u);
	assert(psxRegs.interrupt & (1u << PSXINT_CDRDMA));
}
static void machine_cd_prepare(unsigned phase)
{
	machine_cd_command(1, NULL, 0); /* clear reset's sticky shell status */
	if (phase <= MACHINE_CD_RESPONSE) {
		machine_cd_out(1, 26); /* actual two-part GetID */
		assert(psxRegs.interrupt & (1u << PSXINT_CDR));
		if (phase == MACHINE_CD_HELD_ACK) {
			assert(machine_cd_wait_irq(3) == 3);
			/* The second response event expires while the first IRQ is held.
			 * Native cdrInterrupt consumes it; guest ACK must later re-arm it. */
			machine_wait_event(PSXINT_CDR);
		} else if (phase == MACHINE_CD_RESPONSE) {
			assert(machine_cd_wait_irq(3) == 3); (void)machine_cd_in(1); machine_cd_ack();
			unsigned irq = machine_cd_wait_irq(0); assert(irq == 2 || irq == 5);
			for (unsigned i = 0; i < 3; i++) (void)machine_cd_in(1); /* leave five unread bytes */
		}
	} else {
		const uint8_t mode[] = {0}, location[] = {0, 2, 0x16}; /* original ISO PVD at LBA 16 */
		machine_cd_command(14, mode, 1); machine_cd_command(2, location, 3); machine_cd_command(6, NULL, 0);
		assert(machine_cd_wait_irq(1) == 1); (void)machine_cd_in(1); machine_cd_ack();
		machine_cd_out(3, 0x80); /* actual data FIFO, 2048-byte mode */
		for (unsigned i = 0; i < 8; i++) (void)machine_cd_in(2);
		psxMemWrite32(&psxRegs, 0x1f8010f0, 0x8000);
		/* Acknowledge prior channel flags, then enable DMA3/master IRQ.
		 * Writing zero to flag bits would retain the captured old flags. */
		psxMemWrite32(&psxRegs, 0x1f8010f4, 0x7f880000);
		machine_cd_dma(0x16000, 64); /* copy 256 bytes; leave real completion pending */
		if (phase == MACHINE_CD_CANCELLED_DMA) psxMemWrite32(&psxRegs, 0x1f8010b8, 0);
	}
}
static struct machine_cd_result machine_cd_continue(unsigned phase)
{
	struct machine_cd_result r = {{0}, 0, 0, 0, 0};
	if (phase <= MACHINE_CD_HELD_ACK) {
		assert(machine_cd_wait_irq(3) == 3); r.bytes[0] = machine_cd_in(1); machine_cd_ack();
		r.irq = machine_cd_wait_irq(0); assert(r.irq == 2 || r.irq == 5);
		for (unsigned i = 0; i < 8; i++) r.bytes[i + 1] = machine_cd_in(1);
		machine_cd_ack();
	} else if (phase == MACHINE_CD_RESPONSE) {
		for (unsigned i = 0; i < 5; i++) r.bytes[i] = machine_cd_in(1);
		machine_cd_ack();
	} else {
		machine_wait_event(PSXINT_CDRDMA);
		if (phase == MACHINE_CD_DMA) {
			machine_cd_dma(0x16100, (2048u - 8u - 256u) / 4u);
			machine_wait_event(PSXINT_CDRDMA);
		}
		r.chcr = psxMemRead32(&psxRegs, 0x1f8010b8);
		r.dicr = psxMemRead32(&psxRegs, 0x1f8010f4);
		r.istat = psxMemRead32(&psxRegs, 0x1f801070);
		assert(!(r.chcr & 0x01000000u));
		assert(!!(r.dicr & (1u << 27)) == (phase == MACHINE_CD_DMA));
	}
	return r;
}
static unsigned deny_machine_cd_read(void *ctx, uint32_t lba, uint32_t n, void *dst)
{ unsigned *hits = ctx; (void)lba; (void)n; (void)dst; (*hits)++; return 0; }
static void machine_cd_context_test(const struct snapshot_call *c, const uint8_t *source, size_t bytes,
	uint8_t *bad, unsigned phase)
{
	unsigned cpu = snapshot_word(source + 116), cd = snapshot_word(source + 112 + 8 * 16 + 4);
	unsigned engine = cd + sizeof(PcsxNativeCdState) + PS1_DISC_SECTOR_BYTES + sizeof(PcsxNativeCdControllerHeader);
	unsigned cd_bytes = snapshot_word(source + 112 + 8 * 16 + 8);
	PcsxNativeCdController controller;
	memcpy(&controller, source + engine, sizeof(controller));
	assert(!pcsx_pico_cd_snapshot_check(source + cd, cd_bytes));
	if (phase == MACHINE_CD_COMMAND || phase == MACHINE_CD_HELD_ACK) {
		assert(controller.CmdInProgress);
		memcpy(bad, source, bytes);
		uint32_t pending = snapshot_word(bad + cpu + offsetof(psxRegisters, interrupt));
		if (phase == MACHINE_CD_COMMAND) {
			assert(!controller.IrqStat && (pending & (1u << PSXINT_CDR)));
			put32(bad + cpu + offsetof(psxRegisters, interrupt), pending & ~(1u << PSXINT_CDR));
			repair_section(bad, 0);
		} else {
			assert(controller.IrqStat == 3 && !(pending & (1u << PSXINT_CDR)));
			bad[engine + offsetof(PcsxNativeCdController, IrqStat)] = 0; repair_section(bad, 8);
		}
		assert(!pcsx_pico_cpu_section_check(bad + cpu, snapshot_word(bad + 120)));
		assert(!pcsx_pico_cd_snapshot_check(bad + cd, cd_bytes));
		assert(pcsx_pico_snapshot_check(bad, bytes, &c->id) == PCSX_SNAPSHOT_FORMAT);
		reject_restore(c, bad, bytes, c->scratch, c->scratch_bytes, &c->id, PCSX_SNAPSHOT_FORMAT);
	}
	if (phase == MACHINE_CD_DMA || phase == MACHINE_CD_CANCELLED_DMA) {
		const uint32_t delays[] = {0, 25, 0x10000u * 24u + 24u};
		for (unsigned i = 0; i < sizeof(delays) / sizeof(delays[0]); i++) {
			memcpy(bad, source, bytes);
			unsigned at = cpu + offsetof(psxRegisters, intCycle[PSXINT_CDRDMA].cycle);
			uint32_t start = snapshot_word(bad + cpu + offsetof(psxRegisters, intCycle[PSXINT_CDRDMA].sCycle));
			put32(bad + at, delays[i]);
			put32(bad + cpu + offsetof(psxRegisters, event_cycles[PSXINT_CDRDMA]), start + delays[i]);
			put32(bad + cpu + offsetof(psxRegisters, next_interupt), snapshot_word(bad + cpu + offsetof(psxRegisters, cycle)));
			repair_section(bad, 0);
			assert(!pcsx_pico_cpu_section_check(bad + cpu, snapshot_word(bad + 120)));
			assert(!pcsx_pico_cd_snapshot_check(bad + cd, cd_bytes));
			assert(pcsx_pico_snapshot_check(bad, bytes, &c->id) == PCSX_SNAPSHOT_FORMAT);
			reject_restore(c, bad, bytes, c->scratch, c->scratch_bytes, &c->id, PCSX_SNAPSHOT_FORMAT);
		}
	} else {
		/* Inactive completion clocks are inert native history, not deadlines. */
		memcpy(bad, source, bytes);
		assert(!(snapshot_word(bad + cpu + offsetof(psxRegisters, interrupt)) & (1u << PSXINT_CDRDMA)));
		put32(bad + cpu + offsetof(psxRegisters, intCycle[PSXINT_CDRDMA].cycle), UINT32_MAX);
		put32(bad + cpu + offsetof(psxRegisters, event_cycles[PSXINT_CDRDMA]), 0xdeadbeefu);
		repair_section(bad, 0); assert(!pcsx_pico_snapshot_check(bad, bytes, &c->id));
	}
}
static void snapshot_cd_machine_test(const struct snapshot_call *c, fat_vol *vol, unsigned pal, int selected)
{
	uint8_t *source_raw = malloc(PCSX_SNAPSHOT_MIN_BYTES + 1), *source = source_raw ? source_raw + 1 : NULL;
	uint8_t *gold = malloc(PCSX_SNAPSHOT_MIN_BYTES), *replay = malloc(PCSX_SNAPSHOT_MIN_BYTES), *bad = malloc(PCSX_SNAPSHOT_MIN_BYTES);
	assert(source && gold && replay && bad);
	for (unsigned phase = MACHINE_CD_COMMAND; phase <= MACHINE_CD_CANCELLED_DMA; phase++) {
		assert(!pcsx_pico_snapshot_restore(c->record, c->result, c->scratch, c->scratch_bytes, &c->id));
		machine_cd_prepare(phase);
		size_t bytes = 0, n = 0;
		assert(!pcsx_pico_snapshot_capture(source, PCSX_SNAPSHOT_MIN_BYTES, c->scratch, c->scratch_bytes, &c->id, &bytes));
		assert(bytes == c->result); machine_cd_context_test(c, source, bytes, bad, phase);
		memset(&trace, 0, sizeof(trace)); pcsx_probe_frame_counts.updates = 0;
		struct machine_cd_result expected = machine_cd_continue(phase);
		assert(!pcsx_pico_snapshot_capture(gold, PCSX_SNAPSHOT_MIN_BYTES, c->scratch, c->scratch_bytes, &c->id, &n));
		struct output_trace outputs = trace; unsigned notices = pcsx_probe_frame_counts.updates;
		fat_read_fn rd = vol->rd; void *ctx = vol->ctx; unsigned hits = 0;
		vol->rd = deny_machine_cd_read; vol->ctx = &hits;
		assert(!pcsx_pico_snapshot_restore(source, bytes, c->scratch, c->scratch_bytes, &c->id));
		assert(!hits && !memcmp(&outputs, &trace, sizeof(trace)) && notices == pcsx_probe_frame_counts.updates);
		vol->rd = rd; vol->ctx = ctx;
		memset(&trace, 0, sizeof(trace)); pcsx_probe_frame_counts.updates = 0;
		struct machine_cd_result actual = machine_cd_continue(phase);
		assert(!pcsx_pico_snapshot_capture(replay, PCSX_SNAPSHOT_MIN_BYTES, c->scratch, c->scratch_bytes, &c->id, &n));
		assert(n == bytes && !memcmp(&expected, &actual, sizeof(expected)));
		compare_machine(gold, replay, n);
		assert(!memcmp(&outputs, &trace, sizeof(trace)) && notices == pcsx_probe_frame_counts.updates);
	}
	printf("PCSX whole-machine CD command/held-ACK/partial-response/partial-DMA/cancelled-DMA replay and CPU event preflight passed: PAL=%u media=%d\n", pal, selected);
	free(source_raw); free(gold); free(replay); free(bad);
}
enum { MACHINE_MDEC_DEFERRED, MACHINE_MDEC_PARTIAL, MACHINE_MDEC_COMPLETED, MACHINE_MDEC_CANCELLED };
#define MACHINE_MDEC_TABLE 0x18000u
#define MACHINE_MDEC_INPUT 0x1fffe8u /* six DC/end pairs, legal one-past-RAM end */
#define MACHINE_MDEC_DEST 0x1b0000u
#define MACHINE_MDEC_FUTURE 0x1a000u
static void machine_mdec_rle(unsigned address, int coloured)
{
	const int dc[6] = {coloured ? 128 : 0, coloured ? -128 : 0,
		coloured ? 0 : -256, 0, coloured ? 0 : 256, coloured ? 0 : 511};
	for (unsigned i = 0; i < 6; i++) {
		unsigned value = (unsigned)dc[i] & 0x3ffu;
		uint8_t *p = psxRegs.ptrs.psxM + address + i * 4;
		p[0] = (uint8_t)value; p[1] = (uint8_t)(value >> 8); p[2] = 0; p[3] = 0xfe;
	}
}
static void machine_mdec_dma(unsigned channel, unsigned address, unsigned words)
{
	unsigned reg = 0x1f801080u + channel * 16u;
	psxMemWrite32(&psxRegs, reg, address);
	psxMemWrite32(&psxRegs, reg + 4, 0x10000u | words);
	psxMemWrite32(&psxRegs, reg + 8, channel ? 0x01000200u : 0x01000201u);
}
static void machine_mdec_prepare(unsigned phase, unsigned rgb24)
{
	/* Guest mask via real MMIO: preserve device IRQ/DICR latching while the
	 * original self-loop runs, including output at physical RAM address zero. */
	psxMemWrite32(&psxRegs, 0x1f801074, 0);
	psxMemWrite32(&psxRegs, 0x1f801824, 0x80000000u);
	psxMemWrite32(&psxRegs, 0x1f8010f0, 0x88);
	psxMemWrite32(&psxRegs, 0x1f8010f4, 0x7f830000u);
	machine_mdec_rle(MACHINE_MDEC_INPUT, 0); machine_mdec_rle(MACHINE_MDEC_FUTURE, 1);
	memset(psxRegs.ptrs.psxM + MACHINE_MDEC_DEST - 16, 0xcc, 1600);
	memset(psxRegs.ptrs.psxM + MACHINE_MDEC_TABLE, 1, 128);
	psxMemWrite32(&psxRegs, 0x1f801820, 0x40000001u);
	machine_mdec_dma(0, MACHINE_MDEC_TABLE, 32);
	assert(psxRegs.interrupt & (1u << PSXINT_MDECINDMA));
	/* Native cached tables must survive; rebuilding from saved RAM is wrong. */
	memset(psxRegs.ptrs.psxM + MACHINE_MDEC_TABLE, 17, 128);
	if (phase != MACHINE_MDEC_DEFERRED) machine_wait_event(PSXINT_MDECINDMA);
	psxMemWrite32(&psxRegs, 0x1f801820, rgb24 ? 0x30000000u : 0x3a000000u);
	if (phase == MACHINE_MDEC_DEFERRED) {
		machine_mdec_dma(1, 0, rgb24 ? 192 : 128); /* zero is a genuine deferred address */
		assert(!(mdecRead1() & 0x20000000u) && !(psxRegs.interrupt & (1u << PSXINT_MDECOUTDMA)));
	} else {
		machine_mdec_dma(0, MACHINE_MDEC_INPUT, 6);
		machine_mdec_dma(1, MACHINE_MDEC_DEST, 1); /* four bytes, leave native partial buffer */
		assert(mdecRead1() & 0x20000000u);
		assert(psxRegs.interrupt & (1u << PSXINT_MDECOUTDMA));
		if (phase == MACHINE_MDEC_COMPLETED) machine_wait_event(PSXINT_MDECOUTDMA);
		if (phase == MACHINE_MDEC_CANCELLED) psxMemWrite32(&psxRegs, 0x1f801098, 0);
	}
}
static void machine_mdec_pixels(unsigned address, unsigned rgb24, int coloured)
{
	const unsigned shades24[] = {96, 128, 160, 192}, shades15[] = {12, 16, 20, 24};
	for (unsigned y = 0; y < 16; y++) for (unsigned x = 0; x < 16; x++) {
		unsigned index = y * 16 + x, quadrant = (y >= 8) * 2u + (x >= 8);
		if (rgb24) {
			assert(psxMu8(address + index * 3) == (coloured ? 150 : shades24[quadrant]));
			assert(psxMu8(address + index * 3 + 1) == (coloured ? 122 : shades24[quadrant]));
			assert(psxMu8(address + index * 3 + 2) == (coloured ? 100 : shades24[quadrant]));
		} else assert(psxMu16(address + index * 2) == (coloured ? 0xb1f3u : 0x8000u | (shades15[quadrant] * 0x421u)));
	}
}
static void machine_mdec_continue(unsigned phase, unsigned rgb24)
{
	unsigned bytes = rgb24 ? 768 : 512, destination = phase == MACHINE_MDEC_DEFERRED ? 0 : MACHINE_MDEC_DEST;
	if (phase == MACHINE_MDEC_DEFERRED) {
		machine_wait_event(PSXINT_MDECINDMA);
		machine_mdec_dma(0, MACHINE_MDEC_INPUT, 6); /* native input kicks stored output tuple */
		assert(psxRegs.interrupt & (1u << PSXINT_MDECOUTDMA));
		machine_wait_event(PSXINT_MDECOUTDMA);
	} else {
		if (phase != MACHINE_MDEC_COMPLETED) machine_wait_event(PSXINT_MDECOUTDMA);
		assert(mdecRead1() & 0x20000000u); /* completion must retain partially copied output */
		assert(!(psxMemRead32(&psxRegs, 0x1f801098) & 0x01000000u));
		machine_mdec_dma(1, MACHINE_MDEC_DEST + 4, (bytes - 4) / 4);
		machine_wait_event(PSXINT_MDECOUTDMA);
	}
	machine_mdec_pixels(destination, rgb24, 0);
	assert(!(mdecRead1() & 0x20000000u));
	/* A later different stream must use the restored quantization tables,
	 * not only a saved pixel buffer. Destination guards and native IRQs survive. */
	machine_mdec_dma(0, MACHINE_MDEC_FUTURE, 6);
	machine_mdec_dma(1, MACHINE_MDEC_DEST + 800, bytes / 4);
	machine_wait_event(PSXINT_MDECOUTDMA);
	machine_mdec_pixels(MACHINE_MDEC_DEST + 800, rgb24, 1);
	for (unsigned i = 0; i < 16; i++) {
		assert(psxMu8(MACHINE_MDEC_DEST - 16 + i) == 0xcc);
		assert(psxMu8(MACHINE_MDEC_DEST + 800 + bytes + i) == 0xcc);
	}
	assert(!(mdecRead1() & 0x20000000u));
	assert(!(psxMemRead32(&psxRegs, 0x1f801088) & 0x01000000u));
	assert(!(psxMemRead32(&psxRegs, 0x1f801098) & 0x01000000u));
	assert((psxMemRead32(&psxRegs, 0x1f8010f4) & (3u << 24)) == (3u << 24));
	assert(psxMemRead32(&psxRegs, 0x1f801070) & 8u);
	machine_frame();
}
static void machine_mdec_context_test(const struct snapshot_call *c, const uint8_t *source,
	size_t bytes, uint8_t *bad, unsigned phase)
{
	unsigned cpu = snapshot_word(source + 116), mdec = snapshot_word(source + 112 + 6 * 16 + 4);
	unsigned mdec_bytes = snapshot_word(source + 112 + 6 * 16 + 8);
	PcsxNativeMdecState s; memcpy(&s, source + mdec, sizeof(s));
	assert(!pcsx_pico_mdec_snapshot_check(source + mdec, mdec_bytes));
	assert(s.rl_end == (phase == MACHINE_MDEC_DEFERRED ? 0x100000u : 0x200000u));
	assert(s.block_pos == (phase == MACHINE_MDEC_DEFERRED ? 0 : 4));
	unsigned event = phase == MACHINE_MDEC_DEFERRED ? PSXINT_MDECINDMA : PSXINT_MDECOUTDMA;
	const uint32_t input_bad[] = {0, 0x80001u}, output_bad[] = {0, 1024, 1039, 1024u + 0x80000u * 14u + 14u};
	const uint32_t *delays = phase == MACHINE_MDEC_DEFERRED ? input_bad : output_bad;
	unsigned count = phase == MACHINE_MDEC_DEFERRED ? 2 : phase == MACHINE_MDEC_PARTIAL ? 4 : 0;
	for (unsigned i = 0; i < count; i++) {
		memcpy(bad, source, bytes);
		uint32_t start = snapshot_word(bad + cpu + offsetof(psxRegisters, intCycle[0].sCycle) + event * sizeof(psxRegs.intCycle[0]));
		put32(bad + cpu + offsetof(psxRegisters, intCycle[0].cycle) + event * sizeof(psxRegs.intCycle[0]), delays[i]);
		put32(bad + cpu + offsetof(psxRegisters, event_cycles) + event * 4u, start + delays[i]);
		put32(bad + cpu + offsetof(psxRegisters, next_interupt), snapshot_word(bad + cpu + offsetof(psxRegisters, cycle)));
		repair_section(bad, 0);
		assert(!pcsx_pico_cpu_section_check(bad + cpu, snapshot_word(bad + 120)));
		assert(!pcsx_pico_mdec_snapshot_check(bad + mdec, mdec_bytes));
		assert(pcsx_pico_snapshot_check(bad, bytes, &c->id) == PCSX_SNAPSHOT_FORMAT);
		reject_restore(c, bad, bytes, c->scratch, c->scratch_bytes, &c->id, PCSX_SNAPSHOT_FORMAT);
	}
	if (phase == MACHINE_MDEC_DEFERRED) {
		assert(s.pending.chcr == 0x01000200u && !s.pending.adr && !(s.reg1 & 0x20000000u));
		/* Independently typed CPU and decoder bytes cannot add an output
		 * completion to a decoder still waiting for its first input. */
		memcpy(bad, source, bytes);
		uint32_t cycle = snapshot_word(bad + cpu + offsetof(psxRegisters, cycle));
		put32(bad + cpu + offsetof(psxRegisters, interrupt), snapshot_word(bad + cpu + offsetof(psxRegisters, interrupt)) | (1u << PSXINT_MDECOUTDMA));
		put32(bad + cpu + offsetof(psxRegisters, intCycle[PSXINT_MDECOUTDMA].sCycle), cycle);
		put32(bad + cpu + offsetof(psxRegisters, intCycle[PSXINT_MDECOUTDMA].cycle), 1038);
		put32(bad + cpu + offsetof(psxRegisters, event_cycles[PSXINT_MDECOUTDMA]), cycle + 1038);
		put32(bad + cpu + offsetof(psxRegisters, next_interupt), cycle);
		repair_section(bad, 0);
		assert(!pcsx_pico_cpu_section_check(bad + cpu, snapshot_word(bad + 120)));
		assert(!pcsx_pico_mdec_snapshot_check(bad + mdec, mdec_bytes));
		assert(pcsx_pico_snapshot_check(bad, bytes, &c->id) == PCSX_SNAPSHOT_FORMAT);
		reject_restore(c, bad, bytes, c->scratch, c->scratch_bytes, &c->id, PCSX_SNAPSHOT_FORMAT);
	} else {
		/* Boundary clocks are pure bounded context checks, not mutations or
		 * deadlines reconstructed from the different live CPU/CHCR. */
		assert(!pcsx_pico_mdec_snapshot_context_check(source + mdec, mdec_bytes,
			(1u << PSXINT_MDECINDMA) | (1u << PSXINT_MDECOUTDMA), 1, 1038));
		assert(!pcsx_pico_mdec_snapshot_context_check(source + mdec, mdec_bytes,
			(1u << PSXINT_MDECINDMA) | (1u << PSXINT_MDECOUTDMA), 0x80000u, 1024u + 0x80000u * 14u));
	}
	if (phase == MACHINE_MDEC_COMPLETED) {
		memcpy(bad, source, bytes);
		const unsigned events[] = {PSXINT_MDECOUTDMA, PSXINT_MDECINDMA};
		for (unsigned i = 0; i < sizeof(events) / sizeof(events[0]); i++) {
			unsigned event_index = events[i];
			assert(!(snapshot_word(bad + cpu + offsetof(psxRegisters, interrupt)) & (1u << event_index)));
			put32(bad + cpu + offsetof(psxRegisters, intCycle[0].cycle) + event_index * sizeof(psxRegs.intCycle[0]), UINT32_MAX);
			put32(bad + cpu + offsetof(psxRegisters, event_cycles) + event_index * 4u, 0xdeadbeefu);
		}
		repair_section(bad, 0); assert(!pcsx_pico_snapshot_check(bad, bytes, &c->id));
	}
}
static void snapshot_mdec_machine_test(const struct snapshot_call *c, fat_vol *vol, unsigned pal, int selected)
{
	uint8_t *source_raw = malloc(PCSX_SNAPSHOT_MIN_BYTES + 1), *source = source_raw ? source_raw + 1 : NULL;
	uint8_t *gold = malloc(PCSX_SNAPSHOT_MIN_BYTES), *replay = malloc(PCSX_SNAPSHOT_MIN_BYTES), *bad = malloc(PCSX_SNAPSHOT_MIN_BYTES);
	unsigned rgb24 = selected == 7;
	assert(source && gold && replay && bad);
	assert(pcsx_pico_mdec_snapshot_context_check(NULL, 0, 0, 0, 0) == PCSX_MDEC_ARGUMENT);
	for (unsigned phase = MACHINE_MDEC_DEFERRED; phase <= MACHINE_MDEC_CANCELLED; phase++) {
		assert(!pcsx_pico_snapshot_restore(c->record, c->result, c->scratch, c->scratch_bytes, &c->id));
		machine_mdec_prepare(phase, rgb24);
		size_t bytes = 0, n = 0;
		assert(!pcsx_pico_snapshot_capture(source, PCSX_SNAPSHOT_MIN_BYTES, c->scratch, c->scratch_bytes, &c->id, &bytes));
		assert(bytes == c->result); machine_mdec_context_test(c, source, bytes, bad, phase);
		memset(&trace, 0, sizeof(trace)); pcsx_probe_frame_counts.updates = 0;
		machine_mdec_continue(phase, rgb24);
		assert(!pcsx_pico_snapshot_capture(gold, PCSX_SNAPSHOT_MIN_BYTES, c->scratch, c->scratch_bytes, &c->id, &n));
		struct output_trace outputs = trace; unsigned notices = pcsx_probe_frame_counts.updates;
		assert(outputs.video && outputs.audio && outputs.nonzero && outputs.lit && notices);
		/* Make the live decoder a different format, quantizer and partial
		 * stream. Restoring only the saved pixel buffer cannot pass the later
		 * coloured RLE decode; loading must reinstate the cached tables too. */
		psxMemWrite32(&psxRegs, 0x1f801824, 0x80000000u);
		psxMemWrite32(&psxRegs, 0x1f801820, 0x40000001u);
		machine_mdec_dma(0, MACHINE_MDEC_TABLE, 32); machine_wait_event(PSXINT_MDECINDMA);
		psxMemWrite32(&psxRegs, 0x1f801820, rgb24 ? 0x3a000000u : 0x30000000u);
		machine_mdec_dma(0, MACHINE_MDEC_FUTURE, 6); machine_mdec_dma(1, MACHINE_MDEC_DEST, 1);
		struct output_trace before = trace; unsigned before_notices = pcsx_probe_frame_counts.updates;
		fat_read_fn rd = vol->rd; void *ctx = vol->ctx; unsigned hits = 0;
		vol->rd = deny_machine_cd_read; vol->ctx = &hits;
		assert(!pcsx_pico_snapshot_restore(source, bytes, c->scratch, c->scratch_bytes, &c->id));
		assert(!hits && !memcmp(&before, &trace, sizeof(trace)) && before_notices == pcsx_probe_frame_counts.updates);
		vol->rd = rd; vol->ctx = ctx;
		memset(&trace, 0, sizeof(trace)); pcsx_probe_frame_counts.updates = 0;
		machine_mdec_continue(phase, rgb24);
		assert(!pcsx_pico_snapshot_capture(replay, PCSX_SNAPSHOT_MIN_BYTES, c->scratch, c->scratch_bytes, &c->id, &n));
		assert(n == bytes); compare_machine(gold, replay, n);
		assert(!memcmp(&outputs, &trace, sizeof(trace)) && notices == pcsx_probe_frame_counts.updates);
	}
	printf("PCSX whole-machine MDEC deferred/input-pending/partial/completed/cancelled DMA and quantizer/pixel/frame/PCM replay passed: PAL=%u media=%d RGB=%u\n", pal, selected, rgb24 ? 24 : 15);
	free(source_raw); free(gold); free(replay); free(bad);
}
enum { MACHINE_CARD_PENDING, MACHINE_CARD_IRQ_ACKED, MACHINE_CARD_COMMIT, MACHINE_CARD_BAD_CHECKSUM };
struct machine_card_reply { uint8_t bytes[68]; unsigned count; };
static void machine_card_select(unsigned slot)
{
	psxMemWrite16(&psxRegs, 0x1f80104a, 0);
	psxMemWrite16(&psxRegs, 0x1f801048, 0x000d);
	psxMemWrite16(&psxRegs, 0x1f80104e, slot ? 0x1234 : 0x88);
	psxMemWrite16(&psxRegs, 0x1f80104a, 0x1003u | (slot << 13));
	psxMemWrite32(&psxRegs, 0x1f801070, ~0x80u);
}
static void machine_card_send(uint8_t value)
{
	psxMemWrite16(&psxRegs, 0x1f80104a, psxMemRead16(&psxRegs, 0x1f80104a) | 0x10u);
	psxMemWrite32(&psxRegs, 0x1f801070, ~0x80u);
	psxMemWrite8(&psxRegs, 0x1f801040, value);
	assert(psxRegs.interrupt & (1u << PSXINT_SIO));
}
static uint8_t machine_card_receive(void)
{
	if (psxRegs.interrupt & (1u << PSXINT_SIO)) {
		machine_wait_event(PSXINT_SIO);
		assert(psxMemRead32(&psxRegs, 0x1f801070) & 0x80u);
	}
	return psxMemRead8(&psxRegs, 0x1f801040);
}
static uint8_t machine_card_exchange(uint8_t value)
{ machine_card_send(value); return machine_card_receive(); }
static void machine_card_tx(uint8_t tx[138], unsigned slot, int corrupt, unsigned seed)
{
	unsigned sector = 100 + slot;
	memset(tx, 0, 138); tx[0] = 0x81; tx[1] = 0x57;
	tx[4] = sector >> 8; tx[5] = sector; tx[134] = tx[4] ^ tx[5];
	for (unsigned i = 0; i < 128; i++) { tx[6 + i] = (uint8_t)(i * 19u + slot + seed); tx[134] ^= tx[6 + i]; }
	tx[134] ^= !!corrupt;
}
static void machine_card_clean(fat_vol *vol, uint8_t *image, uint64_t revisions[2])
{
	for (unsigned slot = 0; slot < 2; slot++) {
		assert(!pcsx_pico_card_copy(slot, image, PCSX_CARD_BYTES, &revisions[slot]));
		assert(!ps1_card_sd_write(vol, slot, image, PCSX_CARD_BYTES));
		assert(!pcsx_pico_card_ack(slot, revisions[slot]));
	}
	assert(!pcsx_pico_card_dirty());
}
static unsigned machine_card_prepare(unsigned phase, unsigned slot, const uint8_t tx[138])
{
	psxMemWrite32(&psxRegs, 0x1f801074, 0); /* guest mask; device IRQs still latch */
	machine_card_select(slot);
	unsigned last = phase <= MACHINE_CARD_IRQ_ACKED ? 70 : 137;
	for (unsigned i = 0; i < last; i++) (void)machine_card_exchange(tx[i]);
	machine_card_send(tx[last]); /* response and native event not consumed yet */
	if (phase == MACHINE_CARD_IRQ_ACKED) {
		machine_wait_event(PSXINT_SIO);
		assert(psxMemRead32(&psxRegs, 0x1f801070) & 0x80u);
		psxMemWrite32(&psxRegs, 0x1f801070, ~0x80u); /* I_STAT ACK leaves SIO's IRQ latch set */
		assert(psxMemRead16(&psxRegs, 0x1f801044) & 0x200u);
	}
	return last;
}
static struct machine_card_reply machine_card_continue(const uint8_t tx[138], unsigned last,
	unsigned slot, int corrupt, const uint8_t *original)
{
	struct machine_card_reply r = {{0}, 0};
	r.bytes[r.count++] = machine_card_receive();
	for (unsigned i = last + 1; i < 138; i++) r.bytes[r.count++] = machine_card_exchange(tx[i]);
	assert(r.count <= sizeof(r.bytes) && r.bytes[r.count - 1] == (corrupt ? 0x4e : 0x47));
	assert(!memcmp((slot ? Mcd2Data : Mcd1Data) + (100 + slot) * 128,
		corrupt ? original : tx + 6, 128));
	/* Future input and actual frame/PCM events must also continue after load. */
	machine_card_select(0); machine_card_send(1); machine_frame();
	return r;
}
static unsigned deny_machine_sd_write(void *ctx, uint32_t lba, uint32_t n, const void *src)
{ unsigned *hits = ctx; (void)lba; (void)n; (void)src; (*hits)++; return 0; }
static void reject_card_machine(const struct snapshot_call *c, const uint8_t *bad, size_t bytes, uint8_t *image)
{
	uint64_t revisions[2], after;
	uint32_t cards[2] = {crc32(0, (const Bytef *)Mcd1Data, PCSX_CARD_BYTES), crc32(0, (const Bytef *)Mcd2Data, PCSX_CARD_BYTES)};
	unsigned dirty = pcsx_pico_card_dirty();
	for (unsigned slot = 0; slot < 2; slot++) assert(!pcsx_pico_card_copy(slot, image, PCSX_CARD_BYTES, &revisions[slot]));
	reject_restore(c, bad, bytes, c->scratch, c->scratch_bytes, &c->id, PCSX_SNAPSHOT_FORMAT);
	assert(dirty == pcsx_pico_card_dirty());
	for (unsigned slot = 0; slot < 2; slot++) {
		assert(!pcsx_pico_card_copy(slot, image, PCSX_CARD_BYTES, &after));
		assert(after == revisions[slot] && crc32(0, image, PCSX_CARD_BYTES) == cards[slot]);
	}
}
static void machine_card_context_test(const struct snapshot_call *c, const uint8_t *source,
	size_t bytes, uint8_t *bad, uint8_t *image, unsigned phase)
{
	unsigned cpu = snapshot_word(source + 116), io = snapshot_word(source + 112 + 7 * 16 + 4);
	unsigned io_bytes = snapshot_word(source + 112 + 7 * 16 + 8);
	unsigned sio = io + sizeof(PcsxNativeIoState) + 2 * PCSX_CARD_BYTES;
	PcsxNativeSioState s; memcpy(&s, source + sio, sizeof(s));
	assert(s.mcdst == 5 && s.rdwr == 2 && s.parp == (phase <= MACHINE_CARD_IRQ_ACKED ? 64 : 131));
	assert(s.buf[131] == (phase == MACHINE_CARD_BAD_CHECKSUM ? 0x4e : 0x47));
	assert(!pcsx_pico_io_snapshot_check(source + io, io_bytes));
	if (phase == MACHINE_CARD_PENDING) {
		const uint32_t delays[] = {0, 534, 536, 1070};
		for (unsigned i = 0; i < sizeof(delays) / sizeof(delays[0]); i++) {
			memcpy(bad, source, bytes);
			uint32_t start = snapshot_word(bad + cpu + offsetof(psxRegisters, intCycle[PSXINT_SIO].sCycle));
			put32(bad + cpu + offsetof(psxRegisters, intCycle[PSXINT_SIO].cycle), delays[i]);
			put32(bad + cpu + offsetof(psxRegisters, event_cycles[PSXINT_SIO]), start + delays[i]);
			put32(bad + cpu + offsetof(psxRegisters, next_interupt), snapshot_word(bad + cpu + offsetof(psxRegisters, cycle)));
			repair_section(bad, 0);
			assert(!pcsx_pico_cpu_section_check(bad + cpu, snapshot_word(bad + 120)));
			assert(!pcsx_pico_io_snapshot_check(bad + io, io_bytes));
			assert(pcsx_pico_snapshot_check(bad, bytes, &c->id) == PCSX_SNAPSHOT_FORMAT);
			reject_card_machine(c, bad, bytes, image);
		}
		const unsigned offsets[] = {129, 130, 131, 131}, values[] = {0, 0, 0, 0x4e};
		for (unsigned i = 0; i < sizeof(offsets) / sizeof(offsets[0]); i++) {
			memcpy(bad, source, bytes); bad[sio + offsetof(PcsxNativeSioState, buf) + offsets[i]] = values[i];
			repair_section(bad, 7);
			assert(pcsx_pico_io_snapshot_check(bad + io, io_bytes) == PCSX_IO_FORMAT);
			reject_card_machine(c, bad, bytes, image);
		}
	} else if (phase == MACHINE_CARD_IRQ_ACKED) {
		assert(!(snapshot_word(source + cpu + offsetof(psxRegisters, interrupt)) & (1u << PSXINT_SIO)));
		assert(s.stat & 0x200u); /* native status/I_STAT ACK asymmetry is legitimate */
		memcpy(bad, source, bytes);
		put32(bad + cpu + offsetof(psxRegisters, intCycle[PSXINT_SIO].cycle), UINT32_MAX);
		put32(bad + cpu + offsetof(psxRegisters, event_cycles[PSXINT_SIO]), 0xdeadbeefu);
		repair_section(bad, 0); assert(!pcsx_pico_snapshot_check(bad, bytes, &c->id));
	}
}
static void snapshot_card_machine_test(const struct snapshot_call *c, fat_vol *vol, unsigned pal, int selected)
{
	uint8_t *source_raw = malloc(PCSX_SNAPSHOT_MIN_BYTES + 1), *source = source_raw ? source_raw + 1 : NULL;
	uint8_t *gold = malloc(PCSX_SNAPSHOT_MIN_BYTES), *replay = malloc(PCSX_SNAPSHOT_MIN_BYTES), *bad = malloc(PCSX_SNAPSHOT_MIN_BYTES);
	uint8_t *image = malloc(PCSX_CARD_BYTES), tx[138], changed[138];
	unsigned slot = selected == 7;
	assert(source && gold && replay && bad && image);
	assert(pcsx_pico_io_snapshot_event_check(NULL, 0, 0, 0) == PCSX_IO_ARGUMENT);
	for (unsigned phase = MACHINE_CARD_PENDING; phase <= MACHINE_CARD_BAD_CHECKSUM; phase++) {
		uint64_t saved[2], gold_revision, stale_revision, restored_revision, end_revision;
		int corrupt = phase == MACHINE_CARD_BAD_CHECKSUM;
		assert(!pcsx_pico_snapshot_restore(c->record, c->result, c->scratch, c->scratch_bytes, &c->id));
		machine_card_clean(vol, image, saved);
		machine_card_tx(tx, slot, corrupt, 7); unsigned last = machine_card_prepare(phase, slot, tx);
		assert(!pcsx_pico_card_dirty()); /* no card commit before the final status read */
		size_t bytes = 0, n = 0;
		assert(!pcsx_pico_snapshot_capture(source, PCSX_SNAPSHOT_MIN_BYTES, c->scratch, c->scratch_bytes, &c->id, &bytes));
		assert(bytes == c->result); machine_card_context_test(c, source, bytes, bad, image, phase);
		unsigned io = snapshot_word(source + 112 + 7 * 16 + 4);
		const uint8_t *original = source + io + sizeof(PcsxNativeIoState) + slot * PCSX_CARD_BYTES + (100 + slot) * 128;
		memset(&trace, 0, sizeof(trace)); pcsx_probe_frame_counts.updates = 0;
		struct machine_card_reply expected = machine_card_continue(tx, last, slot, corrupt, original);
		assert(pcsx_pico_card_dirty() == (corrupt ? 0 : 1u << slot));
		assert(!pcsx_pico_card_copy(slot, image, PCSX_CARD_BYTES, &gold_revision) && gold_revision == saved[slot] + !corrupt);
		assert(!pcsx_pico_snapshot_capture(gold, PCSX_SNAPSHOT_MIN_BYTES, c->scratch, c->scratch_bytes, &c->id, &n));
		struct output_trace outputs = trace; unsigned notices = pcsx_probe_frame_counts.updates;
		assert(outputs.video && outputs.audio && outputs.nonzero && outputs.lit && notices);
		/* Complete another real write, persist a copy, and hold its ACK until
		 * after load. That previously current revision must become stale. */
		machine_card_tx(changed, slot, 0, 0x65); machine_card_select(slot);
		for (unsigned i = 0; i < sizeof(changed); i++) (void)machine_card_exchange(changed[i]);
		assert(!pcsx_pico_card_copy(slot, image, PCSX_CARD_BYTES, &stale_revision) && stale_revision > gold_revision);
		assert(!ps1_card_sd_write(vol, slot, image, PCSX_CARD_BYTES));
		assert(!pcsx_pico_pad_set(0, 0xffff, 0));
		machine_card_select(slot ^ 1); machine_card_send(1); /* different shared serial/pad request */
		struct output_trace before = trace; unsigned before_notices = pcsx_probe_frame_counts.updates;
		fat_read_fn rd = vol->rd; fat_write_fn wr = vol->wr; void *ctx = vol->ctx; unsigned hits = 0;
		vol->rd = deny_machine_cd_read; vol->wr = deny_machine_sd_write; vol->ctx = &hits;
		assert(!pcsx_pico_snapshot_restore(source, bytes, c->scratch, c->scratch_bytes, &c->id));
		assert(!hits && !memcmp(&before, &trace, sizeof(trace)) && before_notices == pcsx_probe_frame_counts.updates);
		vol->rd = rd; vol->wr = wr; vol->ctx = ctx;
		assert(pcsx_pico_card_dirty() == 3);
		assert(pcsx_pico_card_ack(slot, saved[slot]) == PCSX_IO_DIRTY && pcsx_pico_card_ack(slot, stale_revision) == PCSX_IO_DIRTY);
		assert(pcsx_pico_card_ack(slot ^ 1, saved[slot ^ 1]) == PCSX_IO_DIRTY && pcsx_pico_card_dirty() == 3);
		assert(!pcsx_pico_card_copy(slot, image, PCSX_CARD_BYTES, &restored_revision) && restored_revision > stale_revision);
		memset(&trace, 0, sizeof(trace)); pcsx_probe_frame_counts.updates = 0;
		struct machine_card_reply actual = machine_card_continue(tx, last, slot, corrupt, original);
		assert(!pcsx_pico_card_copy(slot, image, PCSX_CARD_BYTES, &end_revision) && end_revision == restored_revision + !corrupt);
		assert(pcsx_pico_card_dirty() == 3 && !memcmp(&expected, &actual, sizeof(expected)));
		assert(!pcsx_pico_snapshot_capture(replay, PCSX_SNAPSHOT_MIN_BYTES, c->scratch, c->scratch_bytes, &c->id, &n));
		assert(n == bytes); compare_machine(gold, replay, n);
		assert(!memcmp(&outputs, &trace, sizeof(trace)) && notices == pcsx_probe_frame_counts.updates);
	}
	printf("PCSX whole-machine SIO partial/pending/IRQ-acked/final-status/checksum-rejected card write, stale-ACK and frame/PCM replay passed: PAL=%u media=%d slot=%u\n", pal, selected, slot + 1);
	free(source_raw); free(gold); free(replay); free(bad); free(image);
}
static void snapshot_restore_test(const struct snapshot_call *c, fat_vol *vol, unsigned pal, int selected)
{
	uint8_t *bad = malloc(c->result), *gold = malloc(PCSX_SNAPSHOT_MIN_BYTES), *replay = malloc(PCSX_SNAPSHOT_MIN_BYTES);
	assert(bad && gold && replay);
	struct pcsx_pico_snapshot_id wrong = c->id; wrong.media[0] ^= 1;
	reject_restore(c, c->record, c->result, c->scratch, c->scratch_bytes, &wrong, PCSX_SNAPSHOT_IDENTITY);
	reject_restore(c, c->record, c->result, c->scratch + 1, c->scratch_bytes, &c->id, PCSX_SNAPSHOT_ARGUMENT);
	reject_restore(c, c->record, c->result, c->record, c->scratch_bytes, &c->id, PCSX_SNAPSHOT_ARGUMENT);
	reject_restore(c, c->record, c->result, psxRegs.ptrs.psxM, c->scratch_bytes, &c->id, PCSX_SNAPSHOT_ARGUMENT);
	reject_restore(c, psxRegs.ptrs.psxM, c->result, c->scratch, c->scratch_bytes, &c->id, PCSX_SNAPSHOT_ARGUMENT);
	memcpy(bad, c->record, c->result); bad[c->result - 1] ^= 1;
	reject_restore(c, bad, c->result, c->scratch, c->scratch_bytes, &c->id, PCSX_SNAPSHOT_FORMAT);
	unsigned cpu = snapshot_word(c->record + 116), mem = snapshot_word(c->record + 132);
	/* A CRC-valid but foreign generated-ROM image cannot replace this live
	 * HLE binding. A different live ROM also rejects without changing it. */
	memcpy(bad, c->record, c->result); bad[mem + 0x220000 + 0x66000] ^= 0x80; repair_section(bad, 1);
	assert(!pcsx_pico_snapshot_check(bad, c->result, &c->id));
	reject_restore(c, bad, c->result, c->scratch, c->scratch_bytes, &c->id, PCSX_SNAPSHOT_IDENTITY);
	psxRegs.ptrs.psxR[0x66000] ^= 0x80;
	reject_restore(c, c->record, c->result, c->scratch, c->scratch_bytes, &c->id, PCSX_SNAPSHOT_IDENTITY);
	psxRegs.ptrs.psxR[0x66000] ^= 0x80;
	/* Independently typed Config/SIO fields with repaired checksums still
	 * cannot contradict the saved card mask or serial HW image. */
	memcpy(bad, c->record, c->result);
	bad[cpu + offsetof(psxRegisters, ptrs) + offsetof(PcsxConfig, Mcd1)] ^= 1; repair_section(bad, 0);
	reject_restore(c, bad, c->result, c->scratch, c->scratch_bytes, &c->id, PCSX_SNAPSHOT_FORMAT);
	memcpy(bad, c->record, c->result); bad[mem + 0x210000 + 0x1048] ^= 1; repair_section(bad, 1);
	reject_restore(c, bad, c->result, c->scratch, c->scratch_bytes, &c->id, PCSX_SNAPSHOT_FORMAT);
	unsigned cd = snapshot_word(c->record + 112 + 8 * 16 + 4);
	memcpy(bad, c->record, c->result); bad[cd + offsetof(PcsxNativeCdState, selection)] ^= 0x40; repair_section(bad, 8);
	assert(!pcsx_pico_snapshot_check(bad, c->result, &c->id));
	reject_restore(c, bad, c->result, c->scratch, c->scratch_bytes, &c->id, PCSX_SNAPSHOT_IDENTITY);
	assert(!pcsx_pico_io_close(1) && !pcsx_pico_io_open(NULL, NULL, PCSX_CARD_BYTES, 1));
	reject_restore(c, c->record, c->result, c->scratch, c->scratch_bytes, &c->id, PCSX_SNAPSHOT_ARGUMENT);
	assert(!pcsx_pico_io_close(1) && !pcsx_pico_io_open(NULL, NULL, PCSX_CARD_BYTES, 3));
	/* A partial GP0 image cannot be destroyed by a machine restore. */
	GPU_writeData(0xa0000000); GPU_writeData(0); GPU_writeData(0x00010001);
	reject_restore(c, c->record, c->result, c->scratch, c->scratch_bytes, &c->id, PCSX_SNAPSHOT_BUSY);
	GPU_writeStatus(0x01000000);
	struct output_trace before = trace; unsigned notices = pcsx_probe_frame_counts.updates;
	assert(!pcsx_pico_snapshot_restore(c->record, c->result, c->scratch, c->scratch_bytes, &c->id));
	assert(!memcmp(&before, &trace, sizeof(trace)) && notices == pcsx_probe_frame_counts.updates);
	size_t n = 0;
	assert(!pcsx_pico_snapshot_capture(replay, PCSX_SNAPSHOT_MIN_BYTES, c->scratch, c->scratch_bytes, &c->id, &n));
	assert(n == c->result); compare_machine(c->record, replay, n);
	memset(&trace, 0, sizeof(trace)); pcsx_probe_frame_counts.updates = 0;
	machine_frame();
	assert(!pcsx_pico_snapshot_capture(gold, PCSX_SNAPSHOT_MIN_BYTES, c->scratch, c->scratch_bytes, &c->id, &n));
	struct output_trace expected = trace; unsigned updates = pcsx_probe_frame_counts.updates;
	assert(expected.video && expected.audio && expected.samples && expected.nonzero && expected.lit && updates >= 1 && updates <= 2);
	assert(!pcsx_pico_snapshot_restore(c->record, c->result, c->scratch, c->scratch_bytes, &c->id));
	assert(!memcmp(&expected, &trace, sizeof(trace)) && pcsx_probe_frame_counts.updates == updates);
	memset(&trace, 0, sizeof(trace)); pcsx_probe_frame_counts.updates = 0;
	machine_frame();
	assert(!pcsx_pico_snapshot_capture(replay, PCSX_SNAPSHOT_MIN_BYTES, c->scratch, c->scratch_bytes, &c->id, &n));
	compare_machine(gold, replay, n);
	assert(!memcmp(&expected, &trace, sizeof(trace)) && pcsx_probe_frame_counts.updates == updates);
	snapshot_cd_machine_test(c, vol, pal, selected);
	snapshot_mdec_machine_test(c, vol, pal, selected);
	snapshot_card_machine_test(c, vol, pal, selected);
	/* Ordinary close must not detach any participant before rejecting a
	 * dirty card, active transaction, unparked CPU or foreign memory binding. */
	assert(!pcsx_pico_snapshot_capture(bad, PCSX_SNAPSHOT_MIN_BYTES, c->scratch, c->scratch_bytes, &c->id, &n));
	assert(pcsx_pico_machine_close(2) == PCSX_MACHINE_ARGUMENT);
	assert(pcsx_pico_machine_close(0) == PCSX_MACHINE_DIRTY);
	psxRegs.stop = 0; assert(pcsx_pico_machine_close(1) == PCSX_MACHINE_BUSY); psxRegs.stop = 1;
	psxRegs.cpuInRecursion = 1; assert(pcsx_pico_machine_close(1) == PCSX_MACHINE_BUSY); psxRegs.cpuInRecursion = 0;
	R3000Acpu *cpu_binding = psxCpu; psxCpu = NULL;
	assert(pcsx_pico_machine_close(1) == PCSX_MACHINE_ARGUMENT); psxCpu = cpu_binding;
	void *token = NULL;
	assert(!pcsx_pico_state_begin(bad, n, PCSX_STATE_READ, &token));
	assert(pcsx_pico_machine_close(1) == PCSX_MACHINE_BUSY && pcsx_pico_state_live());
	assert(!pcsx_pico_state_abort(token));
	assert(!pcsx_pico_snapshot_capture(replay, PCSX_SNAPSHOT_MIN_BYTES, c->scratch, c->scratch_bytes, &c->id, &n));
	assert(n == c->result && !memcmp(bad, replay, n));
	psxRegisters legacy_cpu = psxRegs;
	psxShutdown(); legacy_cpu.stop = PCSX_RUNTIME_STOP;
	assert(pcsx_pico_runtime_error() == PCSX_RUNTIME_LIFECYCLE && !memcmp(&legacy_cpu, &psxRegs, sizeof(legacy_cpu)));
	assert(pcsx_pico_memory_bound() && pcsx_pico_card_dirty() == 3 && pcsx_pico_cd_live() &&
		pcsx_pico_gpu_state() == PCSX_GPU_OPEN && pcsx_pico_spu_state() == PCSX_SPU_OPEN && pcsx_pico_bios_state() == PCSX_BIOS_READY);
	pcsx_probe_allow_frames(1); assert(!pcsx_pico_runtime_error() && psxRegs.stop == PCSX_RUNTIME_STOP);
	psxRegs.stop = 1; /* remain parked after the explicit runtime rebind */
	assert(!pcsx_pico_snapshot_capture(replay, PCSX_SNAPSHOT_MIN_BYTES, c->scratch, c->scratch_bytes, &c->id, &n));
	assert(!memcmp(bad, replay, n));
	printf("PCSX owned machine close admission and dirty legacy-shutdown fault preserve all nine sections: PAL=%u media=%d\n", pal, selected);
	/* A failure after RAM/CPU installation cannot return a mixed live machine. */
	void *arena = psxRegs.ptrs.psxM;
	pcsx_probe_gpu_restore_fail_once();
	assert(pcsx_pico_snapshot_restore(c->record, c->result, c->scratch, c->scratch_bytes, &c->id) == PCSX_SNAPSHOT_COLD);
	assert(!psxCpu && !pcsx_pico_runtime_live() && !pcsx_pico_cd_live() && !pcsx_pico_io_live() &&
		pcsx_pico_gpu_state() == PCSX_GPU_CLOSED && pcsx_pico_spu_state() == PCSX_SPU_CLOSED &&
		pcsx_pico_bios_state() == PCSX_BIOS_CLOSED && pcsx_pico_memory_state() == PCSX_MEMORY_CLOSED);
	assert(!pcsx_pico_memory_open(arena, pcsx_pico_memory_bytes()));
	printf("PCSX trusted same-selection nine-section machine restore/exact frame/PCM replay/preflight/cold-failure passed: PAL=%u media=%d\n", pal, selected);
	free(bad); free(gold); free(replay);
}
static void snapshot_capture_test(fat_vol *vol, unsigned pal, int selected)
{
	struct snapshot_call c = {0};
	size_t cap = PCSX_SNAPSHOT_MIN_BYTES, sb = pcsx_pico_snapshot_scratch_bytes();
	uint8_t *raw = malloc(cap + 32), *work = malloc(sb + 192); assert(raw && work);
	c.record = raw + 16; c.scratch = (uint8_t *)(((uintptr_t)work + 127u) & ~(uintptr_t)63u); c.scratch_bytes = sb;
	for (unsigned i = 0; i < 32; i++) { c.id.build[i] = (uint8_t)(i + 1); c.id.media[i] = (uint8_t)(i + 33); }
	memset(raw, 0xcc, cap + 32); memset(c.scratch - 64, 0xcc, sb + 128);
	c.result = 123; psxRegisters before = psxRegs;
	assert(pcsx_pico_snapshot_capture(c.record, cap - 1, c.scratch, sb, &c.id, &c.result) == PCSX_SNAPSHOT_ARGUMENT);
	assert(pcsx_pico_snapshot_capture(c.record, cap, c.scratch + 1, sb, &c.id, &c.result) == PCSX_SNAPSHOT_ARGUMENT);
	assert(pcsx_pico_snapshot_capture(c.record, cap, c.record, sb, &c.id, &c.result) == PCSX_SNAPSHOT_ARGUMENT);
	assert(!pcsx_pico_io_live());
	psxRegs.cpuInRecursion = 1;
	assert(pcsx_pico_snapshot_capture(c.record, cap, c.scratch, sb, &c.id, &c.result) == PCSX_SNAPSHOT_BUSY);
	assert(c.result == 123 && c.record[0] == 0xcc && !pcsx_pico_state_live());
	psxRegs.cpuInRecursion = 0;
	assert(pcsx_pico_snapshot_capture(c.record, cap, c.scratch, sb, &c.id, &c.result) == PCSX_SNAPSHOT_ARGUMENT);
	assert(c.result == 123 && !memcmp(&before, &psxRegs, sizeof(before)) && c.record[0] == 0xcc);
	assert(!pcsx_pico_runtime_close() && !pcsx_pico_runtime_open(snapshot_frame, NULL, &c));
	EmuUpdate(); assert(!pcsx_pico_runtime_error() && !pcsx_pico_state_live());
	assert(!pcsx_pico_runtime_close()); pcsx_probe_allow_frames(1);
	uint32_t rom_crc = crc32(0, psxRegs.ptrs.psxR, 0x80000);
	unsigned old_stop = psxRegs.stop; psxRegs.stop = 1; /* the menu worker parks the CPU */
	assert(!pcsx_pico_io_open(NULL, NULL, PCSX_CARD_BYTES, 3));
	assert(!pcsx_pico_pad_set(0, 0x4018, 1));
	psxMemWrite16(&psxRegs, 0x1f80104a, 0x1003);
	psxMemWrite8(&psxRegs, 0x1f801040, 1); /* pending serial IRQ and partial poll */
	assert(psxRegs.interrupt & (1u << PSXINT_SIO));
	psxMemWrite32(&psxRegs, 0x1f801814, 0x03000000);
	psxMemWrite32(&psxRegs, 0x1f801810, 0x0200ff00); /* original green VRAM fill */
	psxMemWrite32(&psxRegs, 0x1f801810, 0);
	psxMemWrite32(&psxRegs, 0x1f801810, (240u << 16) | 256u);
	(void)psxMemRead32(&psxRegs, 0x1f801814); /* finish native buffered commands */
	psxMemWrite16(&psxRegs, 0x1f801d80, 0x3fff); psxMemWrite16(&psxRegs, 0x1f801d82, 0x3fff);
	psxMemWrite16(&psxRegs, 0x1f801db0, 0x7fff); psxMemWrite16(&psxRegs, 0x1f801db2, 0x7fff);
	psxMemWrite16(&psxRegs, 0x1f801daa, 0xc001);
	SPU_setCDvol(128, 0, 0, 128, psxRegs.cycle);
	/* Original caller-owned PCM, not a disc/BIOS asset: the coordinated path
	 * must retain both real queued audio sources and XA interpolation history. */
	xa_decode_t *xa = calloc(1, sizeof(*xa)); assert(xa);
	xa->freq = 18900; xa->nbits = 4; xa->stereo = 1; xa->nsamples = 373;
	for (unsigned i = 0; i < 746; i++) xa->pcm[i] = (int16_t)((i * 331) % 12001 - 6000);
	SPU_playADPCMchannel(xa, psxRegs.cycle, 1);
	assert(!SPU_playCDDAchannel(xa->pcm, 746 * 2, psxRegs.cycle, 0));
	free(xa); /* both synchronous feeders have finished with caller storage */
	assert(!pcsx_pico_snapshot_capture(c.record, cap, c.scratch, sb, &c.id, &c.result));
	unsigned cpu_at = snapshot_word(c.record + 112 + 4);
	assert(!memcmp(c.record + cpu_at, &psxRegs, offsetof(psxRegisters, ptrs)));
	assert(psxRegs.stop == 1);
	pcsx_probe_cpu_snapshot_test(c.record + cpu_at, pcsx_pico_cpu_snapshot_bytes());
	psxRegs.stop = old_stop;
	assert(c.result > 0x400000u && c.result < cap && !pcsx_pico_state_live());
	assert(!pcsx_pico_snapshot_check(c.record, c.result, &c.id));
	snapshot_joint_test(&c);
	assert(snapshot_word(c.record + 4) == 10);
	put32(c.record + 4, 9); put32(c.record + 24, 0); put32(c.record + 24, crc32(0, c.record, 256));
	assert(pcsx_pico_snapshot_check(c.record, c.result, &c.id) == PCSX_SNAPSHOT_FORMAT);
	put32(c.record + 4, 10); put32(c.record + 24, 0); put32(c.record + 24, crc32(0, c.record, 256));
	/* Even independently valid CRCs cannot conceal a malformed cache tag. */
	unsigned cpu = snapshot_word(c.record + 112 + 4), cpu_bytes = snapshot_word(c.record + 112 + 8);
	/* Typed CPU/Config checks are part of the production container, even
	 * when an attacker recomputes both framing CRCs for a malformed prefix. */
	const struct { size_t at; uint32_t value; unsigned bytes; } malformed_cpu[] = {
		{offsetof(psxRegisters, dloadSel), 2, 1},
		{offsetof(psxRegisters, dloadReg[0]), 255, 1},
		{offsetof(psxRegisters, branching), 2, 1},
		{offsetof(psxRegisters, cpuInRecursion), 1, 4},
		{offsetof(psxRegisters, CP0.n.Cause), 13u << 2, 4},
		{offsetof(psxRegisters, interrupt), 1u << PSXINT_COUNT, 4},
		{offsetof(psxRegisters, subCycleStep), 0, 4},
		{offsetof(psxRegisters, event_cycles[PSXINT_COUNT]), 1, 4},
		{offsetof(psxRegisters, ptrs) + offsetof(PcsxConfig, HLE), 0, 1},
		{offsetof(psxRegisters, ptrs) + offsetof(PcsxConfig, Cpu), CPU_DYNAREC, 1},
		{offsetof(psxRegisters, ptrs) + offsetof(PcsxConfig, cycle_multiplier), INT32_MAX, 4},
		{offsetof(psxRegisters, ptrs) + offsetof(PcsxConfig, hacks.fractional_Framerate), 2, 1},
	};
	psxRegisters live_cpu = psxRegs; PcsxConfig live_config = Config;
	for (unsigned i = 0; i < sizeof(malformed_cpu) / sizeof(malformed_cpu[0]); i++) {
		uint8_t *field = c.record + cpu + malformed_cpu[i].at, old[4], value[4];
		memcpy(old, field, malformed_cpu[i].bytes); put32(value, malformed_cpu[i].value);
		memcpy(field, value, malformed_cpu[i].bytes);
		put32(c.record + 112 + 12, crc32(0, c.record + cpu, cpu_bytes));
		put32(c.record + 24, 0); put32(c.record + 24, crc32(0, c.record, 256));
		assert(pcsx_pico_snapshot_check(c.record, c.result, &c.id) == PCSX_SNAPSHOT_FORMAT);
		assert(!memcmp(&live_cpu, &psxRegs, sizeof(live_cpu)) && !memcmp(&live_config, &Config, sizeof(Config)));
		memcpy(field, old, malformed_cpu[i].bytes);
	}
	put32(c.record + 112 + 12, crc32(0, c.record + cpu, cpu_bytes));
	put32(c.record + 24, 0); put32(c.record + 24, crc32(0, c.record, 256));
	assert(!pcsx_pico_snapshot_check(c.record, c.result, &c.id));
	uint8_t *cache = c.record + cpu + cpu_bytes - PCSX_CACHE_BYTES, old_tag[4];
	memcpy(old_tag, cache, sizeof(old_tag)); put32(cache, 0xa0000000u);
	put32(c.record + 112 + 12, crc32(0, c.record + cpu, cpu_bytes));
	put32(c.record + 24, 0); put32(c.record + 24, crc32(0, c.record, 256));
	assert(pcsx_pico_snapshot_check(c.record, c.result, &c.id) == PCSX_SNAPSHOT_FORMAT);
	memcpy(cache, old_tag, sizeof(old_tag));
	put32(c.record + 112 + 12, crc32(0, c.record + cpu, cpu_bytes));
	put32(c.record + 24, 0); put32(c.record + 24, crc32(0, c.record, 256));
	assert(!pcsx_pico_snapshot_check(c.record, c.result, &c.id));
	/* HLE private fields are checked independently of valid section CRCs. */
	uint8_t *hd = c.record + 112 + 5u * 16u;
	unsigned hle = snapshot_word(hd + 4), hle_bytes = snapshot_word(hd + 8);
	assert(hle_bytes == pcsx_pico_bios_snapshot_bytes());
	assert(!pcsx_pico_bios_snapshot_check(c.record + hle, hle_bytes));
	c.record[hle] ^= 1;
	put32(hd + 12, crc32(0, c.record + hle, hle_bytes));
	put32(c.record + 24, 0); put32(c.record + 24, crc32(0, c.record, 256));
	assert(pcsx_pico_snapshot_check(c.record, c.result, &c.id) == PCSX_SNAPSHOT_FORMAT);
	c.record[hle] ^= 1;
	put32(hd + 12, crc32(0, c.record + hle, hle_bytes));
	put32(c.record + 24, 0); put32(c.record + 24, crc32(0, c.record, 256));
	assert(!pcsx_pico_snapshot_check(c.record, c.result, &c.id));
	/* Typed GPU validation must also reject a corrupted unused register word
	 * when both section/header CRCs have deliberately been recomputed. */
	uint8_t *gd = c.record + 112 + 3u * 16u;
	unsigned graphics = snapshot_word(gd + 4), graphics_bytes = snapshot_word(gd + 8);
	assert(graphics_bytes == pcsx_pico_gpu_snapshot_bytes());
	assert(!pcsx_pico_gpu_snapshot_check(c.record + graphics, graphics_bytes));
	unsigned unused = graphics + offsetof(GPUFreeze_t, ulControl) + 20u * 4u;
	c.record[unused] = 1;
	put32(gd + 12, crc32(0, c.record + graphics, graphics_bytes));
	put32(c.record + 24, 0); put32(c.record + 24, crc32(0, c.record, 256));
	assert(pcsx_pico_snapshot_check(c.record, c.result, &c.id) == PCSX_SNAPSHOT_FORMAT);
	c.record[unused] = 0;
	put32(gd + 12, crc32(0, c.record + graphics, graphics_bytes));
	put32(c.record + 24, 0); put32(c.record + 24, crc32(0, c.record, 256));
	assert(!pcsx_pico_snapshot_check(c.record, c.result, &c.id));
	assert(crc32(0, psxRegs.ptrs.psxR, 0x80000) == rom_crc); /* HLE capture does not stage into ROM */
	/* Typed SPU inspection is bound to the saved CPU clock, not live globals,
	 * and a recomputed CRC cannot make an unknown plugin descriptor valid. */
	uint8_t *sd = c.record + 112 + 4u * 16u;
	unsigned sound = snapshot_word(sd + 4), sound_bytes = snapshot_word(sd + 8);
	uint32_t saved_cycle; memcpy(&saved_cycle, c.record + cpu_at + offsetof(psxRegisters, cycle), sizeof(saved_cycle));
	assert(sound_bytes == pcsx_pico_spu_snapshot_bytes());
	assert(!pcsx_pico_spu_snapshot_check(c.record + sound, sound_bytes, saved_cycle));
	unsigned audio = sound + sound_bytes - 20u - (PCSX_SPU_XA_FRAMES + PCSX_SPU_CDDA_FRAMES) * 4u - sizeof(struct pcsx_spu_audio_state);
	struct pcsx_spu_audio_state a; memcpy(&a, c.record + audio, sizeof(a));
	assert(a.tag == PCSX_SPU_AUDIO_TAG && a.xa_play != a.xa_feed && a.cdda_play != a.cdda_feed);
	/* Recomputed framing checksums cannot conceal a malformed FIFO cursor. */
	put32(c.record + audio + offsetof(struct pcsx_spu_audio_state, xa_feed), PCSX_SPU_XA_FRAMES);
	put32(sd + 12, crc32(0, c.record + sound, sound_bytes));
	put32(c.record + 24, 0); put32(c.record + 24, crc32(0, c.record, 256));
	assert(pcsx_pico_snapshot_check(c.record, c.result, &c.id) == PCSX_SNAPSHOT_FORMAT);
	memcpy(c.record + audio, &a, sizeof(a));
	put32(sd + 12, crc32(0, c.record + sound, sound_bytes));
	put32(c.record + 24, 0); put32(c.record + 24, crc32(0, c.record, 256));
	c.record[sound] ^= 1;
	put32(sd + 12, crc32(0, c.record + sound, sound_bytes));
	put32(c.record + 24, 0); put32(c.record + 24, crc32(0, c.record, 256));
	assert(pcsx_pico_snapshot_check(c.record, c.result, &c.id) == PCSX_SNAPSHOT_FORMAT);
	c.record[sound] ^= 1;
	put32(sd + 12, crc32(0, c.record + sound, sound_bytes));
	put32(c.record + 24, 0); put32(c.record + 24, crc32(0, c.record, 256));
	assert(!pcsx_pico_snapshot_check(c.record, c.result, &c.id));
	unsigned memory = snapshot_word(c.record + 112 + 16 + 4);
	/* Bounded native MDEC fields are checked even if framing CRCs are valid. */
	uint8_t *md = c.record + 112 + 6u * 16u;
	unsigned decoder = snapshot_word(md + 4), decoder_bytes = snapshot_word(md + 8);
	assert(decoder_bytes == pcsx_pico_mdec_snapshot_bytes());
	assert(!pcsx_pico_mdec_snapshot_check(c.record + decoder, decoder_bytes));
	unsigned end_at = decoder + offsetof(PcsxNativeMdecState, rl_end);
	u32 old_end; memcpy(&old_end, c.record + end_at, sizeof(old_end)); put32(c.record + end_at, 0x200002);
	put32(md + 12, crc32(0, c.record + decoder, decoder_bytes));
	put32(c.record + 24, 0); put32(c.record + 24, crc32(0, c.record, 256));
	assert(pcsx_pico_snapshot_check(c.record, c.result, &c.id) == PCSX_SNAPSHOT_FORMAT);
	memcpy(c.record + end_at, &old_end, sizeof(old_end));
	put32(md + 12, crc32(0, c.record + decoder, decoder_bytes));
	put32(c.record + 24, 0); put32(c.record + 24, crc32(0, c.record, 256));
	assert(!pcsx_pico_snapshot_check(c.record, c.result, &c.id));
	/* Correct framing CRCs cannot hide an invalid native IO connection bit. */
	uint8_t *iod = c.record + 112 + 7 * 16;
	unsigned io_at = snapshot_word(iod + 4), io_bytes = snapshot_word(iod + 8);
	assert(io_bytes == pcsx_pico_io_snapshot_bytes());
	uint8_t *connection = c.record + io_at + offsetof(PcsxNativeIoState, meta) + 7 * 4;
	u32 saved_connection; memcpy(&saved_connection, connection, 4);
	put32(connection, 2);
	put32(iod + 12, crc32(0, c.record + io_at, io_bytes));
	put32(c.record + 24, 0); put32(c.record + 24, crc32(0, c.record, 256));
	assert(pcsx_pico_snapshot_check(c.record, c.result, &c.id) == PCSX_SNAPSHOT_FORMAT);
	memcpy(connection, &saved_connection, 4);
	put32(iod + 12, crc32(0, c.record + io_at, io_bytes));
	put32(c.record + 24, 0); put32(c.record + 24, crc32(0, c.record, 256));
	assert(!pcsx_pico_snapshot_check(c.record, c.result, &c.id));
	uint8_t *cdd = c.record + 112 + 8 * 16;
	unsigned cd_at = snapshot_word(cdd + 4), cd_bytes = snapshot_word(cdd + 8);
	assert(cd_bytes == pcsx_pico_cd_snapshot_bytes());
	uint8_t *cd_cache = c.record + cd_at + offsetof(PcsxNativeCdState, cached);
	u32 saved_cached; memcpy(&saved_cached, cd_cache, 4);
	put32(cd_cache, 2);
	put32(cdd + 12, crc32(0, c.record + cd_at, cd_bytes));
	put32(c.record + 24, 0); put32(c.record + 24, crc32(0, c.record, 256));
	assert(pcsx_pico_snapshot_check(c.record, c.result, &c.id) == PCSX_SNAPSHOT_FORMAT);
	memcpy(cd_cache, &saved_cached, 4);
	put32(cdd + 12, crc32(0, c.record + cd_at, cd_bytes));
	put32(c.record + 24, 0); put32(c.record + 24, crc32(0, c.record, 256));
	assert(!pcsx_pico_snapshot_check(c.record, c.result, &c.id));
	/* A valid CRC cannot conceal a malformed timer period, nor can a timer
	 * payload supply its own replacement CPU/frame/Config context. */
	uint8_t *td = c.record + 112 + 2 * 16;
	unsigned timer_at = snapshot_word(td + 4), timer_bytes = snapshot_word(td + 8);
	assert(timer_bytes == sizeof(PcsxNativeTimerState));
	uint8_t *period = c.record + timer_at + offsetof(PcsxNativeTimerState, counters) + offsetof(Rcnt, cycle);
	u32 saved_period; memcpy(&saved_period, period, 4);
	put32(period, 0);
	put32(td + 12, crc32(0, c.record + timer_at, timer_bytes));
	put32(c.record + 24, 0); put32(c.record + 24, crc32(0, c.record, 256));
	assert(pcsx_pico_snapshot_check(c.record, c.result, &c.id) == PCSX_SNAPSHOT_FORMAT);
	memcpy(period, &saved_period, 4);
	uint8_t *timer_frame = c.record + timer_at + offsetof(PcsxNativeTimerState, context) +
		offsetof(struct pcsx_pico_timing_context, frame);
	u32 saved_frame; memcpy(&saved_frame, timer_frame, 4); put32(timer_frame, saved_frame + 1);
	put32(td + 12, crc32(0, c.record + timer_at, timer_bytes));
	put32(c.record + 24, 0); put32(c.record + 24, crc32(0, c.record, 256));
	assert(pcsx_pico_snapshot_check(c.record, c.result, &c.id) == PCSX_SNAPSHOT_FORMAT);
	memcpy(timer_frame, &saved_frame, 4);
	put32(td + 12, crc32(0, c.record + timer_at, timer_bytes));
	put32(c.record + 24, 0); put32(c.record + 24, crc32(0, c.record, 256));
	assert(!pcsx_pico_snapshot_check(c.record, c.result, &c.id));
	assert(!memcmp(c.record + memory, psxRegs.ptrs.psxM, 0x210000));
	assert(!memcmp(c.record + memory + 0x210000, psxRegs.ptrs.psxH, 0x10000));
	assert(!memcmp(c.record + memory + 0x220000, psxRegs.ptrs.psxR, 0x80000));
	struct pcsx_pico_snapshot_id wrong = c.id; wrong.media[0] ^= 1;
	assert(pcsx_pico_snapshot_check(c.record, c.result, &wrong) == PCSX_SNAPSHOT_IDENTITY);
	wrong = c.id; wrong.build[0] ^= 1;
	assert(pcsx_pico_snapshot_check(c.record, c.result, &wrong) == PCSX_SNAPSHOT_IDENTITY);
	before = psxRegs;
	c.record[c.result - 1] ^= 1;
	assert(pcsx_pico_snapshot_check(c.record, c.result, &c.id) == PCSX_SNAPSHOT_FORMAT); c.record[c.result - 1] ^= 1;
	assert(pcsx_pico_snapshot_check(c.record, c.result - 1, &c.id) == PCSX_SNAPSHOT_FORMAT);
	c.record[112 + 16 + 4] ^= 1; put32(c.record + 24, 0); put32(c.record + 24, crc32(0, c.record, 256));
	assert(pcsx_pico_snapshot_check(c.record, c.result, &c.id) == PCSX_SNAPSHOT_FORMAT);
	c.record[112 + 16 + 4] ^= 1; put32(c.record + 24, 0); put32(c.record + 24, crc32(0, c.record, 256));
	assert(!pcsx_pico_snapshot_check(c.record, c.result, &c.id) && !memcmp(&before, &psxRegs, sizeof(before)));
	for (unsigned i = 0; i < 16; i++) assert(raw[i] == 0xcc && raw[cap + 16 + i] == 0xcc);
	for (unsigned i = 0; i < 64; i++) assert(c.scratch[-64 + (int)i] == 0xcc && c.scratch[sb + i] == 0xcc);
	snapshot_restore_test(&c, vol, pal, selected);
	assert(!pcsx_pico_io_close(1));
	printf("PCSX coordinated nine-section snapshot capture/identity/CRC/cache-tag/GPU/SPU/HLE/MDEC/IO/CD/timers/nonmutating inspection passed: PAL=%u media=%d bytes=%zu\n", pal, selected, c.result);
	free(work); free(raw);
}
static unsigned bootstrap_read(void *ctx, uint32_t lba, uint32_t n, void *dst)
{
	/* This outer reader also observes ordinary parked card persistence in
	 * the machine tests. Probe close only inside actual owned CD work. */
	if (pcsx_pico_cd_busy()) assert(pcsx_pico_machine_close(1) == PCSX_MACHINE_BUSY);
	struct bootstrap_reads *r = ctx;
	r->calls++; r->loading += pcsx_pico_cd_boot_status() == PCSX_CD_BOOT_LOADING;
	if (r->fail == 1) return 0;
	unsigned done = r->rd(r->ctx, lba, n, dst);
	/* Fail the original second text block after the first was loaded. Cooked
	 * inputs lack raw headers, so inject an SD failure rather than a bad mode. */
	if (r->fail == 2 && done == n) for (unsigned at = 0; at + sizeof(message) <= n * 512u; at++)
		if (!memcmp((const uint8_t *)dst + at, message, sizeof(message))) {
			assert(pcsx_pico_cd_boot_status() == PCSX_CD_BOOT_LOADING && psxMu32(LOAD) == 0x3c048001u);
			return 0;
		}
	return done;
}
static void bootstrap_machine(fat_vol *vol, uint8_t *raw, unsigned pal, unsigned variant, int selected)
{
	size_t hb = pcsx_pico_bios_bytes(), sb = pcsx_pico_spu_bytes(), gb = pcsx_pico_gpu_bytes();
	uint8_t *hraw = malloc(hb + 32), *sraw = malloc(sb + 32), *graw = malloc(gb + 128);
	assert(hraw && sraw && graw);
	void *scratch = (void *)(((uintptr_t)hraw + 31u) & ~(uintptr_t)15u);
	void *sound = (void *)(((uintptr_t)sraw + 31u) & ~(uintptr_t)15u);
	void *graphics = (void *)(((uintptr_t)graw + 127u) & ~(uintptr_t)63u);
	fat_file file;
	fixture(raw);
	if (variant == 1) memcpy(sector(raw, CNF), "NOPE", 4);
	if (variant == 2) raw[(EXE + 2) * PS1_DISC_SECTOR_BYTES + 15] = 0;
	if (variant == 4) sector(raw, EXE)[0] = 'X';
	persist(vol, raw, &file);
	if (selected) selected_fixture(vol, raw, selected >= 6 ? selected - 1u : selected == 5 ? 4 :
		selected >= 3 ? 3 : selected == 2 ? PS1_DISC_MODE1 : PS1_DISC_MODE2);
	const char *path = selected == 4 ? "/roms/ps1/CUE/BOOT.ISO" : selected_cue_path;
	assert(!pcsx_pico_bios_prepare(scratch, hb, pal, pal));
	assert(!pcsx_pico_spu_open(sound, sb, audio, NULL)); assert(!pcsx_pico_gpu_open(graphics, gb, video, NULL));
	assert(!(selected ? pcsx_pico_cd_open_path(vol, path) : pcsx_pico_cd_open(&file)));
	if (selected) {
		unsigned char td[3]; assert(!cdra_getTD(0, td) && td[0] == 0 && td[1] == 2 && td[2] == SECTORS + (selected == 9 ? 6u : selected >= 5 ? 4u : 0));
		struct CdrStat status; assert(!cdra_getStatus(&status) && status.mode1 == ((selected >= 2 && selected <= 4) || selected == 7 || selected == 9));
		if (selected >= 6) {
			const unsigned char at[] = {0, 2, SECTORS}; uint8_t pcm[PS1_DISC_SECTOR_BYTES];
			assert(!cdra_readCDDA(at, pcm)); for (unsigned i = 0; i < sizeof(pcm); i++) assert(!pcm[i]);
		}
		assert(pcsx_pico_cd_open_path(vol, path) == PCSX_CD_BUSY);
	}
	assert(pcsx_pico_cd_boot_begin() == PS1_ISO_ARGUMENT && pcsx_pico_cd_boot_status() == PCSX_CD_BOOT_IDLE);
	assert(!pcsx_pico_bios_boot_state()); Config.PsxAuto = 1;
	assert(!psxRegs.stop && !pcsx_pico_cd_boot_error());
	u32 reset_vector = SWAPu32(0xec000000u | hleop_bootstrap);
	assert(!memcmp(psxRegs.ptrs.psxR, &reset_vector, sizeof(reset_vector))); /* actual HLE init */
	/* Original trailer detects fall-through; the actual bootstrap opcode is unchanged. */
	put32(psxRegs.ptrs.psxR + 4, 0x3415deadu); put32(psxRegs.ptrs.psxR + 8, 0x1000ffffu);
	put32(psxRegs.ptrs.psxR + 12, 0);
	struct bootstrap_reads reads = {vol->rd, vol->ctx, 0, 0, 0}; vol->rd = bootstrap_read; vol->ctx = &reads;
	psxRegisters before = psxRegs;
	assert(LoadCdromMainExe("unsupported-dump") < 0 && !reads.calls && !memcmp(&before, &psxRegs, sizeof(before)));
	psxRegs.ptrs.psxR[0] ^= 1;
	assert(pcsx_pico_cd_boot_begin() == PS1_ISO_ARGUMENT && !reads.calls && pcsx_pico_cd_boot_status() == PCSX_CD_BOOT_IDLE);
	psxRegs.ptrs.psxR[0] ^= 1;
	if (variant != 5) {
		assert(!pcsx_pico_cd_boot_begin() && psxRegs.pc == PCSX_CD_BOOT_PC);
		assert(pcsx_pico_cd_boot_status() == PCSX_CD_BOOT_ARMED && !pcsx_pico_cd_boot_error());
		assert(pcsx_pico_cd_boot_begin() == PS1_ISO_ARGUMENT && !reads.calls);
		assert(LoadCdromMainExe("") < 0 && !reads.calls && pcsx_pico_cd_boot_status() == PCSX_CD_BOOT_ARMED);
	} else {
		assert(LoadCdromMainExe(NULL) < 0 && !reads.calls && pcsx_pico_cd_boot_status() == PCSX_CD_BOOT_IDLE);
		psxRegs.pc = PCSX_CD_BOOT_PC; /* executing without arming must also fail safely */
		psxCpu->Notify(R3000ACPU_NOTIFY_AFTER_LOAD, NULL);
	}
	memset(psxRegs.ptrs.psxM + LOAD, 0xcc, TEXT);
	u32 gp = psxRegs.GPR.n.gp, sp = psxRegs.GPR.n.sp;
	int cooked_input = (selected >= 3 && selected <= 4) || selected == 7 || selected == 9;
	reads.fail = variant == 3 ? 1 : variant == 2 && cooked_input ? 2 : 0; pcsx_probe_allow_frames(1);
	psxInt.ExecuteBlock(&psxRegs, EXEC_CALLER_OTHER); /* actual ROM HLE bootstrap trap */
	assert((variant == 5 ? !reads.calls : reads.loading) && psxRegs.GPR.r[21] != 0xdead);
	if (!variant) {
		assert(pcsx_pico_cd_boot_status() == PCSX_CD_BOOT_COMPLETE && !pcsx_pico_cd_boot_error());
		assert(!psxRegs.stop && psxRegs.pc == 0x80010000u && psxRegs.GPR.n.gp == 0x80018000u);
		assert(psxRegs.GPR.n.sp == 0x801f0000u && Config.PsxType == pal && Config.FractionalFramerate == (int)pal);
		assert(LoadCdromMainExe(NULL) < 0 && pcsx_pico_cd_boot_status() == PCSX_CD_BOOT_COMPLETE);
		memset(psxRegs.ptrs.psxM + 0x20000, 0xcc, 2048);
		psxRegs.ptrs.psxM[0x1ffffe] = 'A'; psxRegs.ptrs.psxM[0x1fffff] = 'B';
		for (unsigned i = 0; i < 1024 && psxRegs.GPR.r[17] != 0xbeef; i++)
			psxInt.ExecuteBlock(&psxRegs, EXEC_CALLER_OTHER);
		assert(psxRegs.GPR.r[17] == 0xbeef && psxMu32(LOAD + 0x900) == sizeof(message) - 1);
		assert(psxMu32(LOAD + 0x904) == 1 && psxMu32(LOAD + 0x908) == 0xccccccccu && psxMu32(LOAD + 0x90c) == 1);
		assert(!psxRegs.stop && psxRegs.GPR.r[21] != 0xdead);
		assert(!pcsx_pico_gpu_present());
		if (selected == 6 || selected == 7) snapshot_capture_test(vol, pal, selected);
	} else {
		const int errors[] = {0, PS1_ISO_UNSUPPORTED, PS1_ISO_FORMAT, PS1_ISO_IO, PS1_ISO_EXE, PS1_ISO_ARGUMENT};
		int error = variant == 2 && cooked_input ? PS1_ISO_IO : errors[variant];
		assert(pcsx_pico_cd_boot_status() == PCSX_CD_BOOT_FAILED && pcsx_pico_cd_boot_error() == error);
		assert(psxRegs.stop == PCSX_CD_BOOT_STOP && psxRegs.pc == PCSX_CD_BOOT_PC);
		assert(psxRegs.GPR.n.gp == gp && psxRegs.GPR.n.sp == sp);
		for (unsigned i = 0; i < TEXT; i++) assert(psxRegs.ptrs.psxM[LOAD + i] == (variant == 2 ? 0 : 0xcc));
		unsigned old_reads = reads.calls; u32 cycle = psxRegs.cycle;
		psxInt.Execute(&psxRegs); assert(psxRegs.cycle == cycle);
		/* ExecuteBlock itself ignores stop in the pinned interpreter. Repeated
		 * calls must still remain on the ROM trap with no I/O or partial code. */
		for (unsigned i = 0; i < 3; i++) {
			psxInt.ExecuteBlock(&psxRegs, EXEC_CALLER_OTHER);
			assert(psxRegs.pc == PCSX_CD_BOOT_PC && psxRegs.stop == PCSX_CD_BOOT_STOP);
			assert(psxRegs.GPR.r[21] != 0xdead && reads.calls == old_reads && pcsx_pico_cd_boot_error() == error);
		}
		assert(pcsx_pico_cd_boot_begin() == PS1_ISO_ARGUMENT && pcsx_pico_cd_load_boot() == PS1_ISO_ARGUMENT);
	}
	vol->rd = reads.rd; vol->ctx = reads.ctx;
	if (!variant && !selected) {
		void *arena = psxRegs.ptrs.psxM; size_t arena_bytes = pcsx_pico_memory_bytes();
		uint8_t *image = malloc(PCSX_CARD_BYTES); uint64_t revisions[2]; assert(image);
		psxRegs.stop = 1;
		assert(!pcsx_pico_io_open(NULL, NULL, PCSX_CARD_BYTES, 3));
		machine_card_clean(vol, image, revisions); free(image);
		struct output_trace before_close = trace; unsigned notices = pcsx_probe_frame_counts.updates;
		fat_read_fn rd = vol->rd; fat_write_fn wr = vol->wr; void *ctx = vol->ctx; unsigned hits = 0;
		vol->rd = deny_machine_cd_read; vol->wr = deny_machine_sd_write; vol->ctx = &hits;
		psxShutdown(); /* actual native entry, all devices and two persisted cards live */
		assert(!hits && !memcmp(&before_close, &trace, sizeof(trace)) && notices == pcsx_probe_frame_counts.updates);
		vol->rd = rd; vol->wr = wr; vol->ctx = ctx;
		assert(!psxCpu && !pcsx_pico_runtime_live() && !pcsx_pico_cd_live() && !pcsx_pico_io_live() &&
			pcsx_pico_memory_state() == PCSX_MEMORY_CLOSED && pcsx_pico_gpu_state() == PCSX_GPU_CLOSED &&
			pcsx_pico_spu_state() == PCSX_SPU_CLOSED && pcsx_pico_bios_state() == PCSX_BIOS_CLOSED && !pcsx_pico_runtime_error());
		for (size_t i = 0; i < arena_bytes; i++) assert(!((uint8_t *)arena)[i]);
		psxShutdown(); assert(!pcsx_pico_machine_close(0) && !pcsx_pico_runtime_error());
		assert(!pcsx_pico_memory_open(arena, arena_bytes));
		printf("PCSX production clean shutdown closed HLE/CD/cards/GPU/SPU/runtime, cleared owned arena and reopened: PAL=%u\n", pal);
	}
	assert(!pcsx_pico_cd_close() && pcsx_pico_cd_boot_status() == PCSX_CD_BOOT_IDLE && !pcsx_pico_cd_boot_error());
	if (variant) {
		assert(psxRegs.stop == PCSX_CD_BOOT_STOP);
		assert(!(selected ? pcsx_pico_cd_open_path(vol, path) : pcsx_pico_cd_open(&file)));
		assert(pcsx_pico_cd_boot_begin() == PS1_ISO_ARGUMENT); assert(!pcsx_pico_cd_close());
	}
	assert(!pcsx_pico_gpu_close()); assert(!pcsx_pico_spu_close()); assert(!pcsx_pico_bios_close());
	static const char *const kinds[] = {"raw-bin", "mode2-cue", "mode1-cue", "cooked-cue", "cooked-iso", "mixed-cue", "multifile-raw", "multifile-cooked", "stored-pregap", "virtual-pregap"};
	printf("PCSX real ROM HLE bootstrap/status/stop passed: PAL=%u failure=%u media=%s\n", pal, variant, kinds[selected]);
	free(hraw); free(sraw); free(graw);
}
void pcsx_probe_iso_test(fat_vol *vol)
{
	uint8_t *raw = malloc(RAW_BYTES), *ram = malloc(PS1_RAM_BYTES);
	assert(raw && ram);
	parser_tests(vol, raw, ram); machine(vol, raw, 0); machine(vol, raw, 1);
	identity_rejections(vol, raw);
	for (unsigned mode = PS1_DISC_MODE1; mode <= 3; mode++)
		for (unsigned region = 0; region < 4; region++) identity_machine(vol, raw, region, mode);
	media_tests(vol, raw);
	const unsigned variants[] = {5, 1, 2, 3, 4, 0};
	for (unsigned pal = 0; pal < 2; pal++) for (unsigned i = 0; i < sizeof(variants) / sizeof(variants[0]); i++)
		bootstrap_machine(vol, raw, pal, variants[i], 0); /* final cold success proves recovery */
	for (unsigned pal = 0; pal < 2; pal++) {
		bootstrap_machine(vol, raw, pal, 2, 1);
		bootstrap_machine(vol, raw, pal, 0, 1);
		bootstrap_machine(vol, raw, pal, 2, 2);
		bootstrap_machine(vol, raw, pal, 0, 2);
		bootstrap_machine(vol, raw, pal, 2, 3);
		bootstrap_machine(vol, raw, pal, 0, 3);
		bootstrap_machine(vol, raw, pal, 2, 4);
		bootstrap_machine(vol, raw, pal, 0, 4);
		bootstrap_machine(vol, raw, pal, 2, 5);
		bootstrap_machine(vol, raw, pal, 0, 5);
		bootstrap_machine(vol, raw, pal, 2, 6); bootstrap_machine(vol, raw, pal, 0, 6);
		bootstrap_machine(vol, raw, pal, 2, 7); bootstrap_machine(vol, raw, pal, 0, 7);
		bootstrap_machine(vol, raw, pal, 2, 8); bootstrap_machine(vol, raw, pal, 0, 8);
		bootstrap_machine(vol, raw, pal, 2, 9); bootstrap_machine(vol, raw, pal, 0, 9);
	}
	free(raw); free(ram);
}
