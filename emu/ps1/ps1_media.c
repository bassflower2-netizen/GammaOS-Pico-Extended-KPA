/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ps1_media.h"
#include <string.h>

struct token { const char *p; size_t n; int quoted; };
static unsigned upper(unsigned c) { return c >= 'a' && c <= 'z' ? c - 32u : c; }
static int equal(const struct token *t, const char *s)
{
	size_t n = 0;
	while (s[n]) n++;
	if (n != t->n) return 0;
	for (size_t i = 0; i < n; i++) if (upper((uint8_t)t->p[i]) != (unsigned)s[i]) return 0;
	return 1;
}
static int next(const char **cursor, const char *end, struct token *t)
{
	const char *p = *cursor, *start;
	while (p < end && (*p == ' ' || *p == '\t')) p++;
	if (p == end) { *cursor = p; return 0; }
	t->quoted = *p == '"';
	start = p + t->quoted; p = start;
	if (t->quoted) {
		while (p < end && *p != '"') p++;
		if (p == end) return -1;
	} else {
		while (p < end && *p != ' ' && *p != '\t') { if (*p == '"') return -1; p++; }
	}
	t->p = start; t->n = p - start;
	if (t->quoted) p++;
	if (p < end && *p != ' ' && *p != '\t') return -1;
	*cursor = p; return 1;
}
static int safe_path(const char *p, size_t n, int absolute)
{
	size_t start = absolute ? 1u : 0u;
	if (!n || n >= PS1_MEDIA_PATH_BYTES || (absolute && p[0] != '/') ||
		(!absolute && (p[0] == '/' || p[0] == '\\'))) return 0;
	for (size_t i = start; i <= n; i++) {
		unsigned c = i == n ? '/' : (uint8_t)p[i];
		if (c == '/' || (!absolute && c == '\\')) {
			size_t length = i - start;
			if (!length || p[start] == ' ' || p[i - 1] == ' ' ||
				(length == 1 && p[start] == '.') ||
				(length == 2 && p[start] == '.' && p[start + 1] == '.')) return 0;
			start = i + 1;
		} else if (c < 32 || c == 127 || c == ':' || c == '"' || c == '*' || c == '?' || c == '<' || c == '>' || c == '|' || c == '\\')
			return 0;
	}
	return 1;
}
static int msf(const struct token *t, uint32_t *frames)
{
	unsigned v[3];
	if (t->quoted || t->n != 8 || t->p[2] != ':' || t->p[5] != ':') return 0;
	for (unsigned i = 0; i < 3; i++) {
		unsigned at = i * 3u;
		if (t->p[at] < '0' || t->p[at] > '9' || t->p[at + 1] < '0' || t->p[at + 1] > '9') return 0;
		v[i] = (t->p[at] - '0') * 10u + t->p[at + 1] - '0';
	}
	if (v[1] >= 60 || v[2] >= 75) return 0;
	*frames = (v[0] * 60u + v[1]) * 75u + v[2]; return 1;
}
int ps1_cue_parse(const char *text, size_t bytes, struct ps1_cue *out)
{
	struct ps1_cue cue;
	size_t at = 0;
	unsigned flags = 0;
	if (!text || !out || !bytes) return PS1_ISO_ARGUMENT;
	if (bytes > PS1_CUE_MAX_BYTES) return PS1_ISO_UNSUPPORTED;
	for (size_t i = 0; i < bytes; i++) {
		unsigned c = (uint8_t)text[i];
		if ((!c || c < 32 || c == 127) && c != '\t' && c != '\r' && c != '\n') return PS1_ISO_FORMAT;
	}
	if (bytes >= 3 && (uint8_t)text[0] == 0xef && (uint8_t)text[1] == 0xbb && (uint8_t)text[2] == 0xbf) at = 3;
	memset(&cue, 0, sizeof(cue));
	while (at < bytes) {
		size_t start = at;
		struct token cmd, args[2], extra;
		int count = 0, rc;
		while (at < bytes && text[at] != '\r' && text[at] != '\n') at++;
		const char *p = text + start, *end = text + at;
		if (at < bytes) at++;
		if ((size_t)(end - p) > 384) return PS1_ISO_UNSUPPORTED;
		rc = next(&p, end, &cmd);
		if (rc < 0 || (rc && cmd.quoted)) return PS1_ISO_FORMAT;
		if (!rc || equal(&cmd, "REM")) continue;
		while (count < 2 && (rc = next(&p, end, &args[count])) > 0) count++;
		if (rc < 0 || next(&p, end, &extra) != 0) return PS1_ISO_FORMAT;
		if (equal(&cmd, "FILE")) {
			if (count != 2 || !safe_path(args[0].p, args[0].n, 0)) return PS1_ISO_FORMAT;
			if (flags || args[1].quoted || !equal(&args[1], "BINARY")) return PS1_ISO_UNSUPPORTED;
			for (size_t i = 0; i < args[0].n; i++) cue.file[i] = args[0].p[i] == '\\' ? '/' : args[0].p[i];
			flags |= 1;
		} else if (equal(&cmd, "TRACK")) {
			if (count != 2 || !(flags & 1)) return PS1_ISO_FORMAT;
			if (cue.track_count && !(flags & 4)) return PS1_ISO_FORMAT;
			if (cue.track_count == PS1_MEDIA_MAX_TRACKS || args[0].quoted || args[0].n != 2 ||
				args[0].p[0] < '0' || args[0].p[0] > '9' || args[0].p[1] < '0' || args[0].p[1] > '9' ||
				(unsigned)((args[0].p[0] - '0') * 10 + args[0].p[1] - '0') != cue.track_count + 1u || args[1].quoted)
				return PS1_ISO_UNSUPPORTED;
			if (!cue.track_count) {
				cue.source_bytes = PS1_DISC_SECTOR_BYTES;
				if (equal(&args[1], "MODE1/2048")) { cue.mode = PS1_DISC_MODE1; cue.source_bytes = PS1_DISC_DATA_BYTES; }
				else if (equal(&args[1], "MODE1/2352")) cue.mode = PS1_DISC_MODE1;
				else if (equal(&args[1], "MODE2/2352")) cue.mode = PS1_DISC_MODE2;
				else return PS1_ISO_UNSUPPORTED;
				cue.track[0].mode = cue.mode;
			} else {
				if (cue.source_bytes != PS1_DISC_SECTOR_BYTES || !equal(&args[1], "AUDIO")) return PS1_ISO_UNSUPPORTED;
				cue.track[cue.track_count].mode = PS1_MEDIA_AUDIO;
			}
			cue.track_count++; flags = 3;
		} else if (equal(&cmd, "INDEX")) {
			uint32_t frames;
			if (count != 2 || !(flags & 2) || args[0].quoted || !msf(&args[1], &frames)) return PS1_ISO_FORMAT;
			if (equal(&args[0], "00")) {
				return PS1_ISO_UNSUPPORTED; /* declared pregap changes TOC, not only file offset */
			} else if (equal(&args[0], "01")) {
				if (flags & 4) return PS1_ISO_FORMAT;
				if (cue.track_count > 1 && frames <= cue.track[cue.track_count - 2].index01) return PS1_ISO_FORMAT;
				cue.track[cue.track_count - 1].index01 = frames;
				if (cue.track_count == 1) cue.index01 = frames;
				flags |= 4;
			} else return PS1_ISO_UNSUPPORTED;
		} else if (equal(&cmd, "PREGAP")) {
			uint32_t frames;
			if (count != 1 || !(flags & 2) || (flags & (4 | 16)) || !msf(&args[0], &frames)) return PS1_ISO_FORMAT;
			if (frames) return PS1_ISO_UNSUPPORTED;
			flags |= 16;
		} else if (equal(&cmd, "TITLE") || equal(&cmd, "PERFORMER")) {
			if (count != 1) return PS1_ISO_FORMAT;
		} else return PS1_ISO_UNSUPPORTED;
	}
	if ((flags & 7) != 7) return PS1_ISO_FORMAT;
	*out = cue; return PS1_ISO_OK;
}
static int disc_result(int rc)
{ return rc == PS1_DISC_IO ? PS1_ISO_IO : rc == PS1_DISC_ARGUMENT ? PS1_ISO_ARGUMENT : PS1_ISO_FORMAT; }
int ps1_media_open_toc(fat_vol *vol, const char *path, struct ps1_media *out)
{
	struct ps1_media media;
	fat_file selected, track;
	uint8_t raw[PS1_DISC_SECTOR_BYTES];
	size_t length = 0;
	int rc;
	if (!vol || !vol->mounted || !path || !out) return PS1_ISO_ARGUMENT;
	memset(&media, 0, sizeof(media));
	while (length < PS1_MEDIA_PATH_BYTES && path[length]) length++;
	if (!safe_path(path, length, 1)) return PS1_ISO_ARGUMENT;
	struct token extension = {path + (length >= 4 ? length - 4 : length), length >= 4 ? 4u : 0u, 0};
	if (!equal(&extension, ".CUE") && !equal(&extension, ".BIN") && !equal(&extension, ".ISO")) return PS1_ISO_UNSUPPORTED;
	if (fat_open(vol, path, &selected)) return PS1_ISO_IO;
	if (equal(&extension, ".CUE")) {
		char text[PS1_CUE_MAX_BYTES], resolved[PS1_MEDIA_PATH_BYTES];
		struct ps1_cue cue;
		size_t directory = 0, name = 0;
		if (!selected.size) return PS1_ISO_FORMAT;
		if (selected.size > sizeof(text)) return PS1_ISO_UNSUPPORTED;
		if (fat_read(&selected, 0, text, selected.size) != selected.size) return PS1_ISO_IO;
		rc = ps1_cue_parse(text, selected.size, &cue);
		if (rc) return rc;
		for (size_t i = 0; i < length; i++) if (path[i] == '/') directory = i + 1;
		while (cue.file[name]) name++;
		if (name >= sizeof(resolved) - directory) return PS1_ISO_UNSUPPORTED;
		memcpy(resolved, path, directory); memcpy(resolved + directory, cue.file, name + 1);
		if (fat_open(vol, resolved, &track)) return PS1_ISO_IO;
		uint32_t total = track.size / cue.source_bytes;
		if (cue.index01 >= total || total - cue.index01 > PS1_DISC_MAX_SECTORS) return PS1_ISO_FORMAT;
		media.track_count = cue.track_count; media.sectors = total - cue.index01;
		for (unsigned i = 0; i < cue.track_count; i++) {
			uint32_t end = i + 1u < cue.track_count ? cue.track[i + 1].index01 : total;
			if (cue.track[i].index01 >= end || end > total) return PS1_ISO_FORMAT;
			media.track[i].start = cue.track[i].index01 - cue.index01;
			media.track[i].sectors = end - cue.track[i].index01; media.track[i].mode = cue.track[i].mode;
		}
		rc = cue.source_bytes == PS1_DISC_DATA_BYTES ?
			ps1_disc_open_cooked(&track, cue.index01, media.track[0].sectors, &media.data) :
			ps1_disc_open_track(&track, cue.index01, media.track[0].sectors, cue.mode, &media.data);
	} else if (equal(&extension, ".ISO"))
		rc = ps1_disc_open_cooked(&selected, 0, selected.size / PS1_DISC_DATA_BYTES, &media.data);
	else rc = ps1_disc_open(&selected, &media.data);
	if (rc) return disc_result(rc);
	if (!media.track_count) {
		media.track_count = 1; media.sectors = media.track[0].sectors = media.data.sectors;
		media.track[0].mode = media.data.mode;
	}
	rc = ps1_disc_read(&media.data, 0, raw, sizeof(raw));
	if (rc) return disc_result(rc);
	*out = media; return PS1_ISO_OK;
}
int ps1_media_open(fat_vol *vol, const char *path, struct ps1_disc *out)
{
	struct ps1_media media;
	int rc;
	if (!out) return PS1_ISO_ARGUMENT;
	rc = ps1_media_open_toc(vol, path, &media);
	if (!rc) *out = media.data;
	return rc;
}
int ps1_media_read_cdda(const struct ps1_media *media, uint32_t lba, void *dst, size_t bytes)
{
	uint32_t position = 0;
	if (!dst || bytes != PS1_DISC_SECTOR_BYTES || (uintptr_t)dst > (uintptr_t)-1 - bytes) return PS1_ISO_ARGUMENT;
	memset(dst, 0, bytes);
	if (!media || !media->track_count || media->track_count > PS1_MEDIA_MAX_TRACKS ||
		!media->data.file.v || !media->data.file.v->mounted || media->data.source_bytes != PS1_DISC_SECTOR_BYTES ||
		media->sectors > PS1_DISC_MAX_SECTORS || media->data.file.size % PS1_DISC_SECTOR_BYTES ||
		media->data.first_sector >= media->data.file.size / PS1_DISC_SECTOR_BYTES ||
		media->sectors > media->data.file.size / PS1_DISC_SECTOR_BYTES - media->data.first_sector ||
		lba < media->data.sectors || lba >= media->sectors) return PS1_ISO_ARGUMENT;
	for (unsigned i = 0; i < media->track_count; i++) {
		if (media->track[i].start != position || !media->track[i].sectors ||
			media->track[i].sectors > media->sectors - position ||
			(i == 0 ? media->track[0].sectors != media->data.sectors ||
				media->track[0].mode != media->data.mode ||
				(media->data.mode != PS1_DISC_MODE1 && media->data.mode != PS1_DISC_MODE2) :
				media->track[i].mode != PS1_MEDIA_AUDIO)) return PS1_ISO_ARGUMENT;
		position += media->track[i].sectors;
	}
	if (position != media->sectors) return PS1_ISO_ARGUMENT;
	fat_file file = media->data.file;
	if (fat_read(&file, (media->data.first_sector + lba) * PS1_DISC_SECTOR_BYTES, dst, bytes) != bytes) {
		memset(dst, 0, bytes); return PS1_ISO_IO;
	}
	return PS1_ISO_OK;
}
int ps1_media_probe(fat_vol *vol, const char *path, struct ps1_iso_boot *out)
{
	struct ps1_disc disc;
	struct ps1_iso iso;
	int rc;
	if (!out) return PS1_ISO_ARGUMENT;
	rc = ps1_media_open(vol, path, &disc);
	if (!rc) rc = ps1_iso_mount(&disc, &iso);
	return rc ? rc : ps1_iso_boot_inspect(&iso, out);
}
