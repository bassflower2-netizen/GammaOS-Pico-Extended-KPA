/* SPDX-License-Identifier: GPL-2.0-or-later
 * Original MIPS HLE-service program, generated EXE and synthetic FAT only. */
#include "pcsx_bios.h"
#include "pcsx_exe.h"
#include "pcsx_gpu.h"
#include "pcsx_spu.h"
#include "pcsx_io.h"
#include "pcsx_state.h"
#include "bios_state_layout.h"
#include "../../emu/gba/fat_wr.h"
#include "psxbios.h"
#include "psxevents.h"
#include "psxhle.h"
#include "sio.h"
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
	assert(pcsx_pico_bios_capture(NULL) == PCSX_BIOS_BUSY);
	assert(pcsx_pico_bios_snapshot_restore(NULL, 0) == PCSX_BIOS_BUSY);
}
static void video(void *ctx, const struct pcsx_pico_frame *frame)
{
	(void)ctx; (void)frame;
	assert(pcsx_pico_bios_close() == PCSX_BIOS_BUSY);
	assert(pcsx_pico_bios_boot_state() == PCSX_BIOS_BUSY);
	assert(pcsx_pico_bios_capture(NULL) == PCSX_BIOS_BUSY);
	assert(pcsx_pico_bios_snapshot_restore(NULL, 0) == PCSX_BIOS_BUSY);
}
static void unchanged(psxRegisters *old, PcsxConfig *config)
{
	assert(!memcmp(old, &psxRegs, sizeof(*old)));
	assert(!memcmp(config, &Config, sizeof(*config)));
}
/* Execute the real RAM HLE trampolines, not a replacement C service provider. */
static u32 service(unsigned table, unsigned id, u32 x, u32 y, u32 z)
{
	uint8_t code[PS1_EXE_HEADER_BYTES + 4096] = {0};
	unsigned n = 0;
	imm(code, &n, 4, x); imm(code, &n, 5, y); imm(code, &n, 6, z);
	call(code, &n, table, id);
	imm(code, &n, 19, 0xbeef); emit(code, &n, 0x1000ffffu); emit(code, &n, 0);
	memcpy(psxRegs.ptrs.psxM + 0x18000, code + PS1_EXE_HEADER_BYTES, n * 4u);
	/* intClear is intentionally a no-op; generated guest code needs the
	 * actual cache invalidation notification while cache emulation stays on. */
	psxInt.Notify(R3000ACPU_NOTIFY_CACHE_ISOLATED, NULL);
	psxRegs.pc = 0x80018000u; psxRegs.stop = 0; psxRegs.GPR.r[19] = 0;
	for (unsigned i = 0; i < 256 && psxRegs.GPR.r[19] != 0xbeef; i++)
		psxInt.ExecuteBlock(&psxRegs, EXEC_CALLER_OTHER);
	assert(psxRegs.GPR.r[19] == 0xbeef); psxRegs.stop = 1;
	return psxRegs.GPR.n.v0;
}
static void metadata_capture(uint8_t *record, size_t bytes)
{
	void *token = NULL; size_t used = 123;
	assert(!pcsx_pico_state_begin(record, bytes, PCSX_STATE_WRITE, &token));
	assert(pcsx_pico_bios_snapshot_restore(record, bytes) == PCSX_BIOS_BUSY);
	assert(!pcsx_pico_bios_capture(token));
	assert(!pcsx_pico_state_finish(token, &used) && used == bytes);
	assert(!pcsx_pico_bios_snapshot_check(record, bytes));
}
static void metadata_restore(const uint8_t *record, size_t bytes)
{
	psxRegisters old = psxRegs; PcsxConfig config = Config;
	u32 ram = crc32(0, psxRegs.ptrs.psxM, 0x210000), rom = crc32(0, psxRegs.ptrs.psxR, 0x80000);
	u32 card = crc32(0, (const Bytef *)Mcd1Data, PCSX_CARD_BYTES);
	assert(!pcsx_pico_bios_snapshot_restore(record, bytes));
	unchanged(&old, &config);
	assert(ram == crc32(0, psxRegs.ptrs.psxM, 0x210000) && rom == crc32(0, psxRegs.ptrs.psxR, 0x80000));
	assert(card == crc32(0, (const Bytef *)Mcd1Data, PCSX_CARD_BYTES));
}
static void metadata_rejections(const uint8_t *record, size_t bytes, uint8_t *bad, uint8_t *current)
{
	const struct { size_t at; u32 value; } fields[] = {
		{offsetof(PcsxNativeBiosState, tag), 0},
		{offsetof(PcsxNativeBiosState, next_file), 17}, {offsetof(PcsxNativeBiosState, next_file), 0xffffffffu},
		{offsetof(PcsxNativeBiosState, card_delay), 3}, {offsetof(PcsxNativeBiosState, card_delay), 0xffffffffu},
		{offsetof(PcsxNativeBiosState, desc[2].mcfile), 16},
		{offsetof(PcsxNativeBiosState, desc[3].mcfile), 0xffffffffu},
		{offsetof(PcsxNativeBiosState, desc[0].offset), 0x20001},
		{offsetof(PcsxNativeBiosState, desc[2].offset), 0x20000},
		{offsetof(PcsxNativeBiosState, desc[31].size), 1},
		{offsetof(PcsxNativeBiosState, strtok_cursor), 0x80200000u},
		{offsetof(PcsxNativeBiosState, strtok_cursor), 0xbfc00000u},
	};
	metadata_capture(current, bytes);
	u32 rom = crc32(0, psxRegs.ptrs.psxR, 0x80000), ram = crc32(0, psxRegs.ptrs.psxM, 0x210000);
	for (unsigned i = 0; i < sizeof(fields) / sizeof(fields[0]) + 3; i++) {
		memcpy(bad, record, bytes);
		if (i < sizeof(fields) / sizeof(fields[0])) memcpy(bad + fields[i].at, &fields[i].value, 4);
		else if (i == sizeof(fields) / sizeof(fields[0])) memset(bad + offsetof(PcsxNativeBiosState, desc[31].name), 'Q', 32);
		else if (i == sizeof(fields) / sizeof(fields[0]) + 1) memset(bad + offsetof(PcsxNativeBiosState, file), 'Q', 64);
		else memset(bad + offsetof(PcsxNativeBiosState, directory), 'Q', 72);
		psxRegisters old = psxRegs; PcsxConfig config = Config;
		assert(pcsx_pico_bios_snapshot_check(bad, bytes) == PCSX_BIOS_FORMAT);
		assert(pcsx_pico_bios_snapshot_restore(bad, bytes) == PCSX_BIOS_FORMAT);
		unchanged(&old, &config); metadata_capture(bad, bytes); assert(!memcmp(bad, current, bytes));
	}
	assert(rom == crc32(0, psxRegs.ptrs.psxR, 0x80000) && ram == crc32(0, psxRegs.ptrs.psxM, 0x210000));
}
static void metadata_test(void)
{
	size_t bytes = pcsx_pico_bios_snapshot_bytes(); assert(bytes == sizeof(PcsxNativeBiosState) && bytes == 1700);
	uint8_t *raw = malloc(bytes + 32), *bad = malloc(bytes), *current = malloc(bytes);
	assert(raw && bad && current); memset(raw, 0xcc, bytes + 32); uint8_t *record = raw + 13;
	assert(!pcsx_pico_io_open(NULL, NULL, PCSX_CARD_BYTES, 3));
	/* Open two original card files through actual HLE; no ROM/BIOS/game data. */
	strcpy((char *)psxRegs.ptrs.psxM + 0x19000, "bu00:ALPHA");
	strcpy((char *)psxRegs.ptrs.psxM + 0x19040, "bu00:BETA");
	service(0xb0, 0x4a, 0, 0, 0); /* InitCARD: real kernel card status */
	service(0xa0, 0x70, 0, 0, 0); /* _bu_init */
	assert(service(0xb0, 0x32, 0x80019040u, 0x10200, 0) == 2);
	assert(service(0xb0, 0x32, 0x80019000u, 0x10200, 0) == 2);
	for (unsigned i = 0; i < 64; i++) Mcd1Data[2 * 8192 + i] = (char)(i * 3 + 7);
	strcpy((char *)psxRegs.ptrs.psxM + 0x19080, "bu00:*");
	assert(service(0xb0, 0x42, 0x80019080u, 0x80019600u, 0) == 0x80019600u);
	assert(!strcmp((char *)psxRegs.ptrs.psxM + 0x19600, "BETA"));
	assert(service(0xb0, 0x33, 2, 7, 0) == 7);
	strcpy((char *)psxRegs.ptrs.psxM + 0x190c0, "cdrom:\\LEVEL_A");
	service(0xb0, 0x40, 0x800190c0u, 0, 0);
	metadata_capture(record, bytes);
	PcsxNativeBiosState saved; memcpy(&saved, record, sizeof(saved));
	assert(saved.tag == PCSX_NATIVE_HLE_TAG && saved.desc[2].offset == 7 && saved.desc[2].mcfile == 2);
	assert(!strcmp(saved.directory, "LEVEL_A") && !strcmp(saved.file, "bu00:*"));
	assert(service(0xb0, 0x43, 0x80019600u, 0, 0) == 0x80019600u);
	assert(!strcmp((char *)psxRegs.ptrs.psxM + 0x19600, "ALPHA"));
	assert(service(0xb0, 0x34, 2, 0x80019400u, 13) == 13);
	uint8_t readback[13]; memcpy(readback, psxRegs.ptrs.psxM + 0x19400, sizeof(readback));
	for (unsigned i = 0; i < sizeof(readback); i++) assert(readback[i] == (uint8_t)((i + 7) * 3 + 7));
	strcpy((char *)psxRegs.ptrs.psxM + 0x190c0, "cdrom:\\LEVEL_B");
	service(0xb0, 0x40, 0x800190c0u, 0, 0);
	metadata_rejections(record, bytes, bad, current);
	assert(pcsx_pico_bios_snapshot_check(NULL, bytes) == PCSX_BIOS_ARGUMENT);
	assert(pcsx_pico_bios_snapshot_check(record, bytes - 1) == PCSX_BIOS_ARGUMENT);
	assert(pcsx_pico_bios_snapshot_check((void *)((uintptr_t)-8), bytes) == PCSX_BIOS_ARGUMENT);
	assert(pcsx_pico_bios_snapshot_restore(psxRegs.ptrs.psxM, bytes) == PCSX_BIOS_ARGUMENT);
	assert(pcsx_pico_bios_snapshot_restore(&Config, bytes) == PCSX_BIOS_ARGUMENT);
	metadata_restore(record, bytes); metadata_capture(current, bytes); assert(!memcmp(current, record, bytes));
	assert(service(0xb0, 0x43, 0x80019600u, 0, 0) == 0x80019600u);
	assert(!strcmp((char *)psxRegs.ptrs.psxM + 0x19600, "ALPHA"));
	assert(service(0xb0, 0x34, 2, 0x80019400u, 13) == 13 && !memcmp(readback, psxRegs.ptrs.psxM + 0x19400, sizeof(readback)));

	/* The next call after a checkpoint must use guest-owned tokenizer state,
	 * preserving the originating alias. RAM is a separate state participant. */
	for (unsigned alias = 0; alias < 3; alias++) {
		u32 base = alias == 0 ? 0 : alias == 1 ? 0x80000000u : 0xa0000000u;
		strcpy((char *)psxRegs.ptrs.psxM + 0x19100, ",ONE;TWO,,THREE");
		strcpy((char *)psxRegs.ptrs.psxM + 0x19180, ",;");
		assert(service(0xa0, 0x23, base + 0x19100u, base + 0x19180u, 0) == base + 0x19101u);
		uint8_t text[32]; memcpy(text, psxRegs.ptrs.psxM + 0x19100, sizeof(text));
		metadata_capture(record, bytes);
		u32 next = service(0xa0, 0x23, 0, base + 0x19180u, 0);
		assert(next == base + 0x19105u && !strcmp((char *)psxRegs.ptrs.psxM + 0x19105, "TWO"));
		u32 last = service(0xa0, 0x23, 0, base + 0x19180u, 0);
		assert(last == base + 0x1910au && !service(0xa0, 0x23, 0, base + 0x19180u, 0));
		strcpy((char *)psxRegs.ptrs.psxM + 0x19140, "OTHER,CONTEXT");
		service(0xa0, 0x23, base + 0x19140u, base + 0x19180u, 0);
		memcpy(psxRegs.ptrs.psxM + 0x19100, text, sizeof(text));
		metadata_restore(record, bytes);
		assert(service(0xa0, 0x23, 0, base + 0x19180u, 0) == next);
		assert(service(0xa0, 0x23, 0, base + 0x19180u, 0) == last);
		assert(!service(0xa0, 0x23, 0, base + 0x19180u, 0));
		/* RAM-end/unmapped input and unterminated separators cannot consume
		 * the continuation or write past guest memory. */
		service(0xa0, 0x23, base + 0x19140u, base + 0x19180u, 0); metadata_capture(record, bytes);
		psxRegs.ptrs.psxM[0x1fffff] = 'Z';
		assert(!service(0xa0, 0x23, 0x801fffffu, base + 0x19180u, 0));
		assert(!service(0xa0, 0x23, 0xffffffffu, base + 0x19180u, 0));
		assert(!service(0xa0, 0x23, 0, 0x801fffffu, 0));
		assert(psxRegs.ptrs.psxM[0x1fffff] == 'Z');
		metadata_capture(current, bytes); assert(!memcmp(current, record, bytes));
	}
	/* Real branch-check instruction execution updates the captured history. */
	psxRegs.GPR.n.v0 = 1; psxRegs.pc = 0x80018100u;
	psxMemWrite32(&psxRegs, psxRegs.pc, 0x240203e8u); /* li v0,1000 */
	psxInt.Notify(R3000ACPU_NOTIFY_CACHE_ISOLATED, NULL);
	psxBiosCheckBranch(); metadata_capture(record, bytes); memcpy(&saved, record, sizeof(saved));
	assert(saved.branch_v0 == 1000 && saved.branch_cycles == psxRegs.cycle);
	psxRegisters cpu = psxRegs;
	psxRegs.cycle += 12; psxRegs.GPR.n.v0 = 1; psxRegs.pc = 0x80018104u;
	psxMemWrite32(&psxRegs, psxRegs.pc, 0x240203e7u); /* li v0,999 */
	psxInt.Notify(R3000ACPU_NOTIFY_CACHE_ISOLATED, NULL);
	psxBiosCheckBranch(); u32 branch_cycle = psxRegs.cycle, branch_v0 = psxRegs.GPR.n.v0;
	assert(branch_v0 < 999 && branch_cycle > cpu.cycle + 12); /* actual loop skip, not a no-op replay */
	psxRegs = cpu; metadata_restore(record, bytes);
	psxRegs.cycle += 12; psxRegs.GPR.n.v0 = 1; psxRegs.pc = 0x80018104u;
	psxBiosCheckBranch(); assert(psxRegs.cycle == branch_cycle && psxRegs.GPR.n.v0 == branch_v0);
	void *token = NULL; size_t used = 123;
	psxRegs.cpuInRecursion = 1;
	assert(!pcsx_pico_state_begin(bad, bytes, PCSX_STATE_WRITE, &token));
	assert(pcsx_pico_bios_capture(token) == PCSX_BIOS_BUSY);
	assert(pcsx_pico_bios_snapshot_restore(record, bytes) == PCSX_BIOS_BUSY);
	assert(!pcsx_pico_state_finish(token, &used) && !used); psxRegs.cpuInRecursion = 0;
	assert(!pcsx_pico_state_begin(bad, bytes - 1, PCSX_STATE_WRITE, &token)); used = 123;
	assert(pcsx_pico_bios_capture(token) == PCSX_BIOS_ENGINE);
	assert(pcsx_pico_state_finish(token, &used) == PCSX_STATE_BOUNDS && used == 123);
	assert(!pcsx_pico_state_begin(record, bytes, PCSX_STATE_READ, &token)); used = 123;
	assert(pcsx_pico_bios_capture(token) == PCSX_BIOS_ENGINE);
	assert(pcsx_pico_state_finish(token, &used) == PCSX_STATE_ARGUMENT && used == 123);
	/* Real asynchronous card service and the actual HLE VINT handler retain
	 * their two-tick delay across component restore. Card/kernel RAM is not
	 * replaced here: these first two handler calls only drain that delay. */
	assert(service(0xb0, 0x4b, 0, 0, 0) == 1);
	assert(service(0xb0, 0x32, 0x80019000u, 0x8000, 0) == 2);
	assert(service(0xb0, 0x34, 2, 0x80019400u, 13) == 0);
	metadata_capture(record, bytes); memcpy(&saved, record, sizeof(saved)); assert(saved.card_delay == 2);
	psxHLEt[hleop_exc_padcard1](); psxHLEt[hleop_exc_padcard1]();
	metadata_capture(current, bytes); memcpy(&saved, current, sizeof(saved)); assert(!saved.card_delay);
	metadata_restore(record, bytes);
	psxHLEt[hleop_exc_padcard1](); psxHLEt[hleop_exc_padcard1]();
	metadata_capture(bad, bytes); assert(!memcmp(current, bad, bytes));
	service(0xb0, 0x4c, 0, 0, 0);
	for (unsigned i = 0; i < 13; i++) assert(raw[i] == 0xcc);
	for (size_t i = 13 + bytes; i < bytes + 32; i++) assert(raw[i] == 0xcc);
	assert(!pcsx_pico_io_close(1));
	puts("PCSX real HLE typed metadata/card offset/directory/async-delay replay, bounded guest strtok continuation on three aliases, branch history, malformed nonmutation, callback/transaction/short-write guards passed");
	free(raw); free(bad); free(current);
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
		/* Cold open clears session-global service/iterator/branch/token state. */
		PcsxNativeBiosState cold; metadata_capture((uint8_t *)&cold, sizeof(cold));
		assert(!cold.file[0] && !cold.directory[0] && !cold.next_file && !cold.card_delay &&
			!cold.log_history && !cold.branch_cycles && !cold.branch_v0 && !cold.strtok_cursor);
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
		metadata_test();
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
