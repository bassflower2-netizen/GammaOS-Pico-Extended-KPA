/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_PS1_LK_HOST_H
#define PICO_PS1_LK_HOST_H
#include "ps1_session.h"
struct ps1_launch {
    fat_vol *volume; const char *path;
    uint32_t cd,region,fractional,card_enabled,card_create;
};
/* Worker-only hardware boundary. Frontends use ps1_worker.h. */
int ps1_lk_begin(const struct ps1_launch *);
int ps1_lk_frame(uint16_t,uint16_t);
int ps1_lk_present(void);
int ps1_lk_pause(uint32_t);
void ps1_lk_invalidate(void);
int ps1_lk_end(uint32_t);
#endif
