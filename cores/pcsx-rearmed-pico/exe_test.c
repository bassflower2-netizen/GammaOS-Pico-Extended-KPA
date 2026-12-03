/* SPDX-License-Identifier: GPL-2.0-or-later
 * Original MIPS instructions and synthetic FAT cards only; no BIOS/game data. */
#include "../../emu/ps1/ps1_exe.h"
#include "../../emu/gba/fat_wr.h"
#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef PCSX_INTERPRETER_TEST
#include "pcsx_exe.h"
#include "pcsx_memory.h"
#include "probe_services.h"
#include "pcsx_timing.h"
#include "r3000a.h"
#include "psxinterpreter.h"
#include "psxmem.h"
void pcsx_probe_timing_test(fat_vol *vol);
void pcsx_probe_spu_test(fat_vol *vol);
void pcsx_probe_gpu_test(fat_vol *vol);
void pcsx_probe_bios_test(fat_vol *vol);
void pcsx_probe_io_test(fat_vol *vol);
void pcsx_probe_mdec_test(fat_vol *vol);
void pcsx_probe_cd_test(fat_vol *vol);
void pcsx_probe_iso_test(fat_vol *vol);
void pcsx_probe_memory_begin(void);
void pcsx_probe_memory_end(void);
void pcsx_probe_runtime_test(void);
void pcsx_probe_state_test(void);
void pcsx_probe_cache_test(void);
void pcsx_probe_cpu_restore_test(void);
#endif

#define TEXT_BYTES (65536u + 4096u)
#define FILE_BYTES (PS1_EXE_HEADER_BYTES + TEXT_BYTES)
static FILE *disk;
static uint8_t *ram;
static uint8_t *fault_ram;
static unsigned reads, body_reads;
static int fail_all, fail_body;

static unsigned rd(void *ctx, uint32_t lba, uint32_t n, void *buf)
{
	uintptr_t p = (uintptr_t)buf, lo = (uintptr_t)(fault_ram ? fault_ram : ram);
	(void)ctx;
	reads++;
	if (fail_all) return 0;
	assert(!fseek(disk, (long)lba * 512, SEEK_SET));
	if (p >= lo && p - lo < PS1_RAM_BYTES && ++body_reads > 1 && fail_body) {
		assert(n > 0);
		return (unsigned)fread(buf, 512, n - 1, disk);
	}
	return (unsigned)fread(buf, 512, n, disk);
}

static unsigned wr(void *ctx, uint32_t lba, uint32_t n, const void *buf)
{
	(void)ctx;
	assert(!fseek(disk, (long)lba * 512, SEEK_SET));
	return (unsigned)fwrite(buf, 512, n, disk);
}

static void put32(uint8_t *p, uint32_t value)
{
	p[0] = (uint8_t)value; p[1] = (uint8_t)(value >> 8);
	p[2] = (uint8_t)(value >> 16); p[3] = (uint8_t)(value >> 24);
}

static void fixture(uint8_t *data, uint32_t base)
{
	const uint32_t ops[] = {
		0x3c080000u | (base >> 16), /* lui t0, base >> 16 */
		0x24091234u, /* addiu t1, zero, 0x1234 */
		0x240a0042u, /* addiu t2, zero, 0x42 */
		0x012a5821u, /* addu t3, t1, t2 */
		0xad0b0100u, /* sw t3, 0x100(t0) */
		0x8d0c0100u, /* lw t4, 0x100(t0) */
		0x240d0007u, /* addiu t5, zero, 7: load delay */
		0x018d7021u, /* addu t6, t4, t5 */
		0xad0e0104u, /* sw t6, 0x104(t0) */
		0x08000000u | (((base + 0x80u) >> 2) & 0x03ffffffu),
		0x240f0009u  /* addiu t7, zero, 9: branch delay */
	};
	unsigned i;
	memset(data, 0, PS1_EXE_HEADER_BYTES);
	memset(data + PS1_EXE_HEADER_BYTES, 0x5a, TEXT_BYTES);
	memcpy(data, "PS-X EXE", 8);
	put32(data + 0x10, base);
	put32(data + 0x14, 0x80018000u);
	put32(data + 0x18, base);
	put32(data + 0x1c, TEXT_BYTES);
	put32(data + 0x30, 0x801ff000u);
	put32(data + 0x34, 0x100u);
	for (i = 0; i < sizeof(ops) / sizeof(ops[0]); i++)
		put32(data + PS1_EXE_HEADER_BYTES + i * 4, ops[i]);
}

