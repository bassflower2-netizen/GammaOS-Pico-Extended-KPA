/* SPDX-License-Identifier: GPL-2.0-or-later
 * Original MIPS timer program; real CPU/MMIO/root counters/IRQ dispatcher.
 * Actual GPU/SPU callbacks deliver rendered frames and silent samples. */
#include "pcsx_exe.h"
#include "pcsx_timing.h"
#include "pcsx_spu.h"
#include "pcsx_gpu.h"
#include "probe_services.h"
#include "../../emu/gba/fat_wr.h"
#include "r3000a.h"
#include "psxmem.h"
#include "psxevents.h"
#include "psxcounters.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ISTAT 0x1f801070u
#define IMASK 0x1f801074u
#define COUNT 0x1f801100u
#define MODE 0x1f801104u
#define TARGET 0x1f801108u

static void put32(uint8_t *p, uint32_t v)
{
	p[0] = (u8)v; p[1] = (u8)(v >> 8); p[2] = (u8)(v >> 16); p[3] = (u8)(v >> 24);
}

static void timer_program(fat_vol *vol, fat_file *file, unsigned mask)
{
	uint8_t data[PS1_EXE_HEADER_BYTES + 512u] = {0};
	const u32 ops[] = {
		0x3c081f80u, /* lui t0, 0x1f80 */
		0x34090000u | mask,
		0xad091074u, /* sw t1, IMASK */
		0x340a0058u, /* target reset + target IRQ + repeat */
		0xad0a1104u, /* sw t2, MODE */
		0x340b0040u, /* target 64 CPU clocks */
		0xad0b1108u, /* sw t3, TARGET */
		0xad001100u, /* sw zero, COUNT */
		0x340c0401u, /* IEc + interrupt mask bit 10 */
		0x408c6000u, /* mtc0 t4, SR */
		0x25ad0001u, /* loop: addiu t5, t5, 1 */
		0x1000fffeu, /* beq zero, zero, loop */
		0x00000000u
	};
	unsigned i;
	memcpy(data, "PS-X EXE", 8);
	put32(data + 0x10, 0x80010000u); put32(data + 0x18, 0x80010000u);
	put32(data + 0x1c, 512u);
	for (i = 0; i < sizeof(ops) / sizeof(ops[0]); i++)
		put32(data + PS1_EXE_HEADER_BYTES + i * 4, ops[i]);
	assert(!fat_wr_put(vol, "/roms/ps1", "TIMER.EXE", data, sizeof(data)));
	assert(!fat_open(vol, "/roms/ps1/TIMER.EXE", file));
}

static void install_handler(void)
{
	const u32 ops[] = {
		0x3c1a8001u, /* lui k0, 0x8001 */
		0x341bbeefu, /* ori k1, zero, marker */
		0xaf5b0108u, /* sw k1, 0x108(k0) */
		0x3c081f80u, /* lui t0, 0x1f80 */
		0xad001104u, /* disable timer IRQ */
		0xad001070u, /* acknowledge I_STAT */
		0x401b7000u, /* mfc0 k1, EPC */
		0x00000000u, /* load delay */
		0x03600008u, /* jr k1 */
		0x42000010u  /* rfe in delay slot */
	};
	unsigned i;
	for (i = 0; i < sizeof(ops) / sizeof(ops[0]); i++)
		put32(psxRegs.ptrs.psxM + 0x80 + i * 4, ops[i]);
}

