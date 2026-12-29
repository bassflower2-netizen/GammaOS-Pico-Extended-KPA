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
/* Staged restore support (P2): decode the pressed-bit mask from a Saturn
 * digital-pad wire word (bits 8..10 are reserved and remain high). Pure. */
uint16_t saturn_pad_wire_decode(uint16_t wire);
/* Re-publish `pressed` on a connected, non-faulted port, using the same wire
 * encoding as sampling. Returns -1 without touching the record for an
 * invalid/unconnected/faulted port or bits outside SATURN_PAD_ALL. */
int saturn_pad_restore_pressed(unsigned port, uint16_t pressed);
/* 1 connected, 0 not connected, -1 invalid port. */
int saturn_pad_connected(unsigned port);
/* Decode both live PortData records into pressed masks and a connected
 * mask. Returns -1 if either record violates the wire invariants that
 * publish() guarantees (offset 0; unplugged: size 1, 0xf0, zero tail;
 * plugged: size 4, 0xf1, second byte 0x02, reserved bits 8..10 high),
 * so a tampered record can never be mistaken for a valid capture. */
int saturn_pad_capture(uint16_t pressed[2], unsigned *connected_mask);
void saturn_pad_release(void);
#endif
