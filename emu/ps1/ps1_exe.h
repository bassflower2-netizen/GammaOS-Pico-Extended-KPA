/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_PS1_EXE_H
#define PICO_PS1_EXE_H

#include <stdint.h>
#include "../gba/fat_ro.h"

#define PS1_RAM_BYTES (2u * 1024u * 1024u)
#define PS1_EXE_HEADER_BYTES 2048u

enum ps1_exe_result {
	PS1_EXE_OK = 0,
	PS1_EXE_ARGUMENT = -1,
	PS1_EXE_FORMAT = -2,
	PS1_EXE_RANGE = -3,
	PS1_EXE_IO = -4,
	PS1_EXE_UNSUPPORTED = -5
};

typedef struct {
	uint32_t pc, gp, sp;
	uint32_t load_address, load_size, ram_offset;
} ps1_exe_info;

/* No allocation or fixed device addresses. Accepts the first 2 MiB RAM window
 * in KUSEG/KSEG0/KSEG1; entry must lie in the loaded text. Nonzero separate
 * data/BSS sizes are not supported yet. Header/size rejection leaves out and
 * RAM untouched. On a body read failure the load range is cleared and out is
 * unchanged: the caller must not run this incomplete image. */
int ps1_exe_inspect(const uint8_t header[PS1_EXE_HEADER_BYTES],
	uint32_t file_size, ps1_exe_info *out);
int ps1_exe_load(fat_file *file, void *ram, uint32_t ram_bytes,
	ps1_exe_info *out);

#endif
