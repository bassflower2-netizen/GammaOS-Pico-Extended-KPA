/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_PCSX_CACHE_H
#define PICO_PCSX_CACHE_H
#include <stddef.h>
#define PCSX_CACHE_BYTES (256u * 5u * 4u)
enum { PCSX_CACHE_OK = 0, PCSX_CACHE_ARGUMENT = -1, PCSX_CACHE_BUSY = -2,
	PCSX_CACHE_FORMAT = -3, PCSX_CACHE_ENGINE = -4 };
/* Internal participants for a parked exclusively owned interpreter. Capture
 * writes the actual 256 tag/four-word entries through an active state token.
 * Check accepts exactly this native-endian, pointer-free layout, including
 * unaligned source bytes, and never mutates the engine. */
int pcsx_pico_cache_capture(void *token);
int pcsx_pico_cache_check(const void *buffer, size_t bytes);
/* Trusted same-build component bytes only, after complete-container validation.
 * Restore requires no active transaction/callback and disjoint source storage.
 * Apply Config and AFTER_LOAD_STATE before this call: the upstream notification
 * invalidates cache. This restores only cache, never CPU/RAM/devices or stop.
 * It is not a full snapshot loader or permission to load external state files. */
int pcsx_pico_cache_restore(const void *buffer, size_t bytes);
#endif
