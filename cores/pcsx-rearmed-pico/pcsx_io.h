/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_PCSX_IO_H
#define PICO_PCSX_IO_H
#include <stddef.h>
#include <stdint.h>

#define PCSX_CARD_BYTES (128u * 1024u)
/* Parked owned CPU and production state write token. Captures frontend card/
 * pad metadata and both raw card arrays; actual SIO/pad protocol is separate. */
int pcsx_pico_io_capture(void *token);
enum { PCSX_IO_OK = 0, PCSX_IO_ARGUMENT = -1, PCSX_IO_BUSY = -2, PCSX_IO_DIRTY = -3 };
/* Parked, exclusively owned CPU required for all calls. No host callbacks,
 * allocations or disk access occur here. Ports are zero based. Only digital
 * pads are exposed; buttons use active-high native PS1 bits (select bit 0,
 * start 3, d-pad 4..7, L2/R2/L1/R1 8..11, triangle/circle/cross/square 12..15).
 * Enabled card slots copy exactly CARD_BYTES; NULL explicitly formats a new
 * card. Disabled slots require NULL. A failed SD read must never become NULL. */
int pcsx_pico_io_open(const void *card1, const void *card2, size_t bytes, unsigned enabled);
int pcsx_pico_io_live(void);
int pcsx_pico_pad_set(unsigned port, uint16_t buttons, unsigned connected);
unsigned pcsx_pico_card_dirty(void);
/* Snapshot into disjoint caller storage, write it while CPU is parked, then
 * acknowledge that revision ONLY on successful persistence. New writes make
 * old acknowledgements stale. Failed writes leave the dirty revision intact. */
int pcsx_pico_card_copy(unsigned slot, void *dst, size_t bytes, uint64_t *revision);
int pcsx_pico_card_ack(unsigned slot, uint64_t revision);
/* Default close rejects unsaved changes; discard=1 is an explicit error/cancel
 * path, never an implicit successful save. Cancels only SIO work/IRQ state. */
int pcsx_pico_io_close(unsigned discard);
#endif
