/* SPDX-License-Identifier: GPL-2.0-or-later
 * Original ISO tree, SYSTEM.CNF, raw sectors and MIPS program; no game/BIOS. */
#include "pcsx_cd.h"
#include "pcsx_bios.h"
#include "pcsx_gpu.h"
#include "pcsx_spu.h"
#include "r3000a.h"
#include "psxmem.h"
#include "psxinterpreter.h"
#include "../../emu/gba/fat_wr.h"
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
	memcpy(sector(raw, CNF), config, sizeof(config) - 1);
	p = sector(raw, EXE); memcpy(p, "PS-X EXE", 8);
	put32(p + 0x10, 0x80010000u); put32(p + 0x14, 0x80018000u);
	put32(p + 0x18, 0x80010000u); put32(p + 0x1c, TEXT);
	const uint32_t ops[] = {
		0x3c048001u, 0x34840800u, 0x2409001bu, 0x0c000028u, 0,
		0x3c088001u, 0xad020900u, 0x3411beefu, 0x1000ffffu, 0
	};
	p = sector(raw, EXE + 1);
	for (unsigned i = 0; i < sizeof(ops) / sizeof(ops[0]); i++) put32(p + i * 4, ops[i]);
	memset(sector(raw, EXE + 2), 0x6a, 2048);
	memcpy(sector(raw, EXE + 2), message, sizeof(message));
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
static void video(void *ctx, const struct pcsx_pico_frame *frame)
{ (void)ctx; (void)frame; assert(pcsx_pico_cd_load_boot() == PS1_ISO_ARGUMENT); }
static void audio(void *ctx, const int16_t *samples, unsigned frames)
{ (void)ctx; (void)samples; (void)frames; assert(pcsx_pico_cd_load_boot() == PS1_ISO_ARGUMENT); }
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
	u32 cycle = psxRegs.cycle, interrupts = psxRegs.interrupt;
	assert(!pcsx_pico_cd_load_boot());
	assert(Config.HLE && Config.PsxType == region && Config.FractionalFramerate == (int)region);
	assert(psxRegs.cycle == cycle && psxRegs.interrupt == interrupts);
	assert(psxRegs.pc == 0x80010000u && psxRegs.GPR.n.gp == 0x80018000u);
	assert(psxRegs.GPR.n.sp == 0x801f0000u && psxRegs.GPR.n.fp == psxRegs.GPR.n.sp);
	assert(psxRegs.GPR.n.t0 == psxRegs.GPR.n.sp && psxRegs.GPR.n.t3 == psxRegs.pc);
	assert(psxMu32(0xa0) >> 26 == 0x3b); /* actual HLE trampolines survived */
	for (unsigned i = 0; i < 64 && psxRegs.GPR.r[17] != 0xbeef; i++)
		psxInt.ExecuteBlock(&psxRegs, EXEC_CALLER_OTHER);
	assert(psxRegs.GPR.r[17] == 0xbeef && psxMu32(LOAD + 0x900) == sizeof(message) - 1);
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
	assert(!pcsx_pico_cd_close()); assert(!pcsx_pico_gpu_close()); assert(!pcsx_pico_spu_close());
	assert(!pcsx_pico_bios_close());
	printf("PCSX real MIPS ISO/CNF CD boot and HLE strlen passed: region=%u\n", region);
	free(hraw); free(sraw); free(graw);
}
void pcsx_probe_iso_test(fat_vol *vol)
{
	uint8_t *raw = malloc(RAW_BYTES), *ram = malloc(PS1_RAM_BYTES);
	assert(raw && ram);
	parser_tests(vol, raw, ram); machine(vol, raw, 0); machine(vol, raw, 1);
	free(raw); free(ram);
}
