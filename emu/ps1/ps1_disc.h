/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_PS1_DISC_H
#define PICO_PS1_DISC_H
#include <stddef.h>
#include "../gba/fat_ro.h"
#define PS1_DISC_SECTOR_BYTES 2352u
#define PS1_DISC_DATA_BYTES 2048u
#define PS1_DISC_MAX_SECTORS 449849u /* lead-out fits binary MSF 99:59:74 */
enum { PS1_DISC_OK = 0, PS1_DISC_ARGUMENT = -1, PS1_DISC_FORMAT = -2, PS1_DISC_IO = -3 };
enum { PS1_DISC_MODE1 = 1, PS1_DISC_MODE2 = 2 };
struct ps1_disc { fat_file file; uint32_t sectors, first_sector, mode, source_bytes; };
/* Legacy single raw Mode-2/Form-1 data track. Caller keeps FAT volume/card alive.
 * No allocation, stdio, CUE/ISO parser, writable disc or audio-track support. */
int ps1_disc_open(const fat_file *file, struct ps1_disc *out);
/* A bounded contiguous data-track slice in the same raw format. File offset
 * and logical CD LBA remain distinct; skipped file-prefix bytes are never read. */
int ps1_disc_open_slice(const fat_file *file, uint32_t first_sector,
	uint32_t sectors, struct ps1_disc *out);
/* Explicit raw 2352-byte Mode-1 or Mode-2/Form-1 track. The declared mode is
 * required on every read; raw headers/data/trailers are returned unchanged.
 * No EDC/ECC verification, cooked-sector reconstruction or mode guessing. */
int ps1_disc_open_track(const fat_file *file, uint32_t first_sector,
	uint32_t sectors, unsigned mode, struct ps1_disc *out);
/* Explicit 2048-byte Mode-1 input, including a bounded CUE file-sector slice.
 * Read reconstructs an unscrambled raw sector with logical MSF, EDC and P/Q
 * parity (ECMA-130 clause 14/Annex A). No payload guessing or mutable tables. */
int ps1_disc_open_cooked(const fat_file *file, uint32_t first_sector,
	uint32_t sectors, struct ps1_disc *out);
/* Read an exact raw sector into disjoint caller storage. Reject bad headers,
 * audio/Form-2 sectors and short reads; clear output on any read/format error. */
int ps1_disc_read(const struct ps1_disc *disc, uint32_t lba, void *dst, size_t bytes);
#endif