static void rejected_header(const uint8_t *data, uint32_t offset,
	uint32_t value, uint32_t length, int expected)
{
	uint8_t h[PS1_EXE_HEADER_BYTES];
	ps1_exe_info info, old;
	memcpy(h, data, sizeof(h));
	put32(h + offset, value);
	memset(&info, 0x9b, sizeof(info)); old = info;
	assert(ps1_exe_inspect(h, length, &info) == expected);
	assert(!memcmp(&info, &old, sizeof(info)));
}

static void inspect_tests(const uint8_t *data)
{
	ps1_exe_info info;
	uint8_t h[PS1_EXE_HEADER_BYTES];
	assert(ps1_exe_inspect(NULL, FILE_BYTES, &info) == PS1_EXE_ARGUMENT);
	assert(ps1_exe_inspect(data, FILE_BYTES, NULL) == PS1_EXE_ARGUMENT);
	rejected_header(data, 0, 0, FILE_BYTES, PS1_EXE_FORMAT);
	rejected_header(data, 0x1c, 0, FILE_BYTES, PS1_EXE_FORMAT);
	rejected_header(data, 0x1c, TEXT_BYTES - 1, FILE_BYTES - 1, PS1_EXE_FORMAT);
	rejected_header(data, 0x1c, TEXT_BYTES, FILE_BYTES - 1, PS1_EXE_FORMAT);
	rejected_header(data, 0x1c, TEXT_BYTES, FILE_BYTES + 1, PS1_EXE_FORMAT);
	rejected_header(data, 0x18, 0x801ff000u, FILE_BYTES, PS1_EXE_RANGE);
	rejected_header(data, 0x18, 0x80010002u, FILE_BYTES, PS1_EXE_RANGE);
	rejected_header(data, 0x18, 0x80200000u, FILE_BYTES, PS1_EXE_RANGE);
	rejected_header(data, 0x18, 0x1f800000u, FILE_BYTES, PS1_EXE_RANGE);
	rejected_header(data, 0x18, 0xbfc00000u, FILE_BYTES, PS1_EXE_RANGE);
	rejected_header(data, 0x18, 0xc0010000u, FILE_BYTES, PS1_EXE_RANGE);
	rejected_header(data, 0x10, 0x80010001u, FILE_BYTES, PS1_EXE_RANGE);
	rejected_header(data, 0x10, 0x80000000u, FILE_BYTES, PS1_EXE_RANGE);
	rejected_header(data, 0x10, 0x80010000u + TEXT_BYTES, FILE_BYTES, PS1_EXE_RANGE);
	rejected_header(data, 0x1c, UINT32_MAX, UINT32_MAX, PS1_EXE_FORMAT);
	rejected_header(data, 0x24, 4, FILE_BYTES, PS1_EXE_UNSUPPORTED);
	rejected_header(data, 0x2c, 4, FILE_BYTES, PS1_EXE_UNSUPPORTED);
	rejected_header(data, 0x30, 0xfffffffcu, FILE_BYTES, PS1_EXE_RANGE);
	rejected_header(data, 0x34, UINT32_MAX, FILE_BYTES, PS1_EXE_RANGE);
	rejected_header(data, 0x30, 0x1f800000u, FILE_BYTES, PS1_EXE_RANGE);
	rejected_header(data, 0x34, 3, FILE_BYTES, PS1_EXE_RANGE);
	memcpy(h, data, sizeof(h));
	put32(h + 0x30, 0); put32(h + 0x34, 0);
	assert(!ps1_exe_inspect(h, FILE_BYTES, &info));
	assert(info.sp == 0x801fff00u);
	put32(h + 0x34, 4);
	assert(ps1_exe_inspect(h, FILE_BYTES, &info) == PS1_EXE_RANGE);
	put32(h + 0x30, 0x801fff00u); put32(h + 0x34, 0x100);
	assert(!ps1_exe_inspect(h, FILE_BYTES, &info));
	assert(info.sp == 0x80200000u);
}

