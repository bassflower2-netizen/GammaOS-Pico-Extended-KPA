/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SATURN_SD_RUN_H
#define SATURN_SD_RUN_H
#include "../gba/sd_fat.h"
/* Header-only availability for the Classic suspend card; full validation is
 * deferred to the paused owner. No machine or image is acquired here. */
int saturn_sd_resume_available(fat_vol *,const gba_rom_entry *);
void saturn_sd_session(fat_vol *,const gba_rom_entry *);
#endif