static void irq_program_test(fat_vol *vol, unsigned initial_mask)
{
	fat_file file;
	unsigned blocks = 0;
	timer_program(vol, &file, initial_mask);
	Config.PreciseExceptions = 1; Config.icache_emulation = 0;
	assert(!pcsx_pico_boot_exe(&file, PSX_TYPE_NTSC, 0));
	install_handler();
	assert(!(psxMemRead32(&psxRegs, ISTAT) | psxMemRead32(&psxRegs, IMASK)));
	if (!initial_mask) {
		while (psxRegs.cycle < 300 && blocks++ < 100)
			psxInt.ExecuteBlock(&psxRegs, EXEC_CALLER_OTHER);
		assert(psxRegs.cycle >= 300 && psxRegs.pc == 0x80010028u);
		assert(psxMemRead32(&psxRegs, ISTAT) & 0x10);
		assert(!(psxRegs.CP0.n.Cause & 0x400));
		psxMemWrite32(&psxRegs, IMASK, 0x10);
		assert(psxRegs.interrupt & (1u << PSXINT_NEWDRC_CHECK));
		assert(psxRegs.event_cycles[PSXINT_NEWDRC_CHECK] - psxRegs.cycle == 1u);
		/* The interpreter may still hold an already-due global deadline. */
		assert((s32)(psxRegs.next_interupt - psxRegs.cycle) <= 1);
	}
	blocks = 0;
	while (psxRegs.pc != 0x80000080u && blocks++ < 100)
		psxInt.ExecuteBlock(&psxRegs, EXEC_CALLER_OTHER);
	assert(psxRegs.pc == 0x80000080u);
	assert(psxRegs.CP0.n.EPC == 0x80010028u);
	assert((psxRegs.CP0.n.Cause & 0x8000007cu) == 0);
	assert((psxRegs.CP0.n.SR & 0x401) == 0x400);
	assert(psxMemRead32(&psxRegs, ISTAT) & 0x10);
	psxInt.ExecuteBlock(&psxRegs, EXEC_CALLER_OTHER);
	assert(psxRegs.pc == 0x80010028u && psxMu32(0x10108u) == 0xbeef);
	assert((psxRegs.CP0.n.SR & 0x401) == 0x401);
	assert(!(psxMemRead32(&psxRegs, ISTAT) & 0x10));
	assert(!(psxRegs.CP0.n.Cause & 0x400));
	assert(psxMemRead32(&psxRegs, IMASK) == 0x10);
	/* A new cold boot must discard every old mode/target and IRQ latch. */
	assert(!pcsx_pico_boot_exe(&file, PSX_TYPE_PAL, 0));
	assert(rcnts[0].mode == 0 && rcnts[0].target == 0 && rcnts[0].irqState == 0);
	assert(!(psxMemRead32(&psxRegs, ISTAT) | psxMemRead32(&psxRegs, IMASK)));
	printf("PCSX real MMIO timer IRQ/ack/RFE passed (initial mask=%02x)\n", initial_mask);
}

static void one_shot_and_restore_test(void)
{
	psxRegisters saved;
	Rcnt saved_counters[4];
	u32 deadline;
	assert(!pcsx_pico_timing_reset(PSX_TYPE_NTSC, 0));
	psxRegs.CP0.n.SR &= ~1u;
	psxMemWrite16(&psxRegs, MODE, 0x18); /* one-shot target IRQ, reset at target */
	psxMemWrite16(&psxRegs, TARGET, 32);
	psxMemWrite16(&psxRegs, COUNT, 0);
	psxRegs.cycle = 32; gen_interupt(&psxRegs.CP0);
	assert(psxMemRead16(&psxRegs, ISTAT) & 0x10);
	assert(psxMemRead16(&psxRegs, MODE) & 0x800);
	assert(!(psxMemRead16(&psxRegs, MODE) & 0x800)); /* read clears target flag */
	psxMemWrite16(&psxRegs, ISTAT, 0);
	psxRegs.cycle = 64; gen_interupt(&psxRegs.CP0);
	assert(!(psxMemRead16(&psxRegs, ISTAT) & 0x10)); /* one-shot remains latched */
	psxMemWrite16(&psxRegs, MODE, 0x58); /* repeated IRQs */
	psxMemWrite16(&psxRegs, COUNT, 0);
	saved = psxRegs; memcpy(saved_counters, rcnts, sizeof(saved_counters));
	deadline = psxRegs.next_interupt;
	assert(deadline == 96);
	psxRegs.cycle = deadline; gen_interupt(&psxRegs.CP0);
	assert(psxMemRead16(&psxRegs, ISTAT) & 0x10);
	psxMemWrite16(&psxRegs, ISTAT, 0);
	psxRegs = saved; memcpy(rcnts, saved_counters, sizeof(saved_counters));
	memset(psxRegs.event_cycles, 0, sizeof(psxRegs.event_cycles));
	psxRegs.next_interupt = 0;
	assert(!pcsx_pico_timing_restore() && psxRegs.next_interupt == deadline);
	psxRegs.cycle = deadline; gen_interupt(&psxRegs.CP0);
	assert(psxMemRead16(&psxRegs, ISTAT) & 0x10);
	/* An overdue event and unknown event bits must not postpone resumption. */
	psxRegs.interrupt |= (1u << PSXINT_NEWDRC_CHECK) | (1u << 31);
	psxRegs.intCycle[PSXINT_NEWDRC_CHECK].sCycle = psxRegs.cycle - 4;
	psxRegs.intCycle[PSXINT_NEWDRC_CHECK].cycle = 1;
	assert(!pcsx_pico_timing_restore());
	assert(psxRegs.next_interupt == psxRegs.cycle && !(psxRegs.interrupt & (1u << 31)));
	gen_interupt(&psxRegs.CP0);
	assert(!(psxRegs.interrupt & (1u << PSXINT_NEWDRC_CHECK)));
	/* Repeat the scheduling boundary across the 32-bit emulated clock wrap. */
	assert(!pcsx_pico_timing_reset(PSX_TYPE_NTSC, 0));
	psxRegs.cycle = 0xfffffff0u;
	for (unsigned i = 0; i < 4; i++) rcnts[i].cycleStart = psxRegs.cycle;
	psxMemWrite32(&psxRegs, MODE, 0x58);
	psxMemWrite32(&psxRegs, TARGET, 32);
	assert(!pcsx_pico_timing_restore() && psxRegs.next_interupt == 0x10u);
	psxRegs.cycle = 0x10; gen_interupt(&psxRegs.CP0);
	assert(psxMemRead32(&psxRegs, ISTAT) & 0x10);
	puts("PCSX one-shot/repeat, event restore and 32-bit clock wrap passed");
}

