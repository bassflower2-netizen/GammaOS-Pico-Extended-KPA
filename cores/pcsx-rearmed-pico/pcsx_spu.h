/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_PCSX_SPU_H
#define PICO_PCSX_SPU_H
#include <stddef.h>
#include <stdint.h>

typedef void (*pcsx_pico_pcm_fn)(void *ctx, const int16_t *stereo, unsigned frames);
enum { PCSX_SPU_OK = 0, PCSX_SPU_ARGUMENT = -1, PCSX_SPU_BUSY = -2, PCSX_SPU_ENGINE = -3 };
enum { PCSX_SPU_CLOSED = 0, PCSX_SPU_OPEN = 1, PCSX_SPU_TRANSITION = 2 };

/* Caller-owned 16-byte aligned workspace, distinct from all CPU mapper/LUT
 * allocations and GPU workspace. Calls require an initialized, owned parked CPU.
 * Output is synchronous signed stereo at 44100 Hz; consume it before return.
 * No native sound thread or OS audio driver is created. */
size_t pcsx_pico_spu_bytes(void);
int pcsx_pico_spu_state(void);
int pcsx_pico_spu_overlaps(const void *ptr, size_t bytes);
int pcsx_pico_spu_open(void *arena, size_t bytes, pcsx_pico_pcm_fn sink, void *ctx);
int pcsx_pico_spu_flush(uint32_t cycle);
struct SPUFreeze;
/* Internal snapshot participant: native header/extra scratch and a RAM view.
 * Caller supplies disjoint storage sized to the pinned plugin ABI. Sound may
 * catch up at most 1/4 second in bounded guarded blocks before capture. */
int pcsx_pico_spu_capture(struct SPUFreeze *header, uint16_t **ram, void *extra, uint32_t cycle);
/* CD must be closed before its sound device; active callbacks also reject. */
int pcsx_pico_spu_close(void);

#endif
