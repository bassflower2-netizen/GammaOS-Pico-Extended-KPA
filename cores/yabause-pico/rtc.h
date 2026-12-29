/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_SATURN_RTC_H
#define PICO_SATURN_RTC_H
#include <stdint.h>
#define SATURN_RTC_MAX UINT64_C(253402300799)
/* UTC seconds from 1970 through 9999. Produces the actual seven SMPC BCD
 * bytes, with Sunday=0 and a binary month nibble. No libc/timezone services.
 * Invalid input preserves output. Internal native lifecycle, not overlay ABI. */
int saturn_rtc_encode(uint64_t,unsigned char [7]);
void saturn_rtc_begin(uint64_t);
void saturn_rtc_frame(unsigned);
void saturn_rtc_release(void);
void SaturnOwnedRtc(unsigned char *);
/* Internal read-only capture under the engine busy guard; valid outputs. */
void saturn_rtc_capture(uint64_t *,uint32_t *);
/* Restore a captured pair only if it is encodable and fraction < 60000.
 * Rejection preserves the current state. Engine busy guard only. */
/* Validate a captured RTC pair without mutating state (value within
 * SATURN_RTC_MAX, subsecond below one second). Staged imports preflight
 * with this before applying any component. */
int saturn_rtc_restore_check(uint64_t,uint32_t);
int saturn_rtc_restore(uint64_t,uint32_t);
#endif
