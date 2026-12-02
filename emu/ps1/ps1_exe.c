/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ps1_exe.h"
#include <stddef.h>
#include <string.h>

static uint32_t le32(const uint8_t *p)
{
	return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
		(uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static int ram_offset(uint32_t address, int stack, uint32_t *offset)
{
	uint32_t segment = address & 0xe0000000u;
	uint32_t physical = address & 0x1fffffffu;
	if (segment != 0 && segment != 0x80000000u && segment != 0xa0000000u)
		return 0;
	if (physical > PS1_RAM_BYTES || (!stack && physical == PS1_RAM_BYTES))
		return 0;
	*offset = physical;
	return 1;
}

int ps1_exe_inspect(const uint8_t header[PS1_EXE_HEADER_BYTES],
	uint32_t file_size, ps1_exe_info *out)
{
	ps1_exe_info info;
	uint32_t entry_offset, stack_offset, stack_base, stack_add;
	if (!header || !out) return PS1_EXE_ARGUMENT;
	if (file_size < PS1_EXE_HEADER_BYTES || memcmp(header, "PS-X EXE", 8))
		return PS1_EXE_FORMAT;
	info.pc = le32(header + 0x10);
	info.gp = le32(header + 0x14);
	info.load_address = le32(header + 0x18);
	info.load_size = le32(header + 0x1c);
	if (!info.load_size || (info.load_size & 3u) ||
		file_size - PS1_EXE_HEADER_BYTES != info.load_size)
		return PS1_EXE_FORMAT;
	if ((info.pc & 3u) || (info.load_address & 3u) ||
		!ram_offset(info.load_address, 0, &info.ram_offset) ||
		info.load_size > PS1_RAM_BYTES - info.ram_offset ||
		!ram_offset(info.pc, 0, &entry_offset) ||
		entry_offset < info.ram_offset ||
		entry_offset - info.ram_offset >= info.load_size)
		return PS1_EXE_RANGE;
	/* These fields are unused by the pinned PCSX standalone EXE loader. Do not
	 * silently claim to initialize them; a later loader can add explicit support. */
	if (le32(header + 0x24) || le32(header + 0x2c))
		return PS1_EXE_UNSUPPORTED;
	stack_base = le32(header + 0x30);
	stack_add = le32(header + 0x34);
	if (!stack_base) {
		if (stack_add) return PS1_EXE_RANGE;
		info.sp = 0x801fff00u;
	} else {
		if (stack_add > 0xffffffffu - stack_base) return PS1_EXE_RANGE;
		info.sp = stack_base + stack_add;
		if (!ram_offset(stack_base, 1, &stack_offset) ||
			!ram_offset(info.sp, 1, &stack_offset) || (info.sp & 3u))
			return PS1_EXE_RANGE;
	}
	*out = info;
	return PS1_EXE_OK;
}

int ps1_exe_load(fat_file *file, void *ram, uint32_t ram_bytes,
	ps1_exe_info *out)
{
	uint8_t header[PS1_EXE_HEADER_BYTES];
	ps1_exe_info info;
	uint32_t done = 0;
	int rc;
	if (!file || !file->v || !file->v->mounted || !file->v->rd ||
		!ram || ((uintptr_t)ram & 3u) || ram_bytes < PS1_RAM_BYTES || !out)
		return PS1_EXE_ARGUMENT;
	if (file->size < sizeof(header)) return PS1_EXE_FORMAT;
	if (fat_read(file, 0, header, sizeof(header)) != sizeof(header))
		return PS1_EXE_IO;
	rc = ps1_exe_inspect(header, file->size, &info);
	if (rc) return rc;
	while (done < info.load_size) {
		uint32_t count = info.load_size - done;
		if (count > 32768u) count = 32768u;
		if (fat_read(file, PS1_EXE_HEADER_BYTES + done,
			(uint8_t *)ram + info.ram_offset + done, count) != count) {
			memset((uint8_t *)ram + info.ram_offset, 0, info.load_size);
			return PS1_EXE_IO;
		}
		done += count;
	}
	*out = info;
	return PS1_EXE_OK;
}
