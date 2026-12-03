/* SPDX-License-Identifier: GPL-2.0-or-later
 * Original MIPS timer program; real CPU/MMIO/root counters/IRQ dispatcher.
 * Actual GPU/SPU callbacks deliver rendered frames and silent samples. */
#include "pcsx_exe.h"
#include "pcsx_timing.h"
#include "pcsx_state.h"
#include "timer_state_layout.h"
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

static struct pcsx_pico_timing_context timer_context(void)
{
	struct pcsx_pico_timing_context c = {
		psxRegs.cycle, Config.PsxType,
		Config.FractionalFramerate < 0 ? Config.hacks.fractional_Framerate : (u32)Config.FractionalFramerate,
		frame_counter, psxRegs.psxNextCounter, psxRegs.psxNextsCounter,
		psxRegs.event_cycles[PSXINT_RCNT], !!(psxRegs.interrupt & (1u << PSXINT_RCNT))
	};
	return c;
}
static void capture_timer(uint8_t *record)
{
	void *token = NULL; size_t used = 0;
	struct pcsx_pico_timing_context c = timer_context();
	assert(!pcsx_pico_state_begin(record, sizeof(PcsxNativeTimerState), PCSX_STATE_WRITE, &token));
	assert(!pcsx_pico_timing_snapshot_capture(token));
	assert(!pcsx_pico_state_finish(token, &used) && used == sizeof(PcsxNativeTimerState));
	assert(!pcsx_pico_timing_snapshot_check(record, used, &c));
}
static void perturb_timer(void)
{
	/* Exercise the retained real legacy loader to move the private raster
	 * step to the opposite phase. No GPU/SPU events or output run here. */
	uint8_t legacy[160]; void *token = NULL; size_t used = 0, consumed = 0;
	assert(!pcsx_pico_state_begin(legacy, sizeof(legacy), PCSX_STATE_WRITE, &token));
	assert(!psxRcntFreeze(token, 1) && !pcsx_pico_state_finish(token, &used));
	u32 phase = hSyncCount ? 0 : 240;
	memcpy(legacy + 4 * sizeof(Rcnt), &phase, sizeof(phase));
	assert(!pcsx_pico_state_begin(legacy, used, PCSX_STATE_READ, &token));
	assert(!psxRcntFreeze(token, 0) && !pcsx_pico_state_finish(token, &consumed) && consumed == used);
	psxMemWrite16(&psxRegs, MODE, 0x158);
	psxMemWrite16(&psxRegs, TARGET, 123);
	psxMemWrite16(&psxRegs, COUNT, 17);
}
static void timer_step(void)
{
	assert(psxRegs.interrupt & (1u << PSXINT_RCNT));
	if ((s32)(psxRegs.event_cycles[PSXINT_RCNT] - psxRegs.cycle) > 0)
		psxRegs.cycle = psxRegs.event_cycles[PSXINT_RCNT];
	gen_interupt(&psxRegs.CP0);
}
static void timer_case(unsigned region, unsigned fractional, unsigned index,
	unsigned mode, unsigned target, unsigned count, int wrap, int overdue, int sync_query)
{
	uint8_t raw[sizeof(PcsxNativeTimerState) + 2], replay[sizeof(PcsxNativeTimerState)];
	uint8_t golden[sizeof(PcsxNativeTimerState)], *hw = malloc(0x10000), *after_hw = malloc(0x10000);
	assert(hw && after_hw && !pcsx_pico_timing_reset(region, fractional));
	raw[0] = raw[sizeof(raw) - 1] = 0xcc;
	psxRegs.CP0.n.SR &= ~1u;
	if (wrap) {
		psxRegs.cycle = 0xfffffff0u;
		for (unsigned i = 0; i < 4; i++) rcnts[i].cycleStart = psxRegs.cycle;
	}
	unsigned reg = index * 16;
	psxMemWrite16(&psxRegs, MODE + reg, mode);
	psxMemWrite16(&psxRegs, TARGET + reg, target);
	psxMemWrite16(&psxRegs, COUNT + reg, count);
	psxMemWrite32(&psxRegs, IMASK, 0x10u << index);
	u32 original_deadline = psxRegs.event_cycles[PSXINT_RCNT];
	if (sync_query) {
		psxRegs.cycle += 2300;
		(void)psxMemRead16(&psxRegs, COUNT);
		assert(psxRegs.event_cycles[PSXINT_RCNT] == original_deadline);
	} else if (overdue) psxRegs.cycle = original_deadline + 5;
	else psxRegs.cycle += 3;
	capture_timer(raw + 1);
	psxRegisters cpu = psxRegs; PcsxConfig cfg = Config;
	unsigned saved_frame = frame_counter;
	memcpy(hw, psxRegs.ptrs.psxH, 0x10000);
	timer_step();
	if (!sync_query) assert(psxHu32(0x1070) & (0x10u << index));
	capture_timer(golden);
	psxRegisters after_cpu = psxRegs;
	memcpy(after_hw, psxRegs.ptrs.psxH, 0x10000);
	perturb_timer();
	psxRegs = cpu; memcpy(psxRegs.ptrs.psxH, hw, 0x10000); frame_counter = saved_frame;
	assert(!pcsx_pico_timing_snapshot_restore(raw + 1, sizeof(PcsxNativeTimerState)));
	assert(!memcmp(&cpu, &psxRegs, sizeof(cpu)) && !memcmp(&cfg, &Config, sizeof(cfg)));
	assert(frame_counter == saved_frame && !memcmp(hw, psxRegs.ptrs.psxH, 0x10000));
	capture_timer(replay); assert(!memcmp(raw + 1, replay, sizeof(replay)));
	timer_step(); capture_timer(replay);
	assert(!memcmp(golden, replay, sizeof(replay)) && !memcmp(&after_cpu, &psxRegs, sizeof(after_cpu)));
	assert(!memcmp(after_hw, psxRegs.ptrs.psxH, 0x10000));
	/* Load a post-IRQ one-shot latch, then repeat: a stale pre-load latch must
	 * not regenerate an IRQ; a repeated timer must still do so. */
	if (index == 0 && target == 32 && !sync_query) {
		capture_timer(raw + 1); cpu = psxRegs; memcpy(hw, psxRegs.ptrs.psxH, 0x10000);
		psxMemWrite16(&psxRegs, MODE, 0x58);
		psxRegs = cpu; memcpy(psxRegs.ptrs.psxH, hw, 0x10000);
		assert(!pcsx_pico_timing_snapshot_restore(raw + 1, sizeof(PcsxNativeTimerState)));
		psxMemWrite32(&psxRegs, ISTAT, ~(0x10u));
		timer_step();
		assert(!!(psxHu32(0x1070) & 0x10u) == !!(mode & 0x40));
	}
	assert(raw[0] == 0xcc && raw[sizeof(raw) - 1] == 0xcc);
	free(hw); free(after_hw);
	printf("PCSX typed timer IRQ/latch/rate/deadline replay passed: PAL=%u fractional=%u index=%u mode=%03x wrap=%d due=%d sync=%d\n",
		region, fractional, index, mode, wrap, overdue, sync_query);
}
static void stopped_timer_test(unsigned region, unsigned fractional, unsigned mode)
{
	uint8_t record[sizeof(PcsxNativeTimerState)], replay[sizeof(PcsxNativeTimerState)];
	assert(!pcsx_pico_timing_reset(region, fractional));
	psxRegs.CP0.n.SR &= ~1u;
	psxMemWrite16(&psxRegs, MODE + 32, mode);
	psxMemWrite16(&psxRegs, TARGET + 32, 64);
	psxMemWrite16(&psxRegs, COUNT + 32, 0xffff);
	assert(rcnts[2].rate == 0xffffffffu);
	assert((s32)(psxRegs.event_cycles[PSXINT_RCNT] - psxRegs.cycle) > 0);
	capture_timer(record);
	Rcnt stopped = rcnts[2]; psxRegisters cpu = psxRegs;
	psxMemWrite16(&psxRegs, MODE + 32, 0x258);
	psxRegs = cpu;
	assert(!pcsx_pico_timing_snapshot_restore(record, sizeof(record)));
	capture_timer(replay); assert(!memcmp(record, replay, sizeof(record)));
	psxMemWrite16(&psxRegs, MODE, 0x58); psxMemWrite16(&psxRegs, TARGET, 16);
	timer_step();
	assert((psxHu32(0x1070) & 0x50) == 0x10 && !memcmp(&stopped, &rcnts[2], sizeof(stopped)));
	psxMemWrite16(&psxRegs, MODE, 0); psxMemWrite16(&psxRegs, TARGET, 0);
	psxMemWrite16(&psxRegs, MODE + 32, 0x258);
	psxMemWrite16(&psxRegs, COUNT + 32, 0);
	timer_step();
	assert(psxHu32(0x1070) & 0x40);
	printf("PCSX stopped timer sentinel/restore/resume passed: PAL=%u fractional=%u mode=%u\n", region, fractional, mode);
}
static void reject_timer(const void *bad, size_t bytes, int rc)
{
	uint8_t before[sizeof(PcsxNativeTimerState)], after[sizeof(PcsxNativeTimerState)];
	capture_timer(before); psxRegisters cpu = psxRegs; unsigned frame = frame_counter;
	assert(pcsx_pico_timing_snapshot_restore(bad, bytes) == rc);
	capture_timer(after);
	assert(!memcmp(before, after, sizeof(before)) && !memcmp(&cpu, &psxRegs, sizeof(cpu)) && frame == frame_counter);
}
static void timer_rejection_test(void)
{
	uint8_t record[sizeof(PcsxNativeTimerState)], bad[sizeof(PcsxNativeTimerState)];
	assert(!pcsx_pico_timing_reset(0, 0)); capture_timer(record);
	/* Preserve a different, valid live counter configuration on rejection. */
	psxMemWrite16(&psxRegs, MODE, 0x158); psxMemWrite16(&psxRegs, TARGET, 400);
	PcsxNativeTimerState original; memcpy(&original, record, sizeof(original));
	const struct { size_t at; u32 value; } invalid[] = {
		{0, 0}, {offsetof(PcsxNativeTimerState, reserved), 1},
		{offsetof(PcsxNativeTimerState, hsync), 1}, {offsetof(PcsxNativeTimerState, steps), 23},
		{offsetof(PcsxNativeTimerState, context) + offsetof(struct pcsx_pico_timing_context, cycle), 1},
		{offsetof(PcsxNativeTimerState, context) + offsetof(struct pcsx_pico_timing_context, root_pending), 0},
		{offsetof(PcsxNativeTimerState, counters) + offsetof(Rcnt, rate), 0},
		{offsetof(PcsxNativeTimerState, counters) + offsetof(Rcnt, irq), 0x20},
		{offsetof(PcsxNativeTimerState, counters) + offsetof(Rcnt, counterState), 2},
		{offsetof(PcsxNativeTimerState, counters) + offsetof(Rcnt, irqState), 2},
		{offsetof(PcsxNativeTimerState, counters) + offsetof(Rcnt, cycle), 0},
		{offsetof(PcsxNativeTimerState, counters) + 3 * sizeof(Rcnt) + offsetof(Rcnt, cycle), 1}
	};
	for (unsigned i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++) {
		memcpy(bad, record, sizeof(bad)); memcpy(bad + invalid[i].at, &invalid[i].value, 4);
		assert(pcsx_pico_timing_snapshot_check(bad, sizeof(bad), &original.context) == PCSX_TIMING_FORMAT);
		reject_timer(bad, sizeof(bad), PCSX_TIMING_FORMAT);
	}
	/* Check actual rate/period and unsafe lateness against a matching
	 * independent context, rather than only testing context inequality. */
	PcsxNativeTimerState s; memcpy(&s, record, sizeof(s));
	s.context.next_counter = 100000; s.context.root_event = s.context.next_counter;
	assert(pcsx_pico_timing_snapshot_check(&s, sizeof(s), &s.context) == PCSX_TIMING_FORMAT);
	memcpy(&s, record, sizeof(s)); s.context.cycle = PSXCLK;
	assert(pcsx_pico_timing_snapshot_check(&s, sizeof(s), &s.context) == PCSX_TIMING_FORMAT);
	reject_timer(record, sizeof(record) - 1, PCSX_TIMING_ARGUMENT);
	reject_timer(rcnts, sizeof(record), PCSX_TIMING_ARGUMENT);
	reject_timer(psxRegs.ptrs.psxM, sizeof(record), PCSX_TIMING_ARGUMENT);
	void *token = NULL; size_t used = 123;
	assert(pcsx_pico_state_begin(&frame_counter, 4, PCSX_STATE_WRITE, &token) == PCSX_STATE_ARGUMENT);
	assert(pcsx_pico_state_begin(&hSyncCount, 4, PCSX_STATE_WRITE, &token) == PCSX_STATE_ARGUMENT);
	assert(!pcsx_pico_state_begin(bad, 4, PCSX_STATE_WRITE, &token));
	assert(pcsx_pico_state_scratch(rcnts, sizeof(Rcnt) * 4) == PCSX_STATE_ARGUMENT);
	assert(pcsx_pico_timing_snapshot_restore(record, sizeof(record)) == PCSX_TIMING_BUSY);
	assert(pcsx_pico_timing_snapshot_capture(token) == PCSX_TIMING_ENGINE);
	assert(pcsx_pico_state_finish(token, &used) == PCSX_STATE_BOUNDS && used == 123);
	assert(!pcsx_pico_state_begin(bad, sizeof(bad), PCSX_STATE_READ, &token));
	assert(pcsx_pico_timing_snapshot_capture(token) == PCSX_TIMING_ENGINE);
	assert(pcsx_pico_state_finish(token, &used) == PCSX_STATE_ARGUMENT);
	psxRegs.cpuInRecursion = 1;
	assert(pcsx_pico_timing_snapshot_capture(NULL) == PCSX_TIMING_BUSY);
	assert(pcsx_pico_timing_snapshot_restore(record, sizeof(record)) == PCSX_TIMING_BUSY);
	psxRegs.cpuInRecursion = 0;
	puts("PCSX typed timer malformed/context/arena/transaction/recursion rejection passed");
}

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
	assert(pcsx_pico_timing_snapshot_capture(NULL) == PCSX_TIMING_BUSY);
	assert(pcsx_pico_timing_snapshot_restore(NULL, 0) == PCSX_TIMING_BUSY);
	unsigned *calls = ctx;
	assert(frame && frame->w && frame->h && frame->output_w <= 1024 && frame->output_h <= 512);
	(*calls)++;
}
static void silent_output(void *ctx, const int16_t *data, unsigned frames)
{
	assert(pcsx_pico_timing_snapshot_capture(NULL) == PCSX_TIMING_BUSY);
	assert(pcsx_pico_timing_snapshot_restore(NULL, 0) == PCSX_TIMING_BUSY);
	struct silent_pcm *p = ctx;
	assert(data && frames && frames <= 8192);
	for (unsigned i = 0; i < frames * 2; i++) assert(data[i] == 0);
	p->calls++; p->frames += frames; p->cycle = psxRegs.cycle;
}
static void raster_clock_test(unsigned region, unsigned fractional, unsigned inherited)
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
	if (inherited) { Config.FractionalFramerate = -1; Config.hacks.fractional_Framerate = fractional; }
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
		/* Preserve the private HSync step before both raster phases. */
		uint8_t record[sizeof(PcsxNativeTimerState)], replay[sizeof(PcsxNativeTimerState)];
		capture_timer(record); psxRegisters cpu = psxRegs;
		perturb_timer(); psxRegs = cpu;
		assert(!pcsx_pico_timing_snapshot_restore(record, sizeof(record)));
		capture_timer(replay); assert(!memcmp(record, replay, sizeof(record)));
		start = rcnts[3].cycleStart;
		psxRegs.cycle = start + rcnts[3].cycle;
		gen_interupt(&psxRegs.CP0);
		assert(hSyncCount == 240 && (psxMemRead32(&psxRegs, ISTAT) & 1));
		assert(video_calls == old_calls + 1);
		assert(pcm.calls == frame + 1 && pcm.cycle == psxRegs.cycle);
		assert((s32)(pcm.frames * 768u - pcm.cycle) >= -768);
		assert((s32)(pcm.frames * 768u - pcm.cycle) <= 768);
		capture_timer(record); cpu = psxRegs;
		perturb_timer(); psxRegs = cpu;
		assert(!pcsx_pico_timing_snapshot_restore(record, sizeof(record)));
		capture_timer(replay); assert(!memcmp(record, replay, sizeof(record)));
		psxRegs.cycle = start + rcnts[3].cycle;
		gen_interupt(&psxRegs.CP0);
		assert(hSyncCount == 0 && frame_counter == frame + 1);
		assert(pcsx_probe_frame_counts.updates == frame + 1);
		assert(rcnts[3].cycleStart - start == frame_cycles);
	}
	assert(!pcsx_pico_gpu_close() && !pcsx_pico_spu_close()); free(gpu_raw); free(raw);
	pcsx_probe_allow_frames(0);
	printf("PCSX typed raster/HSync-step restore and callback schedule passed (PAL=%u fractional=%u inherited=%u)\n",
		region, fractional, inherited);
}

