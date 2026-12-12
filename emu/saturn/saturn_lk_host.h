/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SATURN_LK_HOST_H
#define SATURN_LK_HOST_H
#include "saturn_session.h"
#include "../../cores/yabause-pico/pad.h"
/* Frontend hardware adapter; exclusively use this family after begin. It
 * dispatches through the permanent worker. Explicit image CRC, seed, BIOS/CD,
 * PAL/cart/RTC and initial backup remain caller-selected. AV uses KPA services;
 * frame receives positive SATURN_PAD masks. Optional input/clock callbacks are
 * forwarded; otherwise input uses those snapshots and clock uses wrapped GPT4.
 * Save/diagnostic/prepare/finish and original contexts are forwarded, guarded
 * and protected by live spans (all stay valid through successful close).
 * At most eight combined adapter/caller live spans fit; no implicit persistence.
 * This adapter retains no framebuffer pointer. The existing renderer's borrowed
 * picture is forgotten by resizer restore before the session releases memory.
 * Menu repaint/snapshots and full save/load are not provided here.
 * Explicit reset is dispatched only while paused and keeps the lease. */
int saturn_lk_begin(const struct saturn_session_request *);
/* Menu-facing variant: packaged card descriptor selects CRC under admission.
 * image_identity must be zero; BIOS/CD/mode/cart/RTC stay explicitly selected. */
int saturn_lk_begin_card(const struct saturn_session_request *);
int saturn_lk_frame(uint16_t,uint16_t);
int saturn_lk_pause(uint32_t);
/* Paused owned session only. Reset keeps the memory lease and remains paused. */
int saturn_lk_reset(void);
/* Capture-only bring-up, never a full save slot or an import. Requires a
 * healthy paused session; remains paused and retains common admission. */
int saturn_lk_capture_size(void);
int saturn_lk_capture(void *,size_t);
int saturn_lk_retained(void);
int saturn_lk_backup_dirty(void);
int saturn_lk_backup_copy(void *,size_t);
int saturn_lk_backup_flush(void);
int saturn_lk_read32(uint32_t,uint32_t *);
int saturn_lk_end(uint32_t);
#endif
