/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_PCSX_CPU_H
#define PICO_PCSX_CPU_H
#include <stddef.h>
enum { PCSX_CPU_OK = 0, PCSX_CPU_ARGUMENT = -1, PCSX_CPU_BUSY = -2,
	PCSX_CPU_ENGINE = -3, PCSX_CPU_FORMAT = -4 };
/* Same-build native CPU prefix (ending before ptrs), actual PcsxConfig and
 * frame counter. No host pointers, cache bytes or device state in this span. */
size_t pcsx_pico_cpu_snapshot_bytes(void);
/* Pure, unaligned-safe inspection; does not consult the live CPU/Config,
 * rebind native dispatch or authorize a complete machine/external-file load.
 * Delay loads must already be flushed by the real BEFORE_SAVE notification. */
int pcsx_pico_cpu_snapshot_check(const void *buffer, size_t bytes);
/* Parked owned HLE interpreter and active WRITE lease. Caller normalizes the
 * CPU first. Rejects unapplied Config/native fetch/execute bindings, recursive
 * HLE and callbacks before writing any prefix. Does not execute or rebind. */
int pcsx_pico_cpu_capture(void *token);
#endif
