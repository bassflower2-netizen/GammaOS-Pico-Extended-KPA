/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SATURN_SESSION_H
#define SATURN_SESSION_H
#include "saturn_kpa_owner.h"
#define SATURN_SESSION_LIVE_MAX 8u
struct saturn_session_request {
    fat_vol *volume;
    const char *bios_path; /* explicit direct a .bin child of /bios, exactly 512 KiB */
    const char *media_path; /* optional direct /roms/saturn ISO/BIN/CUE */
    uint32_t image_identity,stack_seed;
    struct saturn_lk_config config; /* no caller-selected CD/BIOS or bootstrap */
    int (*prepare)(void *);void *prepare_context;
    /* Optional repeatable card-writer drain; same retained context for media slots. */
    int (*prepare_slots)(void *);
    /* Adapter callbacks/contexts hidden behind config.context remain protected
     * from pool writes and output aliases through successful close. */
    struct saturn_kpa_range live[SATURN_SESSION_LIVE_MAX];uint32_t live_count;
    /* Successful core close, still under common admission/owner call guard.
     * Idempotent synchronous cleanup; config.context stays live through it. */
    void (*finish)(void *);
};
/* Serialized worker-thread API, synchronous callbacks. Copies request/paths
 * before I/O, excludes all still-live caller metadata/contexts/code/backup
 * from the complete pool, then prepares the writer and loads the checked image
 * under common admission. BIOS/CD metadata is selected through its public API;
 * nonzero seed is explicit and BIOS reset vectors start the actual machine.
 * BIOS bytes and optional initial backup are borrowed only through begin.
 * Callbacks/context remain live through successful close; attached CD retains
 * volume/card through close. An incomplete failed cleanup retains admission.
 * No implicit BIOS/mode choice or manual CPU bootstrap. Explicit
 * reset retains the selected BIOS/CD/memory and dirty backup. */
int saturn_session_begin(const struct saturn_session_request *);
/* Same explicit BIOS/CD/PAL/cart/RTC request, with image_identity required zero.
 * Select build identity from the packaged descriptor, on this worker thread. */
int saturn_session_begin_card(const struct saturn_session_request *);
int saturn_session_retained(void);
int saturn_session_frame(void);
int saturn_session_reset(void);
/* Diagnostic native export; this function accepts no import bytes. Returns
 * byte count or negative status. Valid output allocation (at most capture max)
 * stays outside the whole owner pool and all live caller/session metadata.
 * Borrow ends synchronously on return. A core failure parks future capture and
 * frames; backup copy/flush and checked close remain available. */
int saturn_session_capture_size(void);
int saturn_session_capture(void *,size_t);
/* Private one-checkpoint staging, no external bytes accepted. Measures media
 * before capture. Synchronous, no frame or backup publication. A successful
 * close erases staged bytes; a failed dirty close retains the lease/checkpoint.
 * Returns 0 or a negative status, never a borrowed memory pointer. */
int saturn_session_checkpoint(void);
int saturn_session_rollback(void);
/* App-owned FAT16/32 banks, slot 0..9 or 10=suspend; live core preflight
 * before restore, no caller bytes/path. A load invalidates the private checkpoint. */
int saturn_session_save_slot(unsigned);
int saturn_session_load_slot(unsigned);
int saturn_session_backup_dirty(void);
int saturn_session_backup_copy(void *,size_t);
int saturn_session_backup_flush(void);
/* Bounded high-WRAM diagnostic; output excludes all owned/live metadata. */
int saturn_session_read32(uint32_t,uint32_t *);
/* Normal close preserves dirty data on failure. Discard requires explicit 1. */
int saturn_session_end(uint32_t discard);
#endif
