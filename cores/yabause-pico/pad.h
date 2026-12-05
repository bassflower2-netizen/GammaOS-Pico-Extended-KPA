/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_SATURN_PAD_H
#define PICO_SATURN_PAD_H
#include <stdint.h>
#define SATURN_PERCORE_OWNED 42
enum {
    SATURN_PAD_UP=1u<<0,SATURN_PAD_DOWN=1u<<1,SATURN_PAD_LEFT=1u<<2,SATURN_PAD_RIGHT=1u<<3,
    SATURN_PAD_START=1u<<4,SATURN_PAD_A=1u<<5,SATURN_PAD_B=1u<<6,SATURN_PAD_C=1u<<7,
    SATURN_PAD_X=1u<<8,SATURN_PAD_Y=1u<<9,SATURN_PAD_Z=1u<<10,SATURN_PAD_L=1u<<11,SATURN_PAD_R=1u<<12,
    SATURN_PAD_ALL=(1u<<13)-1
};
/* Internal native service, not overlay ABI. Two positive pressed-bit masks;
 * only connected ports may have pressed bits. Callback zero means success.
 * Sampling is guarded and atomic across both ports, without allocation. */
void saturn_pad_bind(void *,int (*)(void *,uint16_t [2]),unsigned);
int saturn_pad_sample(void);
int saturn_pad_fault(void);
void saturn_pad_release(void);
#endif
