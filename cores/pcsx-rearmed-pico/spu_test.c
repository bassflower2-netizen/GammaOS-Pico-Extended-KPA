/* SPDX-License-Identifier: GPL-2.0-or-later
 * Original 16-byte looping ADPCM block; no ROM, BIOS or recorded audio. */
#include "pcsx_spu.h"
#include "pcsx_memory.h"
#include "pcsx_gpu.h"
#include "pcsx_timing.h"
#include "pcsx_exe.h"
#include "r3000a.h"
#include "psxmem.h"
#include "psxhw.h"
#include "psxevents.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct pcm_capture {
	int16_t samples[8192 * 2];
	unsigned frames, calls, rejected;
	int reenter;
	void *arena;
	size_t bytes;
	fat_file *file;
};
static void capture(void *ctx, const int16_t *samples, unsigned frames)
{
	struct pcm_capture *p = ctx;
	assert(samples && frames && p->frames + frames <= 8192);
	memcpy(p->samples + p->frames * 2, samples, frames * 4u);
	p->frames += frames; p->calls++;
	if (p->reenter) {
		psxRegisters old = psxRegs;
		PcsxConfig config = Config;
		assert(pcsx_pico_spu_close() == PCSX_SPU_BUSY);
		assert(pcsx_pico_memory_close() == PCSX_MEMORY_BUSY);
		assert(pcsx_pico_spu_flush(psxRegs.cycle) == PCSX_SPU_BUSY);
		assert(pcsx_pico_spu_open(p->arena, p->bytes, capture, p) == PCSX_SPU_BUSY);
		assert(pcsx_pico_timing_reset(0, 0) < 0 && pcsx_pico_timing_restore() < 0);
		assert(pcsx_pico_boot_exe(p->file, 0, 0) == PS1_EXE_ARGUMENT);
		assert(pcsx_pico_gpu_close() == PCSX_GPU_BUSY && pcsx_pico_gpu_present() == PCSX_GPU_BUSY);
		assert(!memcmp(&old, &psxRegs, sizeof(old)) && !memcmp(&config, &Config, sizeof(config)));
		p->rejected += 8;
	}
}
static void reg16(u32 reg, u16 value) { psxMemWrite16(&psxRegs, reg, value); }
static void reg32(u32 reg, u32 value) { psxMemWrite32(&psxRegs, reg, value); }
static void dma_done(void)
{
	assert(psxRegs.interrupt & (1u << PSXINT_SPUDMA));
	psxRegs.cycle = psxRegs.event_cycles[PSXINT_SPUDMA];
	gen_interupt(&psxRegs.CP0);
	assert(!(psxMemRead32(&psxRegs, 0x1f8010c8) & 0x01000000u));
	assert(psxMemRead32(&psxRegs, 0x1f8010f4) & (1u << 28));
	assert(psxMemRead16(&psxRegs, 0x1f801070) & 8);
	reg32(0x1f8010f4, 0x10900000u); /* acknowledge DMA4, retain its IRQ enable */
	reg16(0x1f801070, 0);
}