void pcsx_probe_timing_test(fat_vol *vol)
{
	irq_program_test(vol, 0x10); irq_program_test(vol, 0);
	one_shot_and_restore_test();
	for (unsigned region = 0; region < 2; region++) for (unsigned fractional = 0; fractional < 2; fractional++) {
		timer_case(region, fractional, 0, 0x18, 32, 0, 0, 0, 0);
		timer_case(region, fractional, 0, 0x58, 32, 0, 1, 1, 0);
		timer_case(region, fractional, 0, 0x158, 32, 0, 0, 0, 0);
		timer_case(region, fractional, 1, 0x158, 16, 0, 0, 0, 0);
		timer_case(region, fractional, 2, 0x258, 64, 0, 1, 0, 0);
		timer_case(region, fractional, 1, 0x60, 0, 0xfff0, 0, 0, 0);
		timer_case(region, fractional, 0, 3, 4000, 0, 0, 0, 1);
		stopped_timer_test(region, fractional, 1); stopped_timer_test(region, fractional, 7);
	}
	timer_rejection_test();
	for (unsigned region = 0; region < 2; region++)
		for (unsigned fractional = 0; fractional < 2; fractional++)
			for (unsigned inherited = 0; inherited < 2; inherited++)
				raster_clock_test(region, fractional, inherited);
}
