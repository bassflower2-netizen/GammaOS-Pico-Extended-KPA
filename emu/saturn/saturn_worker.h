/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SATURN_WORKER_H
#define SATURN_WORKER_H
#include "saturn_session.h"
/* Frontend command API. One permanent thread on EMU_STACK_SATURN; no inline or
 * heap fallback. Every command waits for its Done event. Request and path
 * metadata are copied before dispatch; volume/contexts/callback code stay live
 * through successful close and output buffers through the command's return.
 * Synchronous reentry or another caller while a command runs returns -2.
 * A failed resume poisons the allocated thread/stack until a fresh boot.
 * Only this worker may call session/owner APIs once the frontend adopts it.
 * Backup operations are not full manual/automatic savestates. Reset is a
 * separate owned-BIOS command and never releases common admission. */
int saturn_worker_begin(const struct saturn_session_request *);
int saturn_worker_begin_card(const struct saturn_session_request *);
int saturn_worker_retained(void);
int saturn_worker_frame(void);
int saturn_worker_reset(void);
/* Same diagnostic-capture contract as session, executed on the permanent stack.
 * Output additionally excludes worker BSS and its complete 256-KiB stack. */
int saturn_worker_capture_size(void);
int saturn_worker_capture(void *,size_t);
/* The worker retains a private checkpoint inside owner staging; no caller
 * buffer or file input. Dedicated slots below accept only app-owned paths.
 * The LK host enforces pause before dispatch. */
int saturn_worker_checkpoint(void);
int saturn_worker_rollback(void);
int saturn_worker_save_slot(unsigned);
int saturn_worker_load_slot(unsigned);
int saturn_worker_backup_dirty(void);
int saturn_worker_backup_copy(void *,size_t);
int saturn_worker_backup_flush(void);
int saturn_worker_read32(uint32_t,uint32_t *);
/* Dirty/failed normal close retains admission for retry. Explicit discard=1
 * is required to abandon backup changes. Idle close is idempotent. */
int saturn_worker_end(uint32_t discard);
#endif
