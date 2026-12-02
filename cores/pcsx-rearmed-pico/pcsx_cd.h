/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_PCSX_CD_H
#define PICO_PCSX_CD_H
#include "../../emu/ps1/ps1_disc.h"
enum { PCSX_CD_OK = 0, PCSX_CD_ARGUMENT = -1, PCSX_CD_BUSY = -2, PCSX_CD_MEDIA = -3 };
/* Owned parked interpreter with open GPU/SPU required. Open validates sector 0
 * and binds one synchronous, read-only FAT data track; no CD/host I/O thread.
 * Close CD before sound/video or cold CPU/clock/HLE reset. No ISO boot claim. */
int pcsx_pico_cd_open(const fat_file *file);
int pcsx_pico_cd_live(void);
int pcsx_pico_cd_close(void);
#endif