#ifdef PCSX_INTERPRETER_TEST
static void interpreter_test(fat_file *file, uint32_t base, unsigned variant)
{
	Config.PreciseExceptions = variant & 1u;
	Config.icache_emulation = variant == 1;
	psxMemOnIsolate(1); /* cold CPU boot must restore the prior write LUT */
	assert(!pcsx_pico_boot_exe(file, variant & 1u, 0));
	assert(psxRegs.pc == base && psxRegs.GPR.n.gp == 0x80018000u);
	assert(psxRegs.GPR.n.sp == 0x801ff100u && psxRegs.GPR.n.fp == 0x801ff100u);
	psxInt.ExecuteBlock(&psxRegs, EXEC_CALLER_OTHER);
	assert(psxRegs.pc == base + 0x80u && psxRegs.cycle > 0);
	assert(psxRegs.GPR.r[11] == 0x1276 && psxRegs.GPR.r[12] == 0x1276);
	assert(psxRegs.GPR.r[14] == 0x127d && psxRegs.GPR.r[15] == 9);
	assert(psxMu32(0x10100u) == 0x1276 && psxMu32(0x10104u) == 0x127d);
	printf("PCSX real interpreter FAT EXE passed: pc=%08x cycles=%u cache=%d precise=%d\n",
		psxRegs.pc, psxRegs.cycle, Config.icache_emulation, Config.PreciseExceptions);
}
#endif

