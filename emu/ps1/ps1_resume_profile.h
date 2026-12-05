/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_PS1_RESUME_PROFILE_H
#define PICO_PS1_RESUME_PROFILE_H
#include "../gba/fat_ro.h"
struct ps1_resume_profile { uint32_t region, fractional, card_enabled; };
/* Small checked launch index, distinct from all state/card files. The full
 * selected path SHA chooses eight 8.3 components; the worker independently
 * validates actual build/media/cards when loading SUSPEND.PS1. No card creation
 * is recorded or authorized here. Output publishes only on successful read.
 * Caller flushes/checks the card writer and keeps the selected game paused. */
int ps1_resume_profile_read(fat_vol *,const char *,struct ps1_resume_profile *);
int ps1_resume_profile_write(fat_vol *,const char *,const struct ps1_resume_profile *);
/* Checked tombstone; manual slots, card images and suspend payload are kept. */
int ps1_resume_profile_clear(fat_vol *,const char *);
#endif
