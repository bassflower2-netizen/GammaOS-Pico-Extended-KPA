/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_PS1_MEDIA_H
#define PICO_PS1_MEDIA_H
#include "ps1_iso.h"
#define PS1_MEDIA_PATH_BYTES 256u
#define PS1_CUE_MAX_BYTES 4096u
#define PS1_MEDIA_MAX_TRACKS 99u
#define PS1_MEDIA_AUDIO 0u
struct ps1_cue {
	char file[PS1_MEDIA_PATH_BYTES];
	uint32_t index01, mode, source_bytes, track_count; /* first-track compatibility view */
	struct { uint32_t index01, mode; } track[PS1_MEDIA_MAX_TRACKS];
};
struct ps1_media {
	struct ps1_disc data; /* first data track only; never includes audio extents */
	uint32_t track_count, sectors; /* whole disc, excluding the initial 150-frame offset */
	struct { uint32_t start, sectors, mode; } track[PS1_MEDIA_MAX_TRACKS];
};
/* Bounded CUE subset: one BINARY FILE, TRACK 01 MODE1/2048, MODE1/2352 or
 * MODE2/2352, mandatory INDEX 01. Mode and stored sector size are explicit.
 * Optional zero PREGAP only; INDEX 00/nonzero virtual gaps require future TOC support.
 * One data track may be followed by up to 98 AUDIO tracks in the same raw BIN,
 * with strictly increasing INDEX 01 values and sequential track numbers.
 * Cooked mixed tracks, extra FILEs, INDEX 00 and nonzero PREGAP still reject.
 * REM/TITLE/PERFORMER metadata is accepted. Other modes/features reject.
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
/* Same selection with bounded contiguous TOC. All spans must fit the file and
 * binary MSF range. Open publishes only after all metadata and data sector 0 pass. */
int ps1_media_open_toc(fat_vol *vol, const char *path, struct ps1_media *out);
/* Exact raw 2352-byte little-endian stereo CDDA sector into disjoint caller storage;
 * no header interpretation,
 * resampling or SPU mutation. Data tracks/lead-out/short reads reject and clear
 * the whole valid output buffer. Caller keeps FAT and the owned medium alive. */
int ps1_media_read_cdda(const struct ps1_media *media, uint32_t lba, void *dst, size_t bytes);
/* Region/identity preflight before allocating/preparing the owned machine. */
int ps1_media_probe(fat_vol *vol, const char *path, struct ps1_iso_boot *out);
#endif
