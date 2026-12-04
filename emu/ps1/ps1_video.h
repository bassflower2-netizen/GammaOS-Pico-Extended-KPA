/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_PS1_VIDEO_H
#define PICO_PS1_VIDEO_H
#include "../../cores/pcsx-rearmed-pico/ps1_blob_abi.h"
#define PS1_VIDEO_MAX_W 1024u
#define PS1_VIDEO_MAX_H 512u
#define PS1_VIDEO_PIXELS (PS1_VIDEO_MAX_W * PS1_VIDEO_MAX_H)
/* Native little-endian PS1 BGR555/BGR888 to tightly packed RGB565, including
 * output placement and black borders. NULL pixels mean blanking. Invalid
 * geometry, span, aliases or capacity reject before any destination write. */
int ps1_video_rgb565(uint16_t *, uint32_t, const struct ps1_blob_frame *);
/* Same cold profile as the pinned counter implementation, rounded to milli-Hz. */
uint32_t ps1_video_fps_milli(uint32_t region, uint32_t fractional);
/* Libretro/PJ joypad bits to active-high PS1 digital-controller bits. */
uint16_t ps1_input_pad(uint16_t);
#endif
