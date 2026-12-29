/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_SATURN_NOISE_H
#define PICO_SATURN_NOISE_H
#include <stdint.h>
/* Internal SCSP initialization noise, not entropy or a hardware accuracy claim.
 * Zero selects a fixed nonzero seed. Bind before native initialization; release
 * only after checked teardown. No allocation, OS service or global libc PRNG. */
void saturn_noise_begin(uint32_t);
void saturn_noise_release(void);
uint32_t SaturnOwnedNoise(void);
/* Native probe of the actual SCSP tables, not final overlay ABI. */
uint32_t SaturnOwnedNoiseDigest(void);
/* Current PRNG state without consuming its next value; engine guard only. */
uint32_t saturn_noise_capture(void);
/* Restore a captured PRNG state. Zero is rejected: it would freeze xorshift32
 * and is never produced by saturn_noise_begin. Engine busy guard only. */
int saturn_noise_restore(uint32_t);
#endif
