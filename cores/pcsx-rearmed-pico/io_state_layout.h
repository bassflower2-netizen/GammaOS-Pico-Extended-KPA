/* SPDX-License-Identifier: GPL-2.0-or-later
 * Same-build native IO prefix; cards, SIO and pad payloads follow in order. */
#ifndef PICO_PCSX_IO_STATE_LAYOUT_H
#define PICO_PCSX_IO_STATE_LAYOUT_H
#include <stddef.h>
#include <stdint.h>
#define PCSX_NATIVE_IO_TAG 0x314f494eu
typedef struct {
	uint32_t meta[9]; /* tag/live/enabled/dirty/exhausted/buttons[2]/connected[2] */
	uint32_t reserved0;
	uint64_t revisions[2];
	uint8_t flags[2], disabled[2];
	uint32_t reserved1;
} PcsxNativeIoState;
typedef char io_state_size[(sizeof(PcsxNativeIoState) == 64) ? 1 : -1];
typedef char io_state_revision_offset[(offsetof(PcsxNativeIoState, revisions) == 40) ? 1 : -1];
#endif