int main(int argc, char **argv)
{
	uint8_t *guarded = malloc(PS1_RAM_BYTES + 32u), *data = malloc(FILE_BYTES);
	const uint32_t bases[] = {0x00010000u, 0x80010000u, 0xa0010000u};
	fat_vol vol;
	fat_file file;
	ps1_exe_info info, old;
	unsigned i;
	assert(argc == 2 && guarded && data);
	disk = fopen(argv[1], "r+b"); assert(disk);
	ram = guarded + 16;
	assert(!fat_mount(&vol, rd, NULL)); fat_set_writer(&vol, wr);
	assert(!fat_wr_mkpath(&vol, "/roms/ps1"));
#ifdef PCSX_INTERPRETER_TEST
	memset(&Config, 0, sizeof(Config));
	Config.cycle_multiplier = CYCLE_MULT_DEFAULT;
	pcsx_probe_memory_begin();
	pcsx_probe_runtime_test();
	pcsx_probe_state_test();
	pcsx_probe_cache_test();
	pcsx_probe_cpu_restore_test();
#endif
	for (i = 0; i < sizeof(bases) / sizeof(bases[0]); i++) {
		fixture(data, bases[i]); inspect_tests(data);
		assert(!fat_wr_put(&vol, "/roms/ps1", "FIXTURE.EXE", data, FILE_BYTES));
		assert(!fat_mount(&vol, rd, NULL)); fat_set_writer(&vol, wr);
		assert(!fat_open(&vol, "/roms/ps1/FIXTURE.EXE", &file));
		memset(guarded, 0xcc, PS1_RAM_BYTES + 32u);
		assert(!ps1_exe_load(&file, ram, PS1_RAM_BYTES, &info));
		assert(info.ram_offset == 0x10000u && info.pc == bases[i]);
		assert(info.load_size == TEXT_BYTES && info.sp == 0x801ff100u);
		assert(!memcmp(ram + info.ram_offset, data + PS1_EXE_HEADER_BYTES, TEXT_BYTES));
		assert(ram[0xffff] == 0xcc && ram[0x10000u + TEXT_BYTES] == 0xcc);
		assert(guarded[0] == 0xcc && guarded[PS1_RAM_BYTES + 31u] == 0xcc);
#ifdef PCSX_INTERPRETER_TEST
		interpreter_test(&file, bases[i], i);
#endif
	}
#ifdef PCSX_INTERPRETER_TEST
	pcsx_probe_timing_test(&vol);
	pcsx_probe_spu_test(&vol);
	pcsx_probe_gpu_test(&vol);
	pcsx_probe_bios_test(&vol);
	pcsx_probe_io_test(&vol);
	pcsx_probe_mdec_test(&vol);
	pcsx_probe_cd_test(&vol);
	pcsx_probe_iso_test(&vol);
	{
		psxRegisters saved = psxRegs;
		PcsxConfig config = Config;
		unsigned old_reads = reads;
		assert(pcsx_pico_boot_exe(&file, 2, 0) == PS1_EXE_ARGUMENT);
		assert(pcsx_pico_boot_exe(&file, 0, 2) == PS1_EXE_ARGUMENT);
		assert(pcsx_pico_timing_reset(2, 0) < 0 && pcsx_pico_timing_reset(0, 2) < 0);
		assert(reads == old_reads && !memcmp(&saved, &psxRegs, sizeof(saved)));
		assert(!memcmp(&config, &Config, sizeof(config)));
		psxRegs.ptrs.psxH = NULL;
		assert(pcsx_pico_boot_exe(&file, 0, 0) == PS1_EXE_ARGUMENT);
		assert(pcsx_pico_timing_reset(0, 0) < 0 && pcsx_pico_timing_restore() < 0);
		assert(reads == old_reads);
		psxRegs.ptrs.psxH = saved.ptrs.psxH;
		assert(!memcmp(&saved, &psxRegs, sizeof(saved)));
		fault_ram = psxRegs.ptrs.psxM; body_reads = 0; fail_body = 1;
		assert(pcsx_pico_boot_exe(&file, 0, 0) == PS1_EXE_IO);
		fault_ram = NULL; fail_body = 0;
		assert(body_reads >= 2 && !memcmp(&saved, &psxRegs, sizeof(saved)));
		assert(!memcmp(&config, &Config, sizeof(config)));
	}
#endif
	memset(&info, 0x9b, sizeof(info)); old = info;
	assert(ps1_exe_load(&file, ram, PS1_RAM_BYTES - 1, &info) == PS1_EXE_ARGUMENT);
	assert(ps1_exe_load(&file, ram + 1, PS1_RAM_BYTES, &info) == PS1_EXE_ARGUMENT);
	assert(ps1_exe_load(NULL, ram, PS1_RAM_BYTES, &info) == PS1_EXE_ARGUMENT);
	assert(ps1_exe_load(&file, ram, PS1_RAM_BYTES, NULL) == PS1_EXE_ARGUMENT);
	fail_all = 1;
	assert(ps1_exe_load(&file, ram, PS1_RAM_BYTES, &info) == PS1_EXE_IO);
	fail_all = 0;
	assert(!memcmp(&info, &old, sizeof(info)));
	body_reads = 0; fail_body = 1;
	assert(ps1_exe_load(&file, ram, PS1_RAM_BYTES, &info) == PS1_EXE_IO);
	fail_body = 0;
	assert(body_reads >= 2 && !memcmp(&info, &old, sizeof(info)));
	for (i = 0; i < TEXT_BYTES; i++) assert(ram[0x10000u + i] == 0);
	assert(guarded[0] == 0xcc && guarded[PS1_RAM_BYTES + 31u] == 0xcc);
	/* Malformed media must not mutate RAM or publish a new launch descriptor. */
	data[0] = 0;
	assert(!fat_wr_put(&vol, "/roms/ps1", "BAD.EXE", data, FILE_BYTES));
	assert(!fat_open(&vol, "/roms/ps1/BAD.EXE", &file));
	memset(ram, 0xcc, PS1_RAM_BYTES);
	assert(ps1_exe_load(&file, ram, PS1_RAM_BYTES, &info) == PS1_EXE_FORMAT);
	assert(!memcmp(&info, &old, sizeof(info)));
	for (i = 0; i < PS1_RAM_BYTES; i++) assert(ram[i] == 0xcc);
#ifdef PCSX_INTERPRETER_TEST
	/* Failure must not publish the EXE's register context either. */
	psxRegs.pc = 0x12345678u; psxRegs.GPR.n.sp = 0x87654321u;
	assert(pcsx_pico_load_exe(&file) == PS1_EXE_FORMAT);
	assert(psxRegs.pc == 0x12345678u && psxRegs.GPR.n.sp == 0x87654321u);
	{
		psxRegisters saved = psxRegs;
		PcsxConfig config = Config;
		assert(pcsx_pico_boot_exe(&file, 0, 0) == PS1_EXE_FORMAT);
		assert(!memcmp(&saved, &psxRegs, sizeof(saved)));
		assert(!memcmp(&config, &Config, sizeof(config)));
	}
	pcsx_probe_allow_frames(0); pcsx_probe_memory_end();
#endif
	assert(!fclose(disk)); free(data); free(guarded);
	printf("PS1 FAT EXE loader boundaries and short reads passed (%u block reads)\n", reads);
	return 0;
}
