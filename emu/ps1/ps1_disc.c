/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ps1_disc.h"
#include <stdint.h>
#include <string.h>

int ps1_disc_open(const fat_file *file, struct ps1_disc *out)
{
	if (!file) return PS1_DISC_ARGUMENT;
	return ps1_disc_open_slice(file, 0, file->size / PS1_DISC_SECTOR_BYTES, out);
}
int ps1_disc_open_slice(const fat_file *file, uint32_t first_sector,
	uint32_t sectors, struct ps1_disc *out)
{
	return ps1_disc_open_track(file, first_sector, sectors, PS1_DISC_MODE2, out);
}
int ps1_disc_open_track(const fat_file *file, uint32_t first_sector,
	uint32_t sectors, unsigned mode, struct ps1_disc *out)
{
	uint32_t total;
	if (!file || !out || !file->v || !file->v->mounted ||
		(mode != PS1_DISC_MODE1 && mode != PS1_DISC_MODE2)) return PS1_DISC_ARGUMENT;
	if (!file->size || file->size % PS1_DISC_SECTOR_BYTES) return PS1_DISC_FORMAT;
	total = file->size / PS1_DISC_SECTOR_BYTES;
	if (!sectors || sectors > PS1_DISC_MAX_SECTORS || first_sector >= total || sectors > total - first_sector)
		return PS1_DISC_FORMAT;
	out->file = *file; out->sectors = sectors; out->first_sector = first_sector; out->mode = mode;
	return PS1_DISC_OK;
}
static unsigned bcd(unsigned value) { return (value / 10u) * 16u + value % 10u; }
int ps1_disc_read(const struct ps1_disc *disc, uint32_t lba, void *dst, size_t bytes)
{
	uint8_t *p = dst;
	fat_file file;
	uint32_t absolute;
	int rc = PS1_DISC_FORMAT;
	if (!disc || !dst || bytes != PS1_DISC_SECTOR_BYTES ||
		(uintptr_t)dst > (uintptr_t)-1 - bytes || !disc->file.v || !disc->file.v->mounted ||
		!disc->sectors || disc->sectors > PS1_DISC_MAX_SECTORS ||
		(disc->mode != PS1_DISC_MODE1 && disc->mode != PS1_DISC_MODE2) ||
		disc->first_sector >= disc->file.size / PS1_DISC_SECTOR_BYTES ||
		disc->sectors > disc->file.size / PS1_DISC_SECTOR_BYTES - disc->first_sector ||
		disc->file.size % PS1_DISC_SECTOR_BYTES) return PS1_DISC_ARGUMENT;
	if (lba >= disc->sectors) { memset(dst, 0, bytes); return PS1_DISC_ARGUMENT; }
	file = disc->file;
	if (fat_read(&file, (disc->first_sector + lba) * PS1_DISC_SECTOR_BYTES, dst, PS1_DISC_SECTOR_BYTES) != PS1_DISC_SECTOR_BYTES) {
		rc = PS1_DISC_IO; goto invalid;
	}
	if (p[0] || p[11] || p[15] != disc->mode) goto invalid;
	for (unsigned i = 1; i < 11; i++) if (p[i] != 0xff) goto invalid;
	absolute = lba + 150u;
	if (p[12] != bcd(absolute / 4500u) || p[13] != bcd(absolute / 75u % 60u) ||
		p[14] != bcd(absolute % 75u)) goto invalid;
	if (disc->mode == PS1_DISC_MODE2 && (memcmp(p + 16, p + 20, 4) ||
		!(p[18] & 8u) || (p[18] & 0x24u))) goto invalid; /* data, no Form-2/audio */
	return PS1_DISC_OK;
invalid:
	memset(dst, 0, bytes);
	return rc;
}