struct silent_pcm { unsigned calls, frames, cycle; };
static void raster_output(void *ctx, const struct pcsx_pico_frame *frame)
{
	unsigned *calls = ctx;
	assert(frame && frame->w && frame->h && frame->output_w <= 1024 && frame->output_h <= 512);
	(*calls)++;
}
static void silent_output(void *ctx, const int16_t *data, unsigned frames)
{
	struct silent_pcm *p = ctx;
	assert(data && frames && frames <= 8192);
	for (unsigned i = 0; i < frames * 2; i++) assert(data[i] == 0);
	p->calls++; p->frames += frames; p->cycle = psxRegs.cycle;
}
static void raster_clock_test(unsigned region, unsigned fractional)
{
	u32 frame_cycles, start;
	size_t bytes = pcsx_pico_spu_bytes();
	uint8_t *raw = malloc(bytes + 15u);
	struct silent_pcm pcm = {0};
	size_t gpu_bytes = pcsx_pico_gpu_bytes();
	uint8_t *gpu_raw = malloc(gpu_bytes + 63u);
	unsigned video_calls = 0;
	assert(raw && gpu_raw);
	assert(!pcsx_pico_timing_reset(region, fractional));
	assert(!pcsx_pico_spu_open((void *)(((uintptr_t)raw + 15u) & ~(uintptr_t)15u), bytes, silent_output, &pcm));
	assert(!pcsx_pico_gpu_open((void *)(((uintptr_t)gpu_raw + 63u) & ~(uintptr_t)63u), gpu_bytes, raster_output, &video_calls));
	GPU_writeStatus(0x03000000u);
	GPU_writeData(0xe3000000u); GPU_writeData(0xe407ffffu);
	pcsx_probe_allow_frames(1);
	frame_cycles = (u32)(PSXCLK / psxGetFps());
	if (fractional) assert(frame_cycles > PSXCLK / (region ? 50u : 60u));
	else assert(frame_cycles == PSXCLK / (region ? 50u : 60u));
	for (unsigned frame = 0; frame < 2; frame++) {
		unsigned old_calls = video_calls;
		GPU_writeData(0x020000ffu); GPU_writeData(0); GPU_writeData(0x00100010u);
		start = rcnts[3].cycleStart;
		psxRegs.cycle = start + rcnts[3].cycle;
		gen_interupt(&psxRegs.CP0);
		assert(hSyncCount == 240 && (psxMemRead32(&psxRegs, ISTAT) & 1));
		assert(video_calls == old_calls + 1);
		assert(pcm.calls == frame + 1 && pcm.cycle == psxRegs.cycle);
		assert((s32)(pcm.frames * 768u - pcm.cycle) >= -768);
		assert((s32)(pcm.frames * 768u - pcm.cycle) <= 768);
		psxRegs.cycle = start + rcnts[3].cycle;
		gen_interupt(&psxRegs.CP0);
		assert(hSyncCount == 0 && frame_counter == frame + 1);
		assert(pcsx_probe_frame_counts.updates == frame + 1);
		assert(rcnts[3].cycleStart - start == frame_cycles);
	}
	assert(!pcsx_pico_gpu_close() && !pcsx_pico_spu_close()); free(gpu_raw); free(raw);
	pcsx_probe_allow_frames(0);
	printf("PCSX raster clock callback schedule passed (PAL=%u fractional=%u)\n", region, fractional);
}

void pcsx_probe_timing_test(fat_vol *vol)
{
	irq_program_test(vol, 0x10); irq_program_test(vol, 0);
	one_shot_and_restore_test();
	for (unsigned region = 0; region < 2; region++)
		for (unsigned fractional = 0; fractional < 2; fractional++)
			raster_clock_test(region, fractional);
}
