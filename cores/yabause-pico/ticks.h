/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_SATURN_TICKS_H
#define PICO_SATURN_TICKS_H
#include <stdint.h>
/* Internal native service, not overlay ABI. The callback writes monotonic
 * microseconds and returns zero on success. Sample only at guarded entry,
 * never from a guest/backend timing loop. NULL selects owned virtual time. */
void saturn_ticks_bind(void *,int (*)(void *,uint64_t *));
int saturn_ticks_sample(void);
int saturn_ticks_fault(void);
void saturn_ticks_frame(unsigned);
void saturn_ticks_release(void);
uint64_t SaturnOwnedTicks(void);
/* Read-only internal capture: fraction, sampled flag, external-source flag.
 * Callback/context are process bindings and are never serialized. */
void saturn_ticks_capture(uint64_t *,uint32_t [3]);
#endif
