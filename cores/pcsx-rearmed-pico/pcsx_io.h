/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_PCSX_IO_H
#define PICO_PCSX_IO_H
#include <stddef.h>
#include <stdint.h>

#define PCSX_CARD_BYTES (128u * 1024u)
/* Parked owned CPU and production state write token. Captures frontend input,
 * raw cards, revisions, actual serial cursor and digital-pad continuation. */
int pcsx_pico_io_capture(void *token);
enum { PCSX_IO_OK = 0, PCSX_IO_ARGUMENT = -1, PCSX_IO_BUSY = -2, PCSX_IO_DIRTY = -3,
	PCSX_IO_FORMAT = -4, PCSX_IO_ENGINE = -5 };
size_t pcsx_pico_io_snapshot_bytes(void);
/* Pure, unaligned-safe inspection; no admission to external state files. */
int pcsx_pico_io_snapshot_check(const void *buffer, size_t bytes);
/* Typed inspection plus the saved CPU's SIO completion delay. The pinned
 * engine uses its fixed byte clock, not the guest baud/mode registers.
 * A live serial request may already have consumed its IRQ event; inactive
 * timestamps and separately acknowledged status/I_STAT latches remain legal. */
int pcsx_pico_io_snapshot_event_check(const void *buffer, size_t bytes,
	uint32_t pending, uint32_t sio_cycles);
/* Same-build component only. Caller has already restored CPU/HW/event state.
 * Requires the same enabled slots and exactly matching SIO HW registers.
 * No events, reset, callbacks or disk writes. All enabled cards become dirty
 * with monotonic revisions, invalidating every pre-load save acknowledgement. */
int pcsx_pico_io_snapshot_restore(const void *buffer, size_t bytes);
/* Pure saved Config/card-token and serial-register/HW consistency check. */
int pcsx_pico_io_snapshot_context_check(const void *buffer, size_t bytes,
	const void *config, size_t config_bytes, const void *hw, size_t hw_bytes);
/* Current open slot mask must match the validated record; no state writes. */
int pcsx_pico_io_snapshot_bound(const void *buffer, size_t bytes);
struct pcsx_pico_io_binding { uint64_t revisions[2]; };
/* Reopened-file admission: same enabled slots, clean live cards and exact raw
 * card bytes. Refuse exhausted revisions and publish a disjoint plan with the
 * live counters. Rebase candidate counters before restore advances them; a
 * file cannot select a future ack revision. No live image/counter/ack changes. */
int pcsx_pico_io_snapshot_reopen_check(const void *, size_t, struct pcsx_pico_io_binding *);
int pcsx_pico_io_overlaps(const void *ptr, size_t bytes);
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
