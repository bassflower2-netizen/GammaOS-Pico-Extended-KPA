/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_SATURN_FAT_CD_H
#define PICO_SATURN_FAT_CD_H
#include "../../emu/ps1/ps1_disc.h"
#define SATURN_CDCORE_FAT 4
#define SATURN_CD_DATA_BYTES 2048u
#define SATURN_CD_FRAME_BYTES 2448u
struct saturn_fat_cd { struct ps1_disc data; };
/* First media profile: one cooked Mode-1 .iso on FAT16/32. Canonical absolute
 * path, <=255 bytes, exact sector geometry and original Saturn IP signature.
 * No allocation, stdio, writes, BIOS, archive, CUE or audio-track guessing.
 * Reuses the existing FAT/ECMA-130 codec without changing PS1. Returns
 * PS1_DISC_*; selection publishes only on success. */
int saturn_fat_cd_open(fat_vol *,const char *,struct saturn_fat_cd *);
/* Internal engine lifecycle, not overlay ABI. Bind copies the selection, but
 * the FAT volume, callback context and card stay borrowed and unchanged until
 * checked engine close. An ownership fault retains that borrow. */
int saturn_fat_cd_bind(const struct saturn_fat_cd *);
void saturn_fat_cd_release(void);
int saturn_fat_cd_present(void);
int saturn_fat_cd_fault(void);
int saturn_fat_cd_disjoint(const void *,size_t);
int saturn_fat_cd_lba(uint32_t);
#endif
