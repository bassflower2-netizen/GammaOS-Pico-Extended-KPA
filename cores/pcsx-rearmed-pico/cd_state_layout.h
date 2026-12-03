/* SPDX-License-Identifier: GPL-2.0-or-later
 * Same-build native CD binding/cache prefix; never serializes FAT pointers. */
#ifndef PICO_PCSX_CD_STATE_LAYOUT_H
#define PICO_PCSX_CD_STATE_LAYOUT_H
#include <stddef.h>
#include <stdint.h>
#define PCSX_NATIVE_CD_TAG 0x3144434eu
typedef struct {
	uint32_t tag, cached, cached_lba, boot_phase;
	int32_t boot_result, identity_result;
	uint32_t frontend_id, reserved0;
	uint32_t sectors, data_sectors, first_sector, mode, source_bytes, tracks, files, toc_crc;
	uint64_t selection;
	char id[10], label[33];
	uint8_t reserved1[5];
} PcsxNativeCdState;
typedef char cd_state_prefix_size[(sizeof(PcsxNativeCdState) == 120) ? 1 : -1];
typedef char cd_state_selection_offset[(offsetof(PcsxNativeCdState, selection) == 64) ? 1 : -1];
#endif
