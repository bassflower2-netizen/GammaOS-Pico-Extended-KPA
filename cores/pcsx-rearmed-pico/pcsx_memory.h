/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_PCSX_MEMORY_H
#define PICO_PCSX_MEMORY_H
#include <stddef.h>
#include <stdint.h>
enum { PCSX_MEMORY_OK = 0, PCSX_MEMORY_ARGUMENT = -1, PCSX_MEMORY_BUSY = -2, PCSX_MEMORY_ENGINE = -3 };
enum { PCSX_MEMORY_CLOSED = 0, PCSX_MEMORY_OPEN, PCSX_MEMORY_TRANSITION };
/* Cold, parked interpreter memory: RAM+PIO, hardware/scratch, generated HLE ROM
 * and both actual address LUTs. No heap/OS mapping or desktop BIOS file path.
 * bytes() reflects this build's pointer width. Caller supplies a disjoint,
 * 64-byte aligned arena and keeps its used prefix alive until successful close.
 * Open preflights the whole plan before clearing it. Invalid arguments preserve
 * memory/registers/config; an engine failure clears the staged arena.
 * CPU execution and all APIs remain single-owner; KPA admission comes later. */
size_t pcsx_pico_memory_bytes(void);
int pcsx_pico_memory_state(void);
/* Current native pointers must still name this owner's exact arena/LUT plan. */
int pcsx_pico_memory_bound(void);
int pcsx_pico_memory_open(void *arena, size_t bytes);
/* Close runtime callbacks, CD, SIO, GPU, SPU and HLE first. Close stops interpreter deadlines,
 * detaches every pointer and clears the used arena; repeated close is harmless.
 * Callers must park the CPU before closing; this API cannot join a running CPU. */
int pcsx_pico_memory_close(void);
int pcsx_pico_memory_overlaps(const void *ptr, size_t bytes);
#endif
