/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_PCSX_RUNTIME_H
#define PICO_PCSX_RUNTIME_H
#include <stddef.h>
#define PCSX_RUNTIME_LOG_BYTES 256u
#define PCSX_RUNTIME_STOP 0xf2u
enum { PCSX_RUNTIME_OK = 0, PCSX_RUNTIME_ARGUMENT = -1, PCSX_RUNTIME_BUSY = -2,
	PCSX_RUNTIME_UNBOUND = -3, PCSX_RUNTIME_REENTRY = -4, PCSX_RUNTIME_LIFECYCLE = -5 };
typedef void (*pcsx_pico_frame_fn)(void *ctx, unsigned frame, unsigned cycle);
typedef void (*pcsx_pico_log_fn)(void *ctx, unsigned message, const char *text, size_t bytes);
/* Parked owned interpreter memory required. Bind the real EmuUpdate notice,
 * with an optional synchronous diagnostic sink. Both callbacks must consume/
 * copy their view before returning and keep ctx alive until successful close.
 * This is frontend signaling, not a hardware output driver or CPU frame loop.
 * HLE debug stdin/stdout is still unsupported: keep its Config flags zero.
 * No allocation, I/O thread, filesystem access or terminal reads occur here. */
int pcsx_pico_runtime_open(pcsx_pico_frame_fn frame, pcsx_pico_log_fn log, void *ctx);
int pcsx_pico_runtime_close(void);
int pcsx_pico_runtime_live(void);
/* Read-only admission check for parked state transport; does not lease CPU execution. */
int pcsx_pico_runtime_busy(void);
/* Missing/reentrant frame delivery stops the interpreter with STOP. The fault
 * latches through subsequent notices and close until a successful new bind;
 * rebinding does not clear CPU stop or recover old execution state. */
int pcsx_pico_runtime_error(void);
/* Internal native legacy-entry fault: latch the first error and stop without
 * callbacks or guest/device/arena mutation. Explicit worker APIs report status. */
void pcsx_pico_runtime_legacy_stop(void);
#endif
