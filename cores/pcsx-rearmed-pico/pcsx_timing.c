/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "pcsx_timing.h"
#include "pcsx_spu.h"
#include "pcsx_gpu.h"
#include "pcsx_io.h"
#include "pcsx_cd.h"
#include "r3000a.h"
#include "psxmem.h"
#include "psxcounters.h"
#include "psxevents.h"
#include "mdec.h"
#include "pcsx_memory.h"
#include "pcsx_runtime.h"
#include "pcsx_bios.h"
#include "pcsx_state.h"

size_t pcsx_backend_timer_state_bytes(void);
int pcsx_backend_timer_capture(void *, const struct pcsx_pico_timing_context *);
int pcsx_backend_timer_state_check(const void *, size_t, const struct pcsx_pico_timing_context *);
int pcsx_backend_timer_state_restore(const void *, size_t, const struct pcsx_pico_timing_context *);
int pcsx_backend_timer_overlaps(const void *, size_t);
static int state_busy;
static int state_blocked(void)
{
	return state_busy || pcsx_pico_runtime_busy() || pcsx_pico_cd_busy() ||
		pcsx_pico_gpu_state() == PCSX_GPU_TRANSITION || pcsx_pico_spu_state() == PCSX_SPU_TRANSITION ||
		pcsx_pico_bios_state() == PCSX_BIOS_TRANSITION || psxRegs.cpuInRecursion;
}
int pcsx_pico_timing_overlaps(const void *ptr, size_t bytes)
{
	uintptr_t x = (uintptr_t)ptr, y = (uintptr_t)&state_busy;
	return (bytes && (x <= y ? y - x < bytes : x - y < sizeof(state_busy))) ||
		pcsx_backend_timer_overlaps(ptr, bytes);
}
static int current_context(struct pcsx_pico_timing_context *c)
{
	int fractional = Config.FractionalFramerate;
	if (Config.PsxType > 1 || fractional < -1 || fractional > 1 ||
		(fractional == -1 && Config.hacks.fractional_Framerate > 1)) return -1;
	c->cycle = psxRegs.cycle; c->region = Config.PsxType;
	c->fractional = fractional < 0 ? Config.hacks.fractional_Framerate : fractional;
	c->frame = frame_counter; c->next_counter = psxRegs.psxNextCounter;
	c->next_counter_start = psxRegs.psxNextsCounter; c->root_event = psxRegs.event_cycles[PSXINT_RCNT];
	c->root_pending = !!(psxRegs.interrupt & (1u << PSXINT_RCNT));
	return 0;
}

static int ready(void)
{
	return psxCpu == &psxInt && psxRegs.ptrs.psxM && psxRegs.ptrs.psxH &&
		psxRegs.ptrs.psxR && psxRegs.ptrs.memRLUT && psxRegs.ptrs.memWLUT;
}
size_t pcsx_pico_timing_snapshot_bytes(void) { return pcsx_backend_timer_state_bytes(); }
int pcsx_pico_timing_snapshot_capture(void *token)
{
	struct pcsx_pico_timing_context context;
	if (state_blocked()) return PCSX_TIMING_BUSY;
	if (!ready() || pcsx_pico_memory_state() != PCSX_MEMORY_OPEN || !token ||
		!pcsx_pico_state_live() || current_context(&context)) return PCSX_TIMING_ARGUMENT;
	return pcsx_backend_timer_capture(token, &context) ? PCSX_TIMING_ENGINE : PCSX_TIMING_OK;
}
int pcsx_pico_timing_snapshot_check(const void *buffer, size_t bytes,
	const struct pcsx_pico_timing_context *expected)
{
	if (!buffer || bytes != pcsx_pico_timing_snapshot_bytes() || bytes > (uintptr_t)-1 - (uintptr_t)buffer ||
		!expected || sizeof(*expected) > (uintptr_t)-1 - (uintptr_t)expected) return PCSX_TIMING_ARGUMENT;
	return pcsx_backend_timer_state_check(buffer, bytes, expected) ? PCSX_TIMING_FORMAT : PCSX_TIMING_OK;
}
int pcsx_pico_timing_snapshot_restore(const void *buffer, size_t bytes)
{
	struct pcsx_pico_timing_context context;
	void *token = NULL;
	if (state_blocked() || pcsx_pico_state_live()) return PCSX_TIMING_BUSY;
	if (!ready() || pcsx_pico_memory_state() != PCSX_MEMORY_OPEN || current_context(&context) ||
		!buffer || bytes != pcsx_pico_timing_snapshot_bytes() || bytes > (uintptr_t)-1 - (uintptr_t)buffer)
		return PCSX_TIMING_ARGUMENT;
	if (pcsx_pico_state_begin((void *)buffer, bytes, PCSX_STATE_READ, &token)) return PCSX_TIMING_ARGUMENT;
	int rc = pcsx_pico_timing_snapshot_check(buffer, bytes, &context);
	if (pcsx_pico_state_abort(token)) return PCSX_TIMING_BUSY;
	if (rc) return rc;
	state_busy = 1;
	rc = pcsx_backend_timer_state_restore(buffer, bytes, &context);
	state_busy = 0;
	return rc ? PCSX_TIMING_ENGINE : PCSX_TIMING_OK;
}

int pcsx_pico_timing_reset(unsigned region, unsigned fractional)
{
	unsigned i;
	if (!ready() || pcsx_pico_io_live() || pcsx_pico_cd_live() || region > PSX_TYPE_PAL || fractional > 1u ||
		pcsx_pico_spu_state() != PCSX_SPU_CLOSED || pcsx_pico_gpu_state() != PCSX_GPU_CLOSED) return -1;
	Config.PsxType = (u8)region;
	Config.FractionalFramerate = (s8)fractional;
	psxRegs.cycle = psxRegs.subCycle = 0;
	psxRegs.gteBusyCycle = psxRegs.muldivBusyCycle = psxRegs.gpuIdleAfter = 0;
	psxRegs.interrupt = 0;
	memset(psxRegs.intCycle, 0, sizeof(psxRegs.intCycle));
	memset(psxRegs.event_cycles, 0, sizeof(psxRegs.event_cycles));
	psxRegs.next_interupt = PSXCLK;
	psxRegs.CP0.n.Cause &= ~0x400u;
	/* The pinned init routine sets rates/deadlines but retains old modes and
	 * targets. A cold session must not inherit those or a one-shot IRQ latch. */
	for (i = 0; i < 4; i++) memset(&rcnts[i], 0, sizeof(rcnts[i]));
	frame_counter = 0;
	mdecInit();
	HW_DMA0_MADR = HW_DMA0_BCR = HW_DMA0_CHCR = 0;
	HW_DMA1_MADR = HW_DMA1_BCR = HW_DMA1_CHCR = 0;
	psxHu32ref(0x1070) = psxHu32ref(0x1074) = 0;
	psxRcntInit();
	schedule_timeslice(&psxRegs);
	return 0;
}

int pcsx_pico_timing_restore(void)
{
	unsigned i;
	if (!ready() || Config.PsxType > PSX_TYPE_PAL ||
		pcsx_pico_spu_state() == PCSX_SPU_TRANSITION || pcsx_pico_gpu_state() == PCSX_GPU_TRANSITION) return -1;
	events_restore();
	schedule_timeslice(&psxRegs);
	for (i = 0; i < PSXINT_COUNT; i++) {
		if ((psxRegs.interrupt & (1u << i)) &&
			(s32)(psxRegs.cycle - psxRegs.event_cycles[i]) >= 0) {
			psxRegs.next_interupt = psxRegs.cycle;
			break;
		}
	}
	return 0;
}
