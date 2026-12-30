/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_SATURN_FAT_CD_H
#define PICO_SATURN_FAT_CD_H
#include "../../emu/ps1/ps1_media.h"
#define SATURN_CDCORE_FAT 4
#define SATURN_CD_DATA_BYTES 2048u
#define SATURN_CD_FRAME_BYTES 2448u
struct saturn_fat_cd { struct ps1_media media; };
/* Read-only FAT16/32: cooked Mode-1 .iso, explicit single-track raw Mode-1
 * .bin, or bounded BINARY CUE with a Mode-1 data track and later AUDIO tracks.
 * Canonical absolute selection, safe relative FILE names, exact geometry and
 * Saturn IP signature. Stored INDEX 00 and virtual PREGAP belong to the next
 * audio track; skipped FILE prefixes are not disc gaps. No format guessing,
 * allocation, stdio, writes, BIOS or archives. Reuses FAT/CUE/CD codecs unchanged.
 * Returns
 * PS1_DISC_*; selection publishes only on success. */
int saturn_fat_cd_open(fat_vol *,const char *,struct saturn_fat_cd *);
/* Internal engine lifecycle, not overlay ABI. Bind copies the selection, but
 * the FAT volume, callback context and card stay borrowed and unchanged until
 * checked engine close. An ownership fault retains that borrow. */
int saturn_fat_cd_bind(const struct saturn_fat_cd *);
void saturn_fat_cd_release(void);
int saturn_fat_cd_present(void);
/* Separate linear pass over all ISO/BIN sources, including CD-DA.
 * Cache only complete results for this immutable admission. Retryable.
 * Identity lookup itself never reads the card. Before measurement the
 * fingerprint covers geometry and sector zero, for capture diagnostics
 * only. Import requires full measurement, never FAT cluster identities. */
int saturn_fat_cd_measure(void);
int saturn_fat_cd_measured(void);
int saturn_fat_cd_identity(uint64_t *out);
int saturn_fat_cd_fault(void);
int saturn_fat_cd_disjoint(const void *,size_t);
int saturn_fat_cd_lba(uint32_t);
int saturn_fat_cd_audio_lba(uint32_t);
#endif
