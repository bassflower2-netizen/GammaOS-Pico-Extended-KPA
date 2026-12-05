/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_PS1_SESSION_H
#define PICO_PS1_SESSION_H
#include "ps1_core_loader.h"
#include "ps1_video.h"
#include "ps1_state_file.h"

#define PS1_SESSION_HEAP_MIN (2u * 1024u * 1024u)
struct ps1_session_range { uintptr_t base; uint32_t bytes; };
struct ps1_session_memory {
    struct ps1_blob_memory machine;
    void *heap; uint32_t heap_bytes;
    void *card_work; uint32_t card_work_bytes;
    void *snapshot; uint32_t snapshot_bytes;
    void *snapshot_work; uint32_t snapshot_work_bytes;
    void *export_buffer; uint32_t export_bytes;
    uint16_t *video; uint32_t video_pixels;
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
    /* Optional synchronized writer preparation after complete arena/context
     * preflight and admission, before loading. Nonzero aborts the launch. */
    int (*after_acquire)(void *);
    /* Optional platform teardown, after successful core close and before the
     * owner releases admission. Called also after a post-preflight launch
     * failure. Must tolerate output not yet prepared; cannot fail or reenter. */
    void (*before_release)(void *);
    void *lifecycle_context;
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
/* Owned RGB565 canvas. Never retain after successful end. No writes here. */
int ps1_session_video_buffer(uint16_t **, uint32_t *);
/* Verified active launch identity, queried on the owned worker. Initialize
 * size; output must exclude the arena/overlay/session metadata. No I/O or
 * writes on failure. Identity drift parks the session until end. Slot masks
 * do not identify card contents; import separately checks exact card images. */
int ps1_session_identity(struct ps1_blob_identity *);
int ps1_session_frame(uint16_t, uint16_t);
int ps1_session_reset(void);
int ps1_session_card_dirty(void);
int ps1_session_card_save(uint32_t);
/* Trusted same-open-media capsule only, in the reserved arena. No external
 * file loader, manual slot or automatic persistence is implied. */
int ps1_session_snapshot_capture(void);
#define PS1_SESSION_SNAPSHOT_INFO_FORMAT 1u
struct ps1_session_snapshot_info {
    uint32_t size,format,bytes,capacity;
    struct ps1_blob_identity identity;
};
/* Actual nonzero captured extent and checked launch identity. Initialize size;
 * caller output excludes arena/overlay/metadata/volume/contexts. No record or
 * pointer is returned, no I/O or restore occurs, and failure leaves output
 * unchanged. Valid only until successful drop/reset/close; dirty reset keeps
 * the capture. This is not record integrity checking or external load authority. */
int ps1_session_snapshot_info(struct ps1_session_snapshot_info *);
/* Explicit checked recovery export to /saves/ps1/EXPORT.PS1, using the owned
 * staging span and synchronized host writer. No automatic save, card ack,
 * slot selection or external load. I/O failure retains the
 * capture and dirty cards for retry. Worker admission stays held throughout. */
int ps1_session_snapshot_export(void);
#define PS1_SESSION_MANUAL_SLOTS 10u
/* Store the existing checked capture under its full media SHA-256 and exact
 * CD/region/fractional/card profile. Manual SLOT0..9.PS1 and SUSPEND.PS1 are
 * distinct from each other and the root recovery export. No new capture,
 * shutdown hook, load, card acknowledgement or snapshot release occurs. */
int ps1_session_snapshot_save(uint32_t slot);
int ps1_session_snapshot_suspend(void);
/* Explicit checked read/import/restore of a fixed manual slot or separate
 * suspend file after open/reset. An existing capture returns BUSY. Dirty live
 * cards refuse before filesystem reads; enabled images must match the saved
 * record. No card ack/write, automatic resume or recovery-file load occurs.
 * Failure before restore leaves the healthy machine usable. Successful import
 * leases a rebound capture; successful restore makes enabled cards dirty. */
int ps1_session_snapshot_load(uint32_t slot);
int ps1_session_snapshot_resume(void);
int ps1_session_snapshot_restore(void);
int ps1_session_snapshot_drop(void);
/* Dirty cards or incomplete cleanup retain the lease, overlay and all buffers.
 * discard=1 is an explicit caller choice; there is no automatic dirty discard. */
int ps1_session_end(uint32_t discard);
#endif
