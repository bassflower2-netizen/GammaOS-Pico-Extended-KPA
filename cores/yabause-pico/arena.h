/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_SATURN_ARENA_H
#define PICO_SATURN_ARENA_H
#include <stddef.h>
#include <stdint.h>
struct saturn_arena_stats { size_t capacity,used,live; unsigned failed; };
enum { SATURN_ARENA_OOM=1u,SATURN_ARENA_OWNERSHIP=2u };
/* Single admitted engine, one lifetime. Free validates ownership but does not
 * recycle blocks; close releases the entire span. No system-heap fallback.
 * Internal to the native adapter; callers must not reset an admitted engine. */
int saturn_arena_begin(void *,size_t);
void saturn_arena_stats(struct saturn_arena_stats *);
void saturn_arena_release(void);
#ifdef SATURN_ARENA_TESTING
/* Native regression hook only. Refuses changes while an arena is admitted;
 * n=0 disables injection, otherwise the nth and later allocations fail. */
int saturn_arena_fail_after(size_t);
#endif
#endif
