/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_PCSX_STATE_H
#define PICO_PCSX_STATE_H
#include <stddef.h>
#define PCSX_STATE_MAX_BYTES (32u * 1024u * 1024u)
enum { PCSX_STATE_READ = 0, PCSX_STATE_WRITE = 1 };
enum { PCSX_STATE_OK = 0, PCSX_STATE_ARGUMENT = -1, PCSX_STATE_BUSY = -2,
	PCSX_STATE_BOUNDS = -3, PCSX_STATE_TRAILING = -4 };
/* One parked exclusively owned interpreter. Caller supplies a disjoint buffer;
 * read bytes must have been produced by this exact backend and validated by
 * the future state container. This is bounded transport, NOT an external state
 * parser or a complete machine save/load entry. No allocation, files or zlib.
 * Successful begin publishes a token for the actual SaveFuncs freeze calls.
 * Token and buffer stay valid until finish/abort; tokens must never be reused.
 * Component freeze routines ignore short returns: always check finish. A read
 * failure may leave partial backend mutation; discard/cold-reset that machine.
 * A failed write must never be published as a save file. */
int pcsx_pico_state_begin(void *buffer, size_t bytes, unsigned mode, void **token);
/* Reads must consume the exact supplied span. Writes return their high-water
 * length, including checked in-place backpatches. Failure preserves *bytes.
 * Bounds/direction/alias/seek errors latch until finish/abort releases the lease. */
int pcsx_pico_state_finish(void *token, size_t *bytes);
int pcsx_pico_state_abort(void *token);
int pcsx_pico_state_live(void);
/* Admit writable participant scratch during an active transaction. Rejects
 * overlap with the entire bound stream, live arenas or provider metadata;
 * does not transfer bytes or change the transaction's sticky error/position. */
int pcsx_pico_state_scratch(void *buffer, size_t bytes);
#endif
