/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ps1_disc.h"
#include <stdint.h>
#include <string.h>

static int open_track(const fat_file *file, uint32_t first_sector,
	uint32_t sectors, unsigned mode, unsigned source_bytes, struct ps1_disc *out);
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
	return open_track(file, first_sector, sectors, mode, PS1_DISC_SECTOR_BYTES, out);
}
int ps1_disc_open_cooked(const fat_file *file, uint32_t first_sector,
	uint32_t sectors, struct ps1_disc *out)
{
	return open_track(file, first_sector, sectors, PS1_DISC_MODE1, PS1_DISC_DATA_BYTES, out);
}
static int open_track(const fat_file *file, uint32_t first_sector,
	uint32_t sectors, unsigned mode, unsigned source_bytes, struct ps1_disc *out)
{
	uint32_t total;
	if (!file || !out || !file->v || !file->v->mounted ||
		(mode != PS1_DISC_MODE1 && mode != PS1_DISC_MODE2)) return PS1_DISC_ARGUMENT;
	if (!file->size || file->size % source_bytes) return PS1_DISC_FORMAT;
	total = file->size / source_bytes;
	if (!sectors || sectors > PS1_DISC_MAX_SECTORS || first_sector >= total || sectors > total - first_sector)
		return PS1_DISC_FORMAT;
	out->file = *file; out->sectors = sectors; out->first_sector = first_sector; out->mode = mode;
	out->source_bytes = source_bytes;
	return PS1_DISC_OK;
}
static unsigned bcd(unsigned value) { return (value / 10u) * 16u + value % 10u; }
static unsigned twice(unsigned value)
{ return ((value << 1) ^ ((value & 128u) ? 0x11du : 0)) & 255u; }
static unsigned divide_three(unsigned value)
{
	unsigned result = 0;
	/* 0xf4 is the inverse of 3 in GF(256), polynomial 0x11d. */
	for (unsigned factor = 0xf4; factor; factor >>= 1) {
		if (factor & 1u) result ^= value;
		value = twice(value);
	}
	return result;
}
static void parity(uint8_t *sector, unsigned rows, unsigned columns,
	unsigned row_stride, unsigned column_stride, unsigned destination)
{
	const uint8_t *input = sector + 12;
	unsigned span = rows * columns;
	for (unsigned row = 0; row < rows; row++) {
		unsigned position = (row / 2u) * row_stride + row % 2u, sum = 0, weighted = 0;
		for (unsigned column = 0; column < columns; column++) {
			unsigned value = input[position];
			sum ^= value; weighted = twice(weighted ^ value);
			position += column_stride;
			if (position >= span) position -= span;
		}
		unsigned first = divide_three(twice(weighted) ^ sum);
		sector[destination + row] = first;
		sector[destination + rows + row] = first ^ sum;
	}
}
static void encode_mode1(uint8_t *sector, uint32_t absolute)
{
	uint32_t edc = 0;
	memset(sector + 1, 0xff, 10);
	sector[12] = bcd(absolute / 4500u); sector[13] = bcd(absolute / 75u % 60u);
	sector[14] = bcd(absolute % 75u); sector[15] = PS1_DISC_MODE1;
	/* ECMA-130 clause 14.3, LSB-first CRC over sync/header/user data. */
	for (unsigned i = 0; i < 2064; i++) {
		edc ^= sector[i];
		for (unsigned bit = 0; bit < 8; bit++) edc = (edc >> 1) ^ ((edc & 1u) ? 0xd8018001u : 0);
	}
	for (unsigned i = 0; i < 4; i++) sector[2064 + i] = edc >> (8u * i);
	/* Eight reserved bytes were zeroed before reading. P precedes Q, which
	 * includes P. The two interleaved byte lanes are the Annex A word matrix. */
	parity(sector, 86, 24, 2, 86, 2076);
	parity(sector, 52, 43, 86, 88, 2248);
}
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
		(disc->source_bytes != PS1_DISC_DATA_BYTES && disc->source_bytes != PS1_DISC_SECTOR_BYTES) ||
		(disc->source_bytes == PS1_DISC_DATA_BYTES && disc->mode != PS1_DISC_MODE1) ||
		disc->first_sector >= disc->file.size / disc->source_bytes ||
		disc->sectors > disc->file.size / disc->source_bytes - disc->first_sector ||
		disc->file.size % disc->source_bytes) return PS1_DISC_ARGUMENT;
	if (lba >= disc->sectors) { memset(dst, 0, bytes); return PS1_DISC_ARGUMENT; }
	file = disc->file;
	if (disc->source_bytes == PS1_DISC_DATA_BYTES) {
		memset(dst, 0, bytes);
		if (fat_read(&file, (disc->first_sector + lba) * PS1_DISC_DATA_BYTES, p + 16, PS1_DISC_DATA_BYTES) != PS1_DISC_DATA_BYTES) {
			rc = PS1_DISC_IO; goto invalid;
		}
		encode_mode1(p, lba + 150u);
		return PS1_DISC_OK;
	}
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
