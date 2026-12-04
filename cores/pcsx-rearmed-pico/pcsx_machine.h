/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_PCSX_MACHINE_H
#define PICO_PCSX_MACHINE_H
enum { PCSX_MACHINE_OK = 0, PCSX_MACHINE_ARGUMENT = -1, PCSX_MACHINE_BUSY = -2,
	PCSX_MACHINE_DIRTY = -3, PCSX_MACHINE_ENGINE = -4 };
/* Exclusive parked interpreter owner. Preflight every callback/transaction and
 * exact CPU map before detaching anything. Normal exit rejects dirty cards;
 * discard=1 is an explicit cancellation/fatal-recovery path, never a save.
 * Closes runtime/CD/cards/GPU/SPU/HLE before releasing and clearing owned memory.
 * No allocation, disk access, user callback or guest execution. Idempotent after
 * complete close. ENGINE means cleanup was incomplete: keep all arenas owned
 * and finish cleanup before reuse. This does not reset or reopen a machine. */
int pcsx_pico_machine_close(unsigned discard);
#endif
