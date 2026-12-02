/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ps1_iso.h"
#include <stdint.h>
#include <string.h>

static uint32_t le(const uint8_t *p, unsigned n)
{
	uint32_t v = 0;
	for (unsigned i = 0; i < n; i++) v |= (uint32_t)p[i] << (8u * i);
	return v;
}
static int dual(const uint8_t *p, unsigned n, uint32_t *out)
{
	uint32_t v = 0;
	for (unsigned i = 0; i < n; i++) v = (v << 8) | p[n + i];
	*out = le(p, n);
	return v == *out;
}
static int range(const struct ps1_iso_extent *e, uint32_t blocks)
{
	uint32_t n = e->bytes / PS1_ISO_BLOCK_BYTES + !!(e->bytes % PS1_ISO_BLOCK_BYTES);
	return e->lba < blocks && n <= blocks - e->lba;
}
static int directory(const struct ps1_iso_extent *e)
{
	return e->bytes && e->bytes <= PS1_ISO_DIRECTORY_BYTES && !(e->bytes % PS1_ISO_BLOCK_BYTES);
}
static int valid(const struct ps1_iso *iso)
{
	return iso && iso->disc.file.v && iso->disc.file.v->mounted &&
		iso->blocks >= 18 && iso->blocks <= iso->disc.sectors &&
		iso->pvd_lba >= 16 && iso->pvd_lba < 48 && iso->pvd_lba < iso->blocks &&
		iso->disc.sectors <= PS1_DISC_MAX_SECTORS &&
		range(&iso->root, iso->blocks) && directory(&iso->root);
}
static int block(const struct ps1_disc *disc, uint32_t lba, uint8_t *dst)
{
	uint8_t raw[PS1_DISC_SECTOR_BYTES];
	int rc = ps1_disc_read(disc, lba, raw, sizeof(raw));
	if (rc) return rc == PS1_DISC_IO ? PS1_ISO_IO : PS1_ISO_FORMAT;
	memcpy(dst, raw + (raw[15] == PS1_DISC_MODE1 ? 16 : 24), PS1_ISO_BLOCK_BYTES);
	return PS1_ISO_OK;
}
static int record(const uint8_t *p, unsigned available, uint32_t blocks,
	struct ps1_iso_extent *e, int *is_dir)
{
	uint32_t sequence;
	if (available < 34 || p[0] < 34 || p[0] > available || !p[32] ||
		33u + p[32] + !(p[32] & 1u) > p[0] ||
		!dual(p + 2, 4, &e->lba) || !dual(p + 10, 4, &e->bytes) ||
		!dual(p + 28, 2, &sequence) || sequence != 1 || !range(e, blocks))
		return PS1_ISO_FORMAT;
	if (p[1] || p[26] || p[27] || (p[25] & ~3u)) return PS1_ISO_UNSUPPORTED;
	*is_dir = !!(p[25] & 2u);
	if (*is_dir && !directory(e)) return PS1_ISO_FORMAT;
	return PS1_ISO_OK;
}
int ps1_iso_mount(const struct ps1_disc *disc, struct ps1_iso *out)
{
	struct ps1_iso candidate;
	uint8_t data[PS1_ISO_BLOCK_BYTES];
	int found = 0;
	if (!disc || !out || !disc->file.v || !disc->file.v->mounted ||
		disc->sectors < 18 || disc->sectors > PS1_DISC_MAX_SECTORS) return PS1_ISO_ARGUMENT;
	memset(&candidate, 0, sizeof(candidate)); candidate.disc = *disc;
	for (uint32_t lba = 16; lba < 48 && lba < disc->sectors; lba++) {
		uint32_t value;
		if (found && lba >= candidate.blocks) return PS1_ISO_FORMAT;
		int dir, rc = block(disc, lba, data);
		if (rc) return rc;
		if (memcmp(data + 1, "CD001", 5) || data[6] != 1) return PS1_ISO_FORMAT;
		if (data[0] == 255) {
			if (!found || lba >= candidate.blocks) return PS1_ISO_FORMAT;
			*out = candidate; return PS1_ISO_OK;
		}
		if (data[0] > 3) return PS1_ISO_FORMAT;
		if (data[0] != 1) continue; /* use only the primary tree */
		candidate.pvd_lba = lba;
		if (found || !dual(data + 80, 4, &candidate.blocks) ||
			candidate.blocks <= lba || candidate.blocks > disc->sectors ||
			!dual(data + 128, 2, &value) || value != PS1_ISO_BLOCK_BYTES ||
			data[881] != 1) return PS1_ISO_FORMAT;
		if (!dual(data + 120, 2, &value) || value != 1 ||
			!dual(data + 124, 2, &value) || value != 1) return PS1_ISO_UNSUPPORTED;
		rc = record(data + 156, PS1_ISO_BLOCK_BYTES - 156, candidate.blocks, &candidate.root, &dir);
		if (rc) return rc;
		if (!dir || data[188] != 1 || data[189]) return PS1_ISO_FORMAT;
		found = 1;
	}
	return PS1_ISO_FORMAT; /* bounded descriptor set must terminate */
}
int ps1_iso_read(const struct ps1_iso *iso, const struct ps1_iso_extent *file,
	uint32_t offset, void *dst, uint32_t bytes)
{
	uint8_t data[PS1_ISO_BLOCK_BYTES];
	uint32_t done = 0;
	if (!valid(iso) || !file || !range(file, iso->blocks) || (!dst && bytes) ||
		(uintptr_t)dst > (uintptr_t)-1 - bytes || offset > file->bytes ||
		bytes > file->bytes - offset) return PS1_ISO_ARGUMENT;
	while (done < bytes) {
		uint32_t position = offset + done, at = position % PS1_ISO_BLOCK_BYTES;
		uint32_t n = PS1_ISO_BLOCK_BYTES - at;
		int rc = block(&iso->disc, file->lba + position / PS1_ISO_BLOCK_BYTES, data);
		if (rc) { memset(dst, 0, bytes); return rc; }
		if (n > bytes - done) n = bytes - done;
		memcpy((uint8_t *)dst + done, data + at, n); done += n;
	}
	return PS1_ISO_OK;
}
static unsigned upper(unsigned c) { return c >= 'a' && c <= 'z' ? c - 32u : c; }
static int same(const uint8_t *a, const char *b, unsigned n)
{
	for (unsigned i = 0; i < n; i++) if (upper(a[i]) != upper((uint8_t)b[i])) return 0;
	return 1;
}
static int separator(unsigned c) { return c == '/' || c == '\\'; }
static int name_char(unsigned c)
{
	return (upper(c) >= 'A' && upper(c) <= 'Z') || (c >= '0' && c <= '9') ||
		c == '_' || c == '.' || c == '-' || c == ';';
}
static int lookup(const struct ps1_iso *iso, const struct ps1_iso_extent *parent,
	const char *name, unsigned length, int want_dir, struct ps1_iso_extent *out)
{
	uint8_t data[PS1_ISO_BLOCK_BYTES];
	struct ps1_iso_extent match = {0, 0};
	int found = 0, version = 0;
	for (unsigned i = 0; i < length; i++) version |= name[i] == ';';
	for (uint32_t offset = 0; offset < parent->bytes; offset += PS1_ISO_BLOCK_BYTES) {
		int rc = ps1_iso_read(iso, parent, offset, data, sizeof(data));
		if (rc) return rc;
		for (unsigned at = 0; at < sizeof(data) && data[at]; at += data[at]) {
			struct ps1_iso_extent e;
			const uint8_t *p = data + at;
			int dir, matched;
			rc = record(p, sizeof(data) - at, iso->blocks, &e, &dir);
			if (rc) return rc;
			if (p[32] == 1 && p[33] <= 1) continue; /* never traverse . or .. */
			for (unsigned i = 0; i < p[32]; i++) if (!name_char(p[33 + i])) return PS1_ISO_FORMAT;
			matched = p[32] == length && same(p + 33, name, length);
			if (!want_dir && !version && p[32] == length + 2u &&
				p[33 + length] == ';' && p[34 + length] == '1' && same(p + 33, name, length)) matched = 1;
			if (matched && dir == want_dir) {
				if (found) return PS1_ISO_FORMAT; /* no ambiguous first-match boot */
				match = e; found = 1;
			}
		}
	}
	if (!found) return PS1_ISO_NOT_FOUND;
	*out = match; return PS1_ISO_OK;
}
int ps1_iso_find(const struct ps1_iso *iso, const char *path, struct ps1_iso_extent *out)
{
	struct ps1_iso_extent parent;
	unsigned length = 0, at = 0, depth = 0;
	if (!valid(iso) || !path || !out) return PS1_ISO_ARGUMENT;
	while (length < PS1_ISO_PATH_BYTES && path[length]) length++;
	if (!length || length == PS1_ISO_PATH_BYTES) return PS1_ISO_ARGUMENT;
	if (separator((uint8_t)path[at])) at++;
	parent = iso->root;
	while (at < length) {
		unsigned start = at;
		while (at < length && !separator((uint8_t)path[at])) {
			if (!name_char((uint8_t)path[at])) return PS1_ISO_ARGUMENT;
			at++;
		}
		if (at == start || ++depth > 8 ||
			(at - start == 1 && path[start] == '.') ||
			(at - start == 2 && path[start] == '.' && path[start + 1] == '.')) return PS1_ISO_ARGUMENT;
		int dir = at < length;
		int rc = lookup(iso, &parent, path + start, at - start, dir, &parent);
		if (rc) return rc;
		if (!dir) { *out = parent; return PS1_ISO_OK; }
		at++;
	}
	return PS1_ISO_ARGUMENT;
}
static int space(unsigned c) { return c == ' ' || c == '\t'; }
static int hex(const uint8_t *p, unsigned n, uint32_t *out)
{
	uint32_t value = 0;
	if (n > 2 && p[0] == '0' && upper(p[1]) == 'X') { p += 2; n -= 2; }
	if (!n || n > 8) return 0;
	for (unsigned i = 0; i < n; i++) {
		unsigned c = upper(p[i]), digit;
		if (c >= '0' && c <= '9') digit = c - '0';
		else if (c >= 'A' && c <= 'F') digit = c - 'A' + 10u;
		else return 0;
		value = (value << 4) | digit;
	}
	*out = value; return 1;
}
static int cnf(const uint8_t *p, unsigned n, char *path, uint32_t *stack)
{
	unsigned at = 0, seen = 0;
	while (at < n) {
		unsigned start = at, end, key_end, value;
		while (at < n && p[at] != '\r' && p[at] != '\n' && p[at]) at++;
		end = at;
		if (at < n && !p[at]) {
			for (unsigned i = at; i < n; i++) if (p[i]) return PS1_ISO_FORMAT;
			at = n;
		} else if (at < n) at++;
		while (start < end && space(p[start])) start++;
		while (end > start && space(p[end - 1])) end--;
		if (start == end || p[start] == '#' || p[start] == ';') continue;
		value = start;
		while (value < end && p[value] != '=') value++;
		if (value == end) return PS1_ISO_FORMAT;
		key_end = value++;
		while (key_end > start && space(p[key_end - 1])) key_end--;
		while (value < end && space(p[value])) value++;
		unsigned bit;
		if (key_end - start == 4 && same(p + start, "BOOT", 4)) bit = 1;
		else if (key_end - start == 5 && same(p + start, "STACK", 5)) bit = 2;
		else if (key_end - start == 3 && same(p + start, "TCB", 3)) bit = 4;
		else if (key_end - start == 5 && same(p + start, "EVENT", 5)) bit = 8;
		else return PS1_ISO_UNSUPPORTED;
		if (seen & bit) return PS1_ISO_FORMAT;
		seen |= bit;
		if (bit == 1) {
			if (end - value <= 6 || !same(p + value, "CDROM:", 6)) return PS1_ISO_FORMAT;
			value += 6;
			if (end - value >= PS1_ISO_PATH_BYTES) return PS1_ISO_UNSUPPORTED;
			memcpy(path, p + value, end - value); path[end - value] = 0;
		} else {
			uint32_t v;
			if (!hex(p + value, end - value, &v)) return PS1_ISO_FORMAT;
			if ((bit == 4 && v != 4) || (bit == 8 && v != 16)) return PS1_ISO_UNSUPPORTED;
			if (bit == 2) {
				uint32_t segment = v & 0xe0000000u, offset = v & 0x1fffffffu;
				if (v && ((segment != 0 && segment != 0x80000000u && segment != 0xa0000000u) ||
					offset < 0x10000u || offset > PS1_RAM_BYTES || (v & 3u))) return PS1_ISO_FORMAT;
				*stack = v;
			}
		}
	}
	return seen & 1u ? PS1_ISO_OK : PS1_ISO_FORMAT;
}
static int boot_file(const struct ps1_iso *iso, struct ps1_iso_extent *out,
	char path[PS1_ISO_PATH_BYTES], uint32_t *stack)
{
	struct ps1_iso_extent file;
	uint8_t data[PS1_ISO_BLOCK_BYTES];
	int rc;
	rc = ps1_iso_find(iso, "SYSTEM.CNF;1", &file);
	if (rc == PS1_ISO_NOT_FOUND) memcpy(path, "PSX.EXE;1", 10);
	else {
		if (rc) return rc;
		if (!file.bytes || file.bytes > sizeof(data)) return PS1_ISO_UNSUPPORTED;
		rc = ps1_iso_read(iso, &file, 0, data, file.bytes);
		if (rc) return rc;
		rc = cnf(data, file.bytes, path, stack);
		if (rc) return rc;
	}
	return ps1_iso_find(iso, path, out);
}
static int boot_header(const struct ps1_iso *iso, const struct ps1_iso_extent *file,
	uint32_t stack, ps1_exe_info *info)
{
	uint8_t data[PS1_ISO_BLOCK_BYTES];
	int rc;
	if (file->bytes < PS1_EXE_HEADER_BYTES) return PS1_ISO_EXE;
	rc = ps1_iso_read(iso, file, 0, data, sizeof(data));
	if (rc) return rc;
	if (ps1_exe_inspect(data, file->bytes, info) || info->ram_offset < 0x10000u) return PS1_ISO_EXE;
	if (stack) info->sp = stack;
	if ((info->sp & 0x1fffffffu) < 0x10000u) return PS1_ISO_EXE;
	return PS1_ISO_OK;
}
int ps1_iso_load_boot(const struct ps1_iso *iso, void *ram, uint32_t ram_bytes, ps1_exe_info *out)
{
	struct ps1_iso_extent file;
	char path[PS1_ISO_PATH_BYTES];
	uint32_t stack = 0, done = 0;
	ps1_exe_info info;
	int rc;
	if (!valid(iso) || !ram || ((uintptr_t)ram & 3u) || ram_bytes < PS1_RAM_BYTES || !out ||
		(uintptr_t)ram > (uintptr_t)-1 - PS1_RAM_BYTES) return PS1_ISO_ARGUMENT;
	rc = boot_file(iso, &file, path, &stack);
	if (!rc) rc = boot_header(iso, &file, stack, &info);
	if (rc) return rc;
	while (done < info.load_size) {
		uint32_t n = info.load_size - done;
		if (n > PS1_ISO_BLOCK_BYTES) n = PS1_ISO_BLOCK_BYTES;
		rc = ps1_iso_read(iso, &file, PS1_EXE_HEADER_BYTES + done,
			(uint8_t *)ram + info.ram_offset + done, n);
		if (rc) {
			memset((uint8_t *)ram + info.ram_offset, 0, info.load_size);
			return rc;
		}
		done += n;
	}
	*out = info; return PS1_ISO_OK;
}
static int letter(unsigned c) { return upper(c) >= 'A' && upper(c) <= 'Z'; }
static int digit(unsigned c) { return c >= '0' && c <= '9'; }
static unsigned serial(const char *path, char id[10])
{
	const char *base = path;
	unsigned n = 0, at;
	for (at = 0; path[at]; at++) if (separator((uint8_t)path[at])) base = path + at + 1;
	while (base[n] && base[n] != ';') n++;
	if (base[n] && (base[n] != ';' || base[n + 1] != '1' || base[n + 2])) return PS1_ISO_REGION_UNKNOWN;
	if (n != 9 && n != 11) return PS1_ISO_REGION_UNKNOWN;
	for (at = 0; at < 4; at++) if (!letter((uint8_t)base[at])) return PS1_ISO_REGION_UNKNOWN;
	if (n == 11 && (base[4] != '_' || base[8] != '.')) return PS1_ISO_REGION_UNKNOWN;
	for (at = 0; at < 5; at++) {
		unsigned pos = n == 9 ? at + 4 : at < 3 ? at + 5 : at + 6;
		if (!digit((uint8_t)base[pos])) return PS1_ISO_REGION_UNKNOWN;
	}
	/* Only the supported SxE/SxP/SxU families populate controller identity.
	 * Other canonical-looking homebrew names remain unrecognized. */
	if (upper((uint8_t)base[0]) != 'S' ||
		(upper((uint8_t)base[1]) != 'L' && upper((uint8_t)base[1]) != 'C' && upper((uint8_t)base[1]) != 'I') ||
		(upper((uint8_t)base[2]) != 'E' && upper((uint8_t)base[2]) != 'P' && upper((uint8_t)base[2]) != 'U'))
		return PS1_ISO_REGION_UNKNOWN;
	for (at = 0; at < 4; at++) id[at] = upper((uint8_t)base[at]);
	for (at = 0; at < 5; at++) id[at + 4] = base[n == 9 ? at + 4 : at < 3 ? at + 5 : at + 6];
	id[9] = 0;
	return id[2] == 'E' ? PS1_ISO_REGION_EU : id[2] == 'P' ? PS1_ISO_REGION_JP :
		id[2] == 'U' ? PS1_ISO_REGION_US : PS1_ISO_REGION_UNKNOWN;
}
int ps1_iso_boot_inspect(const struct ps1_iso *iso, struct ps1_iso_boot *out)
{
	struct ps1_iso_boot boot;
	uint8_t data[PS1_ISO_BLOCK_BYTES];
	uint32_t stack = 0;
	unsigned region, length = 0;
	int rc;
	if (!valid(iso) || !out) return PS1_ISO_ARGUMENT;
	memset(&boot, 0, sizeof(boot));
	rc = boot_file(iso, &boot.file, boot.path, &stack);
	if (!rc) rc = boot_header(iso, &boot.file, stack, &boot.exe);
	if (rc) return rc;
	rc = block(&iso->disc, iso->pvd_lba, data);
	if (rc) return rc;
	for (; length < 32 && data[40 + length]; length++) {
		if (data[40 + length] < 32 || data[40 + length] > 126) return PS1_ISO_FORMAT;
		boot.label[length] = data[40 + length];
	}
	for (unsigned i = length; i < 32; i++) if (data[40 + i] && data[40 + i] != ' ') return PS1_ISO_FORMAT;
	while (length && boot.label[length - 1] == ' ') boot.label[--length] = 0;
	boot.region = serial(boot.path, boot.id);
	rc = block(&iso->disc, 4, data);
	if (rc) return rc;
	region = !memcmp(data + 60, "Inc.", 4) ? PS1_ISO_REGION_JP :
		(!memcmp(data + 60, "Amer  ica", 9) || !memcmp(data + 60, "of America", 10)) ? PS1_ISO_REGION_US :
		!memcmp(data + 60, "Euro pe", 7) ? PS1_ISO_REGION_EU : PS1_ISO_REGION_UNKNOWN;
	if (region && boot.region && region != boot.region) return PS1_ISO_FORMAT;
	if (region) boot.region = region;
	*out = boot; return PS1_ISO_OK;
}
int ps1_iso_probe(const fat_file *file, struct ps1_iso_boot *out)
{
	struct ps1_disc disc;
	struct ps1_iso iso;
	int rc;
	if (!file || !out) return PS1_ISO_ARGUMENT;
	rc = ps1_disc_open(file, &disc);
	if (rc) return rc == PS1_DISC_ARGUMENT ? PS1_ISO_ARGUMENT : PS1_ISO_FORMAT;
	rc = ps1_iso_mount(&disc, &iso);
	return rc ? rc : ps1_iso_boot_inspect(&iso, out);
}
