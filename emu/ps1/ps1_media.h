/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_PS1_MEDIA_H
#define PICO_PS1_MEDIA_H
#include "ps1_iso.h"
#define PS1_MEDIA_PATH_BYTES 256u
#define PS1_CUE_MAX_BYTES 4096u
struct ps1_cue { char file[PS1_MEDIA_PATH_BYTES]; uint32_t index01, mode, source_bytes; };
/* Bounded CUE subset: one BINARY FILE, TRACK 01 MODE1/2048, MODE1/2352 or
 * MODE2/2352, mandatory INDEX 01. Mode and stored sector size are explicit.
 * Optional zero PREGAP only; INDEX 00/nonzero virtual gaps require future TOC support.
 * REM/TITLE/PERFORMER metadata is accepted. Other tracks/modes/features reject.
 * Paths are relative, normalized slash-separated, with no dot/parent traversal.
 * All functions return PS1_ISO_*; outputs publish only on success. No allocation,
 * stdio or writable media. Cooked Mode-1 sectors are reconstructed with EDC/ECC.
 * Caller keeps FAT alive. */
int ps1_cue_parse(const char *text, size_t bytes, struct ps1_cue *out);
/* Canonical absolute FAT .cue, cooked Mode-1 .iso or legacy raw Mode-2 .bin.
 * CUE FILE is resolved only
 * beneath the CUE's own directory, including relative subdirectories.
 * Checks file/track bounds and first selected raw sector before publication. */
int ps1_media_open(fat_vol *vol, const char *path, struct ps1_disc *out);
/* Region/identity preflight before allocating/preparing the owned machine. */
int ps1_media_probe(fat_vol *vol, const char *path, struct ps1_iso_boot *out);
#endif
