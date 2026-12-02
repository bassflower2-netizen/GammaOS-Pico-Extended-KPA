/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_PS1_ISO_H
#define PICO_PS1_ISO_H
#include "ps1_disc.h"
#include "ps1_exe.h"
#define PS1_ISO_BLOCK_BYTES 2048u
#define PS1_ISO_PATH_BYTES 128u
#define PS1_ISO_DIRECTORY_BYTES (256u * 1024u)
enum {
	PS1_ISO_OK = 0, PS1_ISO_ARGUMENT = -1, PS1_ISO_FORMAT = -2,
	PS1_ISO_IO = -3, PS1_ISO_UNSUPPORTED = -4, PS1_ISO_NOT_FOUND = -5,
	PS1_ISO_EXE = -6
};
struct ps1_iso_extent { uint32_t lba, bytes; };
struct ps1_iso {
	struct ps1_disc disc;
	uint32_t blocks;
	struct ps1_iso_extent root;
};
/* Single-volume ISO9660 primary tree, 2048-byte blocks, contiguous extents.
 * No allocation, stdio, recursion, Joliet, multi-extent or interleaved files.
 * Caller keeps disc/FAT alive and all input/output/work areas disjoint. */
int ps1_iso_mount(const struct ps1_disc *disc, struct ps1_iso *out);
/* File-only lookup, ASCII case-insensitive, slash or backslash separators.
 * Up to 8 components/127 bytes; omitted file version means ;1. No dot traversal. */
int ps1_iso_find(const struct ps1_iso *iso, const char *path, struct ps1_iso_extent *out);
/* Exact bounded read. A media failure clears the whole requested output;
 * argument rejection leaves it alone. Mount/find outputs publish on success. */
int ps1_iso_read(const struct ps1_iso *iso, const struct ps1_iso_extent *file,
	uint32_t offset, void *dst, uint32_t bytes);
/* Read SYSTEM.CNF BOOT=cdrom:..., falling back to PSX.EXE;1 only if CNF is
 * absent. CNF <= 2048 bytes; supports STACK and default TCB=4/EVENT=10 (hex).
 * Other counts/keys reject. Strict EXE contract plus load/stack >= 64 KiB.
 * Header/lookup rejection preserves RAM/out. Body failure clears the entire
 * load range; discard that incomplete image. Does not publish CPU registers. */
int ps1_iso_load_boot(const struct ps1_iso *iso, void *ram, uint32_t ram_bytes,
	ps1_exe_info *out);
#endif
