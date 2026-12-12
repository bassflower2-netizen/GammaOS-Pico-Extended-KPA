/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SATURN_STATE_IO_H
#define SATURN_STATE_IO_H
#include <stddef.h>
#include "lk_api.h"
#define SATURN_STATE_MAX SATURN_LK_CAPTURE_MAX
enum { SATURN_STATE_COUNT=1,SATURN_STATE_WRITE=2,SATURN_STATE_READ=3 };
/* One bounded, synchronous caller-owned stream. No allocation, native files
 * or fallback. Count mode requires NULL/zero; data modes require a valid span.
 * A fault latches and suppresses further transfers until end. */
int saturn_state_begin(unsigned,void *,size_t);
int saturn_state_end(void); /* exact cursor or -1; always retires the borrow */
int saturn_state_fault(void);
#endif
