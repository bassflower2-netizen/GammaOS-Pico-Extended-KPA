/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SATURN_STATE_RESTORE_H
#define SATURN_STATE_RESTORE_H
#include <stddef.h>
#include <stdint.h>

/* Staged restore of the owned, non-core service state
 * (ORTC/OTIM/ONOI/OPAD) from a SATCAP04 capture, as written by
 * saturn_engine_capture.
 *
 * Scope of this building block, explicitly: only those four owned chunks.
 * WRAM, CRAM and every upstream component payload are NOT restored here;
 * they belong to later phases that stage them into their owning cores.
 * This entry point must therefore never be presented as a full machine
 * restore.
 *
 * Safety contract:
 *  - The envelope is fully pre-validated by saturn_state_envelope_validate
 *    before any guest-visible state is touched, and the IDNT identity is
 *    compared against the caller-supplied running build/media facts.
 *  - All four payloads are decoded into locals and preflight-checked with
 *    the non-mutating *_restore_check helpers (including the live clock
 *    binding for OTIM) before any setter runs; OPAD records must match the
 *    live plug mask and carry publish()'s wire invariants. A rejected import
 *    leaves every owned service exactly as it was.
 *  - Callers must run this on the paused serialised worker only; no guest
 *    frame may run before it returns, and host bindings (clock callback,
 *    contexts) are never rebound from capture data.
 */
struct saturn_state_restore_identity {
    uint32_t build_id;
    unsigned pal;
    uint32_t cart_ram_mib;
    int media_present;
    uint64_t media_fingerprint;
    int bios_present;
};

enum saturn_state_restore_result {
    SATURN_RESTORE_OK = 0,
    SATURN_RESTORE_ARGUMENT = -1,  /* NULL data/identity */
    SATURN_RESTORE_ENVELOPE = -2,  /* structural or owned-chunk validation failed */
    SATURN_RESTORE_IDENTITY = -3,  /* IDNT does not match the running build/media */
    SATURN_RESTORE_SERVICE = -4    /* a staged setter rejected (defensive; preflight passed) */
};

/* Restore ORTC/OTIM/ONOI/OPAD from `size` bytes at `data` if and only if
 * the envelope validates, the identity matches `expected`, and all four
 * payloads pass their preflight checks. On any failure the live owned
 * services are left unchanged. */
int saturn_state_restore(const uint8_t *data, size_t size,
                         const struct saturn_state_restore_identity *expected);

/* Staged CRAM/WRAM import (P2 building block 5).
 *
 * Validates the envelope and identity exactly like saturn_state_restore,
 * then copies the CRAM payload data (past its 8-byte {mib, ram_bytes}
 * header) and the full WRAM payload into caller-owned staging buffers.
 * Nothing is written to live guest memory: CartridgeArea->dram, BupRam,
 * HighWram and LowWram are only reachable through engine-side apply
 * hooks (P3), so this entry point never claims a machine restore.
 * Both capacity checks run before any byte is copied; a rejection leaves
 * the staging buffers untouched. cram_out may be NULL with cram_cap 0
 * when the capture carries no cartridge RAM (cram_mib == 0).
 * Returns SATURN_RESTORE_OK, SATURN_RESTORE_ARGUMENT,
 * SATURN_RESTORE_ENVELOPE or SATURN_RESTORE_IDENTITY.
 * The caller must free nothing: buffers stay owned by the caller. */
int saturn_state_restore_ram(const uint8_t *data, size_t size,
                             const struct saturn_state_restore_identity *expected,
                             void *cram_out, size_t cram_cap,
                             void *wram_out, size_t wram_cap);
#endif
