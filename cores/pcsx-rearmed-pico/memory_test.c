/* SPDX-License-Identifier: GPL-2.0-or-later; owned mapper regressions only. */
#include "pcsx_memory.h"
#include "pcsx_bios.h"
#include "pcsx_io.h"
#include "r3000a.h"
#include "psxmem.h"
#include "psxmem_map.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *allocation, *arena;
static size_t bytes;
static void guards(void)
{
	for (unsigned i = 0; i < 64; i++) assert(arena[-64 + (int)i] == 0xcc && arena[bytes + i] == 0xcc);
}
static void rejected(void *ptr, size_t length)
{
	psxRegisters regs = psxRegs;
	PcsxConfig config = Config;
	assert(pcsx_pico_memory_open(ptr, length) == PCSX_MEMORY_ARGUMENT);
	assert(!memcmp(&regs, &psxRegs, sizeof(regs)) && !memcmp(&config, &Config, sizeof(config)));
	assert(pcsx_pico_memory_state() == PCSX_MEMORY_CLOSED);
	for (size_t i = 0; i < bytes; i++) assert(arena[i] == 0xcc);
	guards();
}
static void bounds(const void *p, size_t n)
{
	assert((uintptr_t)p >= (uintptr_t)arena && (uintptr_t)p - (uintptr_t)arena <= bytes);
	assert(n <= bytes - ((uintptr_t)p - (uintptr_t)arena));
}
static void mirrors(void)
{
	psxMemWrite32(&psxRegs, 0x00010000u, 0x12345678u);
	assert(psxMemRead32(&psxRegs, 0x80010000u) == 0x12345678u && psxMemRead32(&psxRegs, 0xa0010000u) == 0x12345678u);
	psxMemWrite32(&psxRegs, 0x80610000u, 0x89abcdefu);
	assert(psxMemRead32(&psxRegs, 0x00210000u) == 0x89abcdefu && psxMemRead32(&psxRegs, 0xa0410000u) == 0x89abcdefu);
	psxMemOnIsolate(1); psxMemWrite32(&psxRegs, 0x80010000u, 0);
	assert(psxMemRead32(&psxRegs, 0x00010000u) == 0x89abcdefu);
	/* The native reset restores writable LUTs and generated-ROM-only HLE mode,
	 * even if configuration contains desktop BIOS filenames. It preserves RAM. */
	strcpy(Config.Bios[0], "NEVER-OPEN.bin"); Config.HLE = 0;
	memset(psxRegs.ptrs.psxR, 0xa5, 0x80000); memset(psxRegs.ptrs.psxP, 0, 0x10000);
	psxMemReset(); assert(Config.HLE);
	for (unsigned i = 0; i < 0x80000; i++) assert(!psxRegs.ptrs.psxR[i]);
	for (unsigned i = 0; i < 0x10000; i++) assert(psxRegs.ptrs.psxP[i] == 0xff);
	psxMemWrite32(&psxRegs, 0x80010000u, 0x76543210u);
	assert(psxMemRead32(&psxRegs, 0xa0010000u) == 0x76543210u);
	Config.Bios[0][0] = 0;
}
void pcsx_probe_memory_begin(void)
{
	bytes = pcsx_pico_memory_bytes(); assert(bytes >= 0x2a0000u && !(bytes & 63u));
	allocation = malloc(bytes + 192u); assert(allocation);
	arena = (uint8_t *)(((uintptr_t)allocation + 127u) & ~(uintptr_t)63u);
	memset(arena - 64, 0xcc, bytes + 128u);
	assert(pcsx_pico_memory_state() == PCSX_MEMORY_CLOSED && !pcsx_pico_memory_close());
	assert(psxMemInit() == -1 && psxMap(0, 0x210000u, 0, MAP_TAG_RAM) == (void *)-1);
	rejected(NULL, bytes); rejected(arena + 1, bytes); rejected(arena, bytes - 1u);
	rejected((void *)((uintptr_t)-1 & ~(uintptr_t)63u), bytes);
	rejected((void *)((uintptr_t)&psxRegs & ~(uintptr_t)63u), bytes);
	rejected((void *)((uintptr_t)&Config & ~(uintptr_t)63u), bytes);
	assert(!pcsx_pico_memory_open(arena, bytes));
	assert(pcsx_pico_memory_state() == PCSX_MEMORY_OPEN);
	bounds(psxRegs.ptrs.psxM, 0x210000); bounds(psxRegs.ptrs.psxH, 0x10000); bounds(psxRegs.ptrs.psxR, 0x80000);
	bounds(psxRegs.ptrs.memRLUT, (1u << (32 - PSXM_SHIFT)) * sizeof(uintptr_t) * 2u);
	assert(psxRegs.ptrs.psxP == psxRegs.ptrs.psxM + 0x200000u);
	assert(psxRegs.ptrs.memWLUT == psxRegs.ptrs.memRLUT + (1u << (32 - PSXM_SHIFT)));
	assert(pcsx_pico_memory_overlaps(arena, bytes) && !pcsx_pico_memory_overlaps(arena + bytes, 64));
	psxRegisters regs = psxRegs;
	assert(pcsx_pico_memory_open(arena, bytes) == PCSX_MEMORY_BUSY && psxMemInit() == -1);
	psxMemShutdown(); psxUnmap(psxRegs.ptrs.psxM, 0x210000, MAP_TAG_RAM);
	assert(psxMap(0, 0x210000u, 0, MAP_TAG_RAM) == (void *)-1 && !memcmp(&regs, &psxRegs, sizeof(regs)));
	mirrors(); guards();
	/* Each of these alone must retain the CPU lease, without GPU/SPU masking
	 * a missing HLE or SIO close guard. Raw reset cannot erase a live HLE ROM. */
	size_t hb = pcsx_pico_bios_bytes(); uint8_t *raw = malloc(hb + 32u); assert(raw);
	void *scratch = (void *)(((uintptr_t)raw + 15u) & ~(uintptr_t)15u);
	assert(!pcsx_pico_bios_prepare(scratch, hb, 0, 0));
	uint8_t font[64]; memcpy(font, psxRegs.ptrs.psxR + 0x66000u, sizeof(font));
	assert(pcsx_pico_memory_close() == PCSX_MEMORY_BUSY);
	psxMemReset(); assert(!memcmp(font, psxRegs.ptrs.psxR + 0x66000u, sizeof(font)));
	assert(!pcsx_pico_bios_close()); free(raw);
	assert(!pcsx_pico_io_open(NULL, NULL, PCSX_CARD_BYTES, 0));
	assert(pcsx_pico_memory_close() == PCSX_MEMORY_BUSY && !pcsx_pico_io_close(0));
	printf("PCSX caller-owned CPU RAM/PIO/HW/ROM/LUT preflight, aliases, isolate/reset and guarded mapper passed: %zu bytes\n", bytes);
}
void pcsx_probe_memory_end(void)
{
	guards(); assert(!pcsx_pico_memory_close()); guards();
	assert(pcsx_pico_memory_state() == PCSX_MEMORY_CLOSED && !psxCpu && !psxRegs.ptrs.psxM &&
		!psxRegs.ptrs.psxP && !psxRegs.ptrs.psxH && !psxRegs.ptrs.psxR && !psxRegs.ptrs.memRLUT &&
		!psxRegs.ptrs.memWLUT && !psxRegs.ptrs.intFetch && !psxRegs.interrupt);
	for (size_t i = 0; i < bytes; i++) assert(!arena[i]);
	assert(!pcsx_pico_memory_close() && !pcsx_pico_memory_overlaps(arena, bytes));
	assert(!pcsx_pico_memory_open(arena, bytes)); guards();
	for (unsigned i = 0; i < 0x200000; i++) assert(!psxRegs.ptrs.psxM[i]);
	for (unsigned i = 0; i < 0x10000; i++) assert(!psxRegs.ptrs.psxH[i]);
	mirrors(); assert(!pcsx_pico_memory_close()); guards();
	free(allocation); allocation = arena = NULL;
	puts("PCSX owned memory preserved device regressions; close cleared arena/pointers/deadlines and cold reopen passed");
}
