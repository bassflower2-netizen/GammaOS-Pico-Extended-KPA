/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ps1_cards.h"
#include "../gba/fat_wr.h"
#include <stdint.h>
#include <string.h>

int ps1_card_sd_read(fat_vol *vol, unsigned slot, void *dst, size_t bytes)
{
	static const char *const paths[] = {"/saves/ps1/CARD1.MCD", "/saves/ps1/CARD2.MCD"};
	fat_file file;
	if (!vol || !dst || slot > 1 || bytes != PS1_CARD_BYTES ||
		(uintptr_t)dst > (uintptr_t)-1 - bytes) return PS1_CARD_ARGUMENT;
	if (fat_open(vol, paths[slot], &file)) return PS1_CARD_IO;
	if (file.size != PS1_CARD_BYTES) return PS1_CARD_FORMAT;
	if (fat_read(&file, 0, dst, PS1_CARD_BYTES) != PS1_CARD_BYTES) {
		memset(dst, 0, PS1_CARD_BYTES); return PS1_CARD_IO;
	}
	return PS1_CARD_OK;
}
int ps1_card_sd_write(fat_vol *vol, unsigned slot, const void *src, size_t bytes)
{
	static const char *const names[] = {"CARD1.MCD", "CARD2.MCD"};
	if (!vol || !src || slot > 1 || bytes != PS1_CARD_BYTES ||
		(uintptr_t)src > (uintptr_t)-1 - bytes) return PS1_CARD_ARGUMENT;
	if (fat_wr_mkpath(vol, "/saves/ps1") || fat_wr_put(vol, "/saves/ps1", names[slot], src, PS1_CARD_BYTES))
		return PS1_CARD_IO;
	return PS1_CARD_OK;
}
