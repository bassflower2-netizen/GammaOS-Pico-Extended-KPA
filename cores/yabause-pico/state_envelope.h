/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SATURN_STATE_ENVELOPE_H
#define SATURN_STATE_ENVELOPE_H
#include <stddef.h>
#include <stdint.h>

/* Pure pre-validation of the SATCAP03 capture envelope written by
 * saturn_engine_capture (engine.c). This module never touches guest,
 * worker or service state; a later import phase uses the reported offsets
 * to stage data and only then calls the owning restore entry points.
 *
 * Upstream component payloads are opaque here: their header versions are
 * checked, but payload contents stay with the pinned core's LoadState.
 * Owned chunks (CRAM/ORTC/OTIM/ONOI/OPAD/WRAM) are fully validated,
 * including cross-field consistency and encodable value ranges. */
struct saturn_state_envelope {
    uint32_t version;
    uint32_t pointer_bits;
    uint32_t cram_mib;
    size_t ortc_offset, otim_offset, onoi_offset, opad_offset, wram_offset;
};

enum saturn_state_envelope_result {
    SATURN_ENVELOPE_OK = 0,
    SATURN_ENVELOPE_ARGUMENT = -1,
    SATURN_ENVELOPE_TRUNCATED = -2,
    SATURN_ENVELOPE_HEADER = -3,
    SATURN_ENVELOPE_CHUNK = -4,
    SATURN_ENVELOPE_OWNED = -5
};

/* Validate `size` bytes at `data`. On success fills `out` (when non-NULL)
 * with the envelope facts; on failure leaves the caller's guest untouched
 * and does not rely on partially parsed data. */
int saturn_state_envelope_validate(const uint8_t *data, size_t size,
                                   struct saturn_state_envelope *out);
#endif
