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
	uint32_t file_count, name_bytes, file_name[PS1_MEDIA_MAX_TRACKS];
	char names[PS1_CUE_MAX_BYTES]; /* pooled normalized FILE names, including NULs */
	struct { uint32_t index01, mode, file_index, source_bytes; } track[PS1_MEDIA_MAX_TRACKS];
};
struct ps1_media {
	struct ps1_disc data; /* first data track only; never includes audio extents */
	uint32_t track_count, sectors, file_count; /* whole disc, excluding initial 150 frames */
	struct { fat_file file; uint32_t source_bytes; } source[PS1_MEDIA_MAX_TRACKS];
	struct { uint32_t start, sectors, mode, file_index, first_sector; } track[PS1_MEDIA_MAX_TRACKS];
};
typedef char ps1_cue_storage_bounded[(sizeof(struct ps1_cue) <= 8192u) ? 1 : -1];
typedef char ps1_media_storage_bounded[(sizeof(struct ps1_media) <= 8192u) ? 1 : -1];
/* Bounded CUE subset: BINARY FILEs, TRACK 01 MODE1/2048, MODE1/2352 or
 * MODE2/2352, mandatory INDEX 01. Mode and stored sector size are explicit.
 * Optional zero PREGAP only; INDEX 00/nonzero virtual gaps require future TOC support.
 * One data track may be followed by up to 98 AUDIO tracks across BINARY files,
 * with strictly increasing INDEX 01 values within each FILE and sequential tracks.
 * Indices restart on a new FILE; that file's skipped prefix is not a disc pregap.
 * A cooked data file may precede separate raw AUDIO files. Mixing stored sector
 * widths inside one FILE, empty FILE declarations, INDEX 00 and real gaps reject.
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
