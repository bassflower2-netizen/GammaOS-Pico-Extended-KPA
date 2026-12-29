/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "noise.h"
static uint32_t state;
void saturn_noise_begin(uint32_t seed) {state=seed?seed:UINT32_C(0x53435350);}
uint32_t SaturnOwnedNoise(void)
{
    /* xorshift32: unsigned shifts/wrap are identical on ARM32 and host. */
    uint32_t x=state;x^=x<<13;x^=x>>17;x^=x<<5;state=x;return x;
}
void saturn_noise_release(void) {state=0;}

uint32_t saturn_noise_capture(void) {return state;}
int saturn_noise_restore(uint32_t value)
{
    if(value==0)return -1;
    state=value;return 0;
}
