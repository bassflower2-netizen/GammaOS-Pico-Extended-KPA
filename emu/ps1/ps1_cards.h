/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_PS1_CARDS_H
#define PICO_PS1_CARDS_H
#include <stddef.h>
#include "../gba/fat_ro.h"
#define PS1_CARD_BYTES (128u * 1024u)
enum { PS1_CARD_OK = 0, PS1_CARD_ARGUMENT = -1, PS1_CARD_IO = -2, PS1_CARD_FORMAT = -3 };
/* Raw 128 KiB images only, /saves/ps1/CARD1.MCD and CARD2.MCD. A failed read is
 * an error, never permission to replace a card with a blank image. A short
 * body read clears the caller buffer; discard it. No allocation or stdio. */
int ps1_card_sd_read(fat_vol *vol, unsigned slot, void *dst, size_t bytes);
int ps1_card_sd_write(fat_vol *vol, unsigned slot, const void *src, size_t bytes);
#endif
