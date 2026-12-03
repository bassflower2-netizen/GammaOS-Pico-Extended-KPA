/* SPDX-License-Identifier: GPL-2.0-or-later
 * Native same-build timer record over the pinned real Rcnt type. */
#ifndef PICO_PCSX_TIMER_STATE_LAYOUT_H
#define PICO_PCSX_TIMER_STATE_LAYOUT_H
#include "pcsx_timing.h"
#include "psxcounters.h"
#define PCSX_NATIVE_TIMER_TAG 0x31524d54u
typedef struct {
	uint32_t tag;
	struct pcsx_pico_timing_context context;
	uint32_t hsync, steps, reserved;
	Rcnt counters[4];
} PcsxNativeTimerState;
typedef char timer_context_size[(sizeof(struct pcsx_pico_timing_context) == 32) ? 1 : -1];
typedef char timer_counter_size[(sizeof(Rcnt) == 28) ? 1 : -1];
typedef char timer_state_size[(sizeof(PcsxNativeTimerState) == 160) ? 1 : -1];
#endif
