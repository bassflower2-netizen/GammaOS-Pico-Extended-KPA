/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_PS1_CART_PATH_H
#define PICO_PS1_CART_PATH_H
#include "../gba/fat_ro.h"
/* Resolve one exact scanner FAT identity, not its truncated display name.
 * Output path and cd flag are unchanged on failure. Only direct EXE/ISO/CUE
 * children of /roms/ps1 are selectable; BINs are reached through their CUE. */
int ps1_cart_path(fat_vol *,const char *,uint32_t,uint32_t,uint8_t,
                  char *,uint32_t,uint32_t *);
#endif
