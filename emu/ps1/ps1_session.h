/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_PS1_SESSION_H
#define PICO_PS1_SESSION_H
#include "ps1_core_loader.h"

#define PS1_SESSION_HEAP_MIN (2u * 1024u * 1024u)
struct ps1_session_range { uintptr_t base; uint32_t bytes; };
struct ps1_session_memory {
    struct ps1_blob_memory machine;
    void *heap; uint32_t heap_bytes;
    void *card_work; uint32_t card_work_bytes;
    void *snapshot; uint32_t snapshot_bytes;
    void *snapshot_work; uint32_t snapshot_work_bytes;
};
/* No allocation or writes to arena. Requirements come from the loaded ABI.
 * Output is unchanged on failure. All live ranges must exclude the shared
 * overlay as well as this arena; malformed/wrapping ranges reject. */
int ps1_session_partition(void *, uint32_t, const struct ps1_blob_requirements *,
    const struct ps1_session_range *, uint32_t, struct ps1_session_memory *);
struct ps1_session_owner {
    void *context;
    int (*acquire)(void *, void **, uint32_t *, const struct ps1_session_range **, uint32_t *);
    void (*release)(void *);
};
struct ps1_session_request {
    fat_vol *volume; const char *path;
    uint32_t cd, region, fractional, card_enabled, card_create;
    struct ps1_blob_host host;
    struct ps1_blob_av av;
};
/* One launcher/worker thread, synchronous callbacks. acquire must exclude all
 * competitors before SD/overlay access. Arena, live ranges, volume and callback
 * contexts stay owned until successful end. No fallback physical allocation.
 * Only direct /roms/ps1 EXE or CD children; selection/timing/cards are explicit.
 * Negative ABI errors; positive CORE_FILE_* loader errors. On any failure use
 * retained() to distinguish a released launch from cleanup still requiring end.
 */
int ps1_session_begin_owned(const struct ps1_session_request *, const struct ps1_session_owner *);
int ps1_session_retained(void);
int ps1_session_frame(uint16_t, uint16_t);
int ps1_session_reset(void);
int ps1_session_card_dirty(void);
int ps1_session_card_save(uint32_t);
/* Trusted same-open-media capsule only, in the reserved arena. No external
 * file loader, manual slot or automatic persistence is implied. */
int ps1_session_snapshot_capture(void);
int ps1_session_snapshot_restore(void);
int ps1_session_snapshot_drop(void);
/* Dirty cards or incomplete cleanup retain the lease, overlay and all buffers.
 * discard=1 is an explicit caller choice; there is no automatic dirty discard. */
int ps1_session_end(uint32_t discard);
#endif
