/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_PCSX_TIMING_H
#define PICO_PCSX_TIMING_H
#include <stddef.h>
#include <stdint.h>

/* Numeric saved-CPU context. Fractional is the effective 0/1 choice, including
 * Config's inherited setting. All arithmetic uses the native 32-bit clock. */
struct pcsx_pico_timing_context {
	uint32_t cycle, region, fractional, frame;
	uint32_t next_counter, next_counter_start, root_event, root_pending;
};
enum { PCSX_TIMING_OK = 0, PCSX_TIMING_ARGUMENT = -1, PCSX_TIMING_BUSY = -2,
	PCSX_TIMING_FORMAT = -3, PCSX_TIMING_ENGINE = -4 };
size_t pcsx_pico_timing_snapshot_bytes(void);
int pcsx_pico_timing_snapshot_capture(void *token);
/* Pure inspection against independently supplied saved CPU/Config/frame
 * context, not live globals. Unaligned records are accepted. */
int pcsx_pico_timing_snapshot_check(const void *buffer, size_t bytes,
	const struct pcsx_pico_timing_context *expected);
/* Parked owned component only, with CPU/Config/frame/HW already restored.
 * Assigns actual counters/HSync/private raster progress without recomputing
 * deadlines, dispatching events, output, or writing CPU/Config/frame/HW.
 * No complete-machine or arbitrary external-state loading permission. */
int pcsx_pico_timing_snapshot_restore(const void *buffer, size_t bytes);
int pcsx_pico_timing_overlaps(const void *ptr, size_t bytes);

/* Requires an initialized, parked interpreter and closed GPU/SPU/SIO/CD. Reset timer/IRQ
 * clock domain and MDEC/DMA0/1 for NTSC (0) or PAL (1), fractional timing off/on (0/1).
 * Does not initialize the BIOS, GPU, SPU, CD or controller backends. */
int pcsx_pico_timing_reset(unsigned region, unsigned fractional);

/* Rebuild deadlines after the caller restores valid CPU/counter state.
 * This is not a state-file parser; an already due event remains immediately
 * runnable. Device backends must be restored before the CPU resumes; this
 * operation is rejected inside an active GPU/SPU transition/output callback. */
int pcsx_pico_timing_restore(void);

#endif
