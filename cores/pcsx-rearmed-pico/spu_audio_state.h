/* SPDX-License-Identifier: GPL-2.0-or-later
 * Private same-build native SPU payload. No host pointers or decoder owner. */
#ifndef PCSX_PICO_SPU_AUDIO_STATE_H
#define PCSX_PICO_SPU_AUDIO_STATE_H
#include <stdint.h>
#define PCSX_SPU_XA_FRAMES 44100u
#define PCSX_SPU_CDDA_FRAMES 16384u
#define PCSX_SPU_AUDIO_TAG 0x31464158u /* XAF1, native endian */
struct pcsx_spu_audio_state {
	uint32_t tag, xa_play, xa_feed, cdda_play, cdda_feed, gauss_pos;
	int32_t history[8];
};
/* Called only by the owned SPU participant, after whole-record preflight. */
int pcsx_backend_SPUxa_state(uint32_t *position, int32_t history[8], int restore);
#endif
