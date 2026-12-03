/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_PCSX_BIOS_H
#define PICO_PCSX_BIOS_H
/* Parked ready HLE, active production state write token. Captures metadata
 * without using psxBiosFreeze's temporary writes into the live ROM. */
int pcsx_pico_bios_capture(void *token);
#include <stddef.h>

enum { PCSX_BIOS_OK = 0, PCSX_BIOS_ARGUMENT = -1, PCSX_BIOS_BUSY = -2, PCSX_BIOS_ENGINE = -3 };
enum { PCSX_BIOS_FORMAT = -4 };
enum { PCSX_BIOS_CLOSED = 0, PCSX_BIOS_PREPARED = 1, PCSX_BIOS_READY = 2, PCSX_BIOS_TRANSITION = 3 };

/* Exact same-build tagged service metadata, including bounded guest strtok
 * continuation and actual branch history; no RAM/ROM or host pointers.
 * Inspection accepts unaligned bytes and never touches live device state. */
size_t pcsx_pico_bios_snapshot_bytes(void);
int pcsx_pico_bios_snapshot_check(const void *buffer, size_t bytes);
/* Parked owned ready HLE after whole-container validation and restoration of
 * CPU/RAM/cards by the future coordinator. Reject active callbacks, recursive
 * HLE CPU calls, overlapping live arenas and any active state transaction.
 * No guest execution, events, callbacks, RAM/ROM writes or font initialization.
 * This is a component restore, not permission to load external state files. */
int pcsx_pico_bios_snapshot_restore(const void *buffer, size_t bytes);

/* Cold HLE initialization for an initialized, exclusively owned parked CPU.
 * Requires closed GPU/SPU/SIO/CD. Clears CPU/RAM/ROM/clock state; load the EXE AFTER
 * boot_state. The 16-byte aligned, disjoint font scratch is leased only for
 * prepare() and may then be reused for a device workspace. No BIOS file is read.
 * Invalid arguments do not mutate the machine; an engine failure requires a
 * fresh cold prepare. CD, controller and memory-card providers remain separate. */
size_t pcsx_pico_bios_bytes(void);
int pcsx_pico_bios_state(void);
int pcsx_pico_bios_prepare(void *scratch, size_t bytes, unsigned region, unsigned fractional);

/* Call after opening GPU AND SPU, before pcsx_pico_load_exe(). Installs actual
 * HLE boot register/device defaults. Repeated calls and output reentry reject. */
int pcsx_pico_bios_boot_state(void);

/* Park CPU and close CD/SIO/GPU/SPU first. Releases HLE mode, never device storage. */
int pcsx_pico_bios_close(void);
#endif
