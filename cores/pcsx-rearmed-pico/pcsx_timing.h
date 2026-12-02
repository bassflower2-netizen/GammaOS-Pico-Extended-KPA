/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_PCSX_TIMING_H
#define PICO_PCSX_TIMING_H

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