void pcsx_probe_spu_test(fat_vol *vol)
{
	const uint8_t adpcm[16] = {4, 7, 0x17, 0xef, 0x24, 0xdc, 0x17, 0xef,
		0x24, 0xdc, 0x17, 0xef, 0x24, 0xdc, 0x17, 0xef};
	size_t bytes = pcsx_pico_spu_bytes();
	uint8_t *raw = malloc(bytes + 64), *arena;
	struct pcm_capture *pcm = calloc(1, sizeof(*pcm));
	int16_t *expected = malloc(sizeof(pcm->samples));
	SPUFreeze_t *state = calloc(1, sizeof(*state));
	uint8_t *extra = calloc(1, SPUFREEZE_F2_MAX_SIZE), *saved_ram = malloc(0x80000);
	u16 *spu_ram;
	u32 saved_cycle, next_cycle;
	unsigned expected_frames, nonzero = 0;
	uint64_t left = 0, right = 0;
	fat_file file;
	assert(raw && pcm && expected && state && extra && saved_ram);
	arena = (uint8_t *)(((uintptr_t)raw + 31u) & ~(uintptr_t)15u);
	memset(raw, 0xcc, bytes + 64);
	assert(!pcsx_pico_timing_reset(PSX_TYPE_NTSC, 0));
	assert(!fat_open(vol, "/roms/ps1/FIXTURE.EXE", &file));
	assert(pcsx_pico_spu_open(arena, bytes - 1, capture, pcm) == PCSX_SPU_ARGUMENT);
	assert(pcsx_pico_spu_open(arena + 1, bytes, capture, pcm) == PCSX_SPU_ARGUMENT);
	assert(pcsx_pico_spu_open(arena, bytes, NULL, pcm) == PCSX_SPU_ARGUMENT);
	assert(pcsx_pico_spu_open((void *)((uintptr_t)-16), bytes, capture, pcm) == PCSX_SPU_ARGUMENT);
	assert(pcsx_pico_spu_open(psxRegs.ptrs.psxM, bytes, capture, pcm) == PCSX_SPU_ARGUMENT);
	for (size_t i = 0; i < bytes + 64; i++) assert(raw[i] == 0xcc);
	pcm->arena = arena; pcm->bytes = bytes; pcm->reenter = 1;
	pcm->file = &file;
	assert(!pcsx_pico_spu_open(arena, bytes, capture, pcm));
	assert(pcsx_pico_boot_exe(&file, 0, 0) == PS1_EXE_ARGUMENT);
	assert(pcsx_pico_timing_reset(0, 0) < 0);
	assert(pcsx_pico_spu_open(arena, bytes, capture, pcm) == PCSX_SPU_BUSY);
	assert(pcsx_pico_spu_flush(psxRegs.cycle + 0x1000000u) == PCSX_SPU_ARGUMENT);
	/* Transfer the original compressed sample through the actual DMA4 engine. */
	memcpy(psxRegs.ptrs.psxM + 0x12000, adpcm, sizeof(adpcm));
	reg16(0x1f801da4, 0x200); /* IRQ address = sample start 0x1000 */
	reg16(0x1f801daa, 0xc060); /* enable, unmute, IRQ and DMA write mode */
	reg16(0x1f801da6, 0x200);
	reg32(0x1f8010f0, 0x00080000); /* DMA4 enable */
	reg32(0x1f8010f4, 0x00900000); /* DMA4 and master interrupt enable */
	reg32(0x1f8010c0, 0x12000); reg32(0x1f8010c4, 0x00010004);
	reg32(0x1f8010c8, 0x01000201);
	assert(psxMemRead16(&psxRegs, 0x1f801070) & 0x200); /* actual SPU RAM IRQ callback */
	reg16(0x1f801daa, 0xc020); /* disable RAM IRQ */
	dma_done();
	reg16(0x1f801da6, 0x200);
	memset(psxRegs.ptrs.psxM + 0x12100 - 4, 0xcc, 24);
	reg32(0x1f8010c0, 0x12100); reg32(0x1f8010c4, 0x00010004);
	reg32(0x1f8010c8, 0x01000200);
	assert(!memcmp(psxRegs.ptrs.psxM + 0x12100, adpcm, sizeof(adpcm)));
	assert(psxMu32(0x120fcu) == 0xccccccccu && psxMu32(0x12110u) == 0xccccccccu);
	dma_done();
	/* Actual ordering-table DMA6, including the terminal pointer and event. */
	memset(psxRegs.ptrs.psxM + 0x121fc, 0xcc, 24);
	reg32(0x1f8010f0, 0x08080000);
	reg32(0x1f8010e0, 0x1220c); reg32(0x1f8010e4, 4); reg32(0x1f8010e8, 0x11000002);
	assert(psxMu32(0x12200) == 0xffffff && psxMu32(0x12204) == 0x12200);
	assert(psxMu32(0x12208) == 0x12204 && psxMu32(0x1220c) == 0x12208);
	assert(psxMu32(0x121fc) == 0xccccccccu && psxMu32(0x12210) == 0xccccccccu);
	psxRegs.cycle = psxRegs.event_cycles[PSXINT_GPUOTCDMA]; gen_interupt(&psxRegs.CP0);
	assert(!(psxMemRead32(&psxRegs, 0x1f8010e8) & 0x01000000));
	/* One audible looping voice; left and right volumes deliberately differ. */
	reg16(0x1f801d80, 0x3fff); reg16(0x1f801d82, 0x3fff);
	reg16(0x1f801c00, 0x3fff); reg16(0x1f801c02, 0x1fff);
	reg16(0x1f801c04, 0x1000); reg16(0x1f801c06, 0x200);
	reg16(0x1f801c08, 0x000f); reg16(0x1f801c0a, 0x1fc0); reg16(0x1f801c0e, 0x200);
	reg16(0x1f801daa, 0xc000); reg16(0x1f801d88, 1);
	psxRegs.cycle += 256u * 768u;
	assert(!pcsx_pico_spu_flush(psxRegs.cycle));
	assert(pcm->calls == 1 && pcm->frames >= 254 && pcm->frames <= 258 && pcm->rejected == 8);
	for (unsigned i = 0; i < pcm->frames; i++) {
		int l = pcm->samples[i * 2], r = pcm->samples[i * 2 + 1];
		nonzero += l != 0 || r != 0;
		left += (uint64_t)(l < 0 ? -l : l); right += (uint64_t)(r < 0 ? -r : r);
	}
	assert(nonzero > 200 && left > right && right > 0);
	/* Trusted in-memory backend state: not an external state-file parser. */
	saved_cycle = psxRegs.cycle;
	assert(SPU_freeze(1, state, &spu_ram, extra, saved_cycle) == 1);
	assert(!strcmp(state->PluginName, "PBOSS") && state->PluginVersion == 5);
	memcpy(saved_ram, spu_ram, 0x80000);
	pcm->frames = pcm->calls = 0; pcm->reenter = 0;
	next_cycle = saved_cycle + 256u * 768u; psxRegs.cycle = next_cycle;
	assert(!pcsx_pico_spu_flush(next_cycle));
	expected_frames = pcm->frames; memcpy(expected, pcm->samples, expected_frames * 4u);
	reg16(0x1f801c00, 0); reg16(0x1f801c02, 0); memset(spu_ram, 0, 0x80000);
	memcpy(spu_ram, saved_ram, 0x80000); psxRegs.cycle = saved_cycle;
	assert(SPU_freeze(0, state, &spu_ram, extra, saved_cycle) == 1);
	pcm->frames = pcm->calls = 0; psxRegs.cycle = next_cycle;
	assert(!pcsx_pico_spu_flush(next_cycle));
	assert(pcm->frames == expected_frames && !memcmp(expected, pcm->samples, expected_frames * 4u));
	psxRegs.interrupt |= (1u << PSXINT_SPUDMA) | (1u << PSXINT_SPU_IRQ) | (1u << PSXINT_SPU_UPDATE);
	HW_DMA4_CHCR |= SWAP32(0x01000000u);
	HW_DMA_ICR |= SWAP32((1u << 28) | (1u << 26)); /* DMA4 plus an unrelated DMA2 flag */
	assert(!pcsx_pico_spu_close() && !pcsx_pico_spu_close());
	assert(!(psxMemRead32(&psxRegs, 0x1f8010c8) & 0x01000000u));
	assert(!(psxMemRead32(&psxRegs, 0x1f8010f4) & (1u << 28)));
	assert(psxMemRead32(&psxRegs, 0x1f8010f4) & (1u << 26));
	assert(!(psxRegs.interrupt & ((1u << PSXINT_SPUDMA) | (1u << PSXINT_SPU_IRQ) | (1u << PSXINT_SPU_UPDATE))));
	assert(!SPU_async && !SPU_freeze && !SPU_writeRegister && !SPU_readDMAMem);
	assert(arena[-1] == 0xcc && arena[bytes] == 0xcc);
	assert(!pcsx_pico_timing_reset(PSX_TYPE_NTSC, 0));
	pcm->frames = pcm->calls = 0;
	psxRegs.cycle = 0xffff0000u;
	assert(!pcsx_pico_spu_open(arena, bytes, capture, pcm));
	psxRegs.cycle += 256u * 768u; assert(!pcsx_pico_spu_flush(psxRegs.cycle));
	for (unsigned i = 0; i < pcm->frames * 2; i++) assert(pcm->samples[i] == 0);
	assert(!pcsx_pico_spu_close() && arena[-1] == 0xcc && arena[bytes] == 0xcc);
	printf("PCSX real SPU ADPCM/stereo, DMA4/6, RAM IRQ and state replay passed: %u nonzero frames, %zu workspace bytes\n", nonzero, bytes);
	free(saved_ram); free(extra); free(state); free(expected); free(pcm); free(raw);
}
