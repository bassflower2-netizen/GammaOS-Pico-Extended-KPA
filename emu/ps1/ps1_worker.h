/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_PS1_WORKER_H
#define PICO_PS1_WORKER_H
#include "ps1_lk_host.h"
/* Reusable KPA worker with its own 256 KiB stack, no inline/heap fallback.
 * Calls wait for their command's Done event; common core admission stays held
 * across commands until successful end. Volume/contexts stay live throughout.
 * A second request or synchronous callback reentry returns BUSY. Never call
 * the worker-only session/LK APIs from the frontend or another core thread. */
int ps1_worker_begin(const struct ps1_launch *);
int ps1_worker_frame(uint16_t pj0,uint16_t pj1);
int ps1_worker_pause(uint32_t);
int ps1_worker_present(void);
int ps1_worker_reset(void);
int ps1_worker_card_dirty(void);
int ps1_worker_card_save(uint32_t);
int ps1_worker_snapshot_capture(void);
int ps1_worker_snapshot_restore(void);
int ps1_worker_snapshot_drop(void);
int ps1_worker_retained(void);
/* Failed/dirty close keeps the worker and arena leased. Retry/save or choose
 * explicit discard; returning from a command never silently releases it. */
int ps1_worker_end(uint32_t discard);
#endif
