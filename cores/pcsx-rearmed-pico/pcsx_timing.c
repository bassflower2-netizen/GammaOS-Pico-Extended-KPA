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

static int ready(void)
{
	return psxCpu == &psxInt && psxRegs.ptrs.psxM && psxRegs.ptrs.psxH &&
		psxRegs.ptrs.psxR && psxRegs.ptrs.memRLUT && psxRegs.ptrs.memWLUT;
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
