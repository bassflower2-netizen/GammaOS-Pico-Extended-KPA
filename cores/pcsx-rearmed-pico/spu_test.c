/* SPDX-License-Identifier: GPL-2.0-or-later
 * Original 16-byte looping ADPCM block; no ROM, BIOS or recorded audio. */
#include "pcsx_spu.h"
#include "pcsx_memory.h"
#include "pcsx_gpu.h"
#include "pcsx_timing.h"
#include "pcsx_exe.h"
#include "pcsx_state.h"
#include "pcsx_cpu.h"
#include "spu_state_layout.h"
#include "spu_audio_state.h"
#include "r3000a.h"
#include "psxmem.h"
#include "psxhw.h"
#include "psxevents.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct pcm_capture {
	int16_t samples[24576 * 2];
	unsigned frames, calls, rejected;
	int reenter;
	void *arena;
	size_t bytes;
	fat_file *file;
};
static void capture(void *ctx, const int16_t *samples, unsigned frames)
{
	struct pcm_capture *p = ctx;
	assert(samples && frames && p->frames + frames <= 24576);
	memcpy(p->samples + p->frames * 2, samples, frames * 4u);
	p->frames += frames; p->calls++;
	if (p->reenter) {
		psxRegisters old = psxRegs;
		PcsxConfig config = Config;
		assert(pcsx_pico_spu_close() == PCSX_SPU_BUSY);
		assert(pcsx_pico_memory_close() == PCSX_MEMORY_BUSY);
		assert(pcsx_pico_spu_flush(psxRegs.cycle) == PCSX_SPU_BUSY);
		assert(pcsx_pico_spu_open(p->arena, p->bytes, capture, p) == PCSX_SPU_BUSY);
		assert(pcsx_pico_timing_reset(0, 0) < 0 && pcsx_pico_timing_restore() < 0);
		assert(pcsx_pico_boot_exe(p->file, 0, 0) == PS1_EXE_ARGUMENT);
		assert(pcsx_pico_gpu_close() == PCSX_GPU_BUSY && pcsx_pico_gpu_present() == PCSX_GPU_BUSY);
		assert(pcsx_pico_spu_snapshot_capture(NULL, NULL, 0) == PCSX_SPU_BUSY);
		assert(pcsx_pico_cpu_restore(NULL, 0) == PCSX_CPU_BUSY);
		assert(pcsx_pico_spu_snapshot_restore(NULL, 0, NULL, 0) == PCSX_SPU_BUSY);
		assert(pcsx_pico_state_scratch(NULL, 0) == PCSX_STATE_BUSY);
		assert(!memcmp(&old, &psxRegs, sizeof(old)) && !memcmp(&config, &Config, sizeof(config)));
		p->rejected += 11;
	}
}
static void reg16(u32 reg, u16 value) { psxMemWrite16(&psxRegs, reg, value); }
static void reg32(u32 reg, u32 value) { psxMemWrite32(&psxRegs, reg, value); }
static void dma_done(void)
{
	assert(psxRegs.interrupt & (1u << PSXINT_SPUDMA));
	psxRegs.cycle = psxRegs.event_cycles[PSXINT_SPUDMA];
	gen_interupt(&psxRegs.CP0);
	assert(!(psxMemRead32(&psxRegs, 0x1f8010c8) & 0x01000000u));
	assert(psxMemRead32(&psxRegs, 0x1f8010f4) & (1u << 28));
	assert(psxMemRead16(&psxRegs, 0x1f801070) & 8);
	reg32(0x1f8010f4, 0x10900000u); /* acknowledge DMA4, retain its IRQ enable */
	reg16(0x1f801070, 0);
}
static void snapshot_capture(uint8_t *record, size_t bytes, void *scratch, size_t scratch_bytes)
{
	void *token = NULL; size_t used = 123;
	assert(!pcsx_pico_state_begin(record, bytes, PCSX_STATE_WRITE, &token));
	assert(pcsx_pico_state_scratch(record, 32) == PCSX_STATE_ARGUMENT);
	assert(pcsx_pico_state_scratch(&psxRegs, sizeof(psxRegs)) == PCSX_STATE_ARGUMENT);
	assert(pcsx_pico_spu_snapshot_capture(token, (uint8_t *)scratch + 1, scratch_bytes) == PCSX_SPU_ARGUMENT);
	assert(pcsx_pico_spu_snapshot_restore(record, bytes, scratch, scratch_bytes) == PCSX_SPU_BUSY);
	assert(!pcsx_pico_spu_snapshot_capture(token, scratch, scratch_bytes));
	assert(!pcsx_pico_state_finish(token, &used) && used == bytes);
	assert(!pcsx_pico_spu_snapshot_check(record, bytes, psxRegs.cycle));
}
static void snapshot_rejections(const uint8_t *record, size_t bytes, uint8_t *bad, uint8_t *current,
	void *scratch, size_t scratch_bytes)
{
	size_t at = sizeof(SPUFreeze_t) + 4u;
	size_t audio = at + sizeof(SPUOSSFreeze_t) + 0x80000u;
	const struct { size_t offset; uint32_t value; } fields[] = {
		{0, 0x58585858u}, {offsetof(SPUFreeze_t, PluginVersion), 6},
		{offsetof(SPUFreeze_t, Size), 1}, {sizeof(SPUFreeze_t), 0},
		{at + offsetof(SPUOSSFreeze_t, pSpuIrq), 0x80000},
		{at + offsetof(SPUOSSFreeze_t, spuAddr), 0},
		{at + offsetof(SPUOSSFreeze_t, rvb_cur), 0x40000},
		{at + offsetof(SPUOSSFreeze_t, s_chan[0].iCurr), 0x80020},
		{at + offsetof(SPUOSSFreeze_t, s_chan[0].iSBPos), 28},
		{at + offsetof(SPUOSSFreeze_t, s_chan[0].sinc), 0x7fffffffu},
		{at + offsetof(SPUOSSFreeze_t, s_chan[0].ADSRX.State), 4},
		{at + offsetof(SPUOSSFreeze_t, s_chan[0].ADSRX.AttackRate), 128},
		{at + offsetof(SPUOSSFreeze_t, s_chan[0].SB[63]), 0},
		{at + offsetof(SPUOSSFreeze_t, cycles_played), psxRegs.cycle + 0x1000000u},
		{at + offsetof(SPUOSSFreeze_t, xa_left), 1},
		{at + offsetof(SPUOSSFreeze_t, cdda_left), 1},
		{at + offsetof(SPUOSSFreeze_t, xa.freq), 18900},
		{at + offsetof(SPUOSSFreeze_t, xa.pcm[0]), 1},
		{at + offsetof(SPUOSSFreeze_t, XARepeat), 4},
		{audio + offsetof(struct pcsx_spu_audio_state, tag), 0},
		{audio + offsetof(struct pcsx_spu_audio_state, xa_play), PCSX_SPU_XA_FRAMES},
		{audio + offsetof(struct pcsx_spu_audio_state, xa_feed), PCSX_SPU_XA_FRAMES},
		{audio + offsetof(struct pcsx_spu_audio_state, cdda_play), PCSX_SPU_CDDA_FRAMES},
		{audio + offsetof(struct pcsx_spu_audio_state, cdda_feed), PCSX_SPU_CDDA_FRAMES},
		{audio + offsetof(struct pcsx_spu_audio_state, gauss_pos), 4},
		{audio + offsetof(struct pcsx_spu_audio_state, history[0]), 32768},
		{audio + offsetof(struct pcsx_spu_audio_state, history[7]), 0xffff7fffu},
		{audio + sizeof(struct pcsx_spu_audio_state), 1}, /* inactive XA slot */
		{audio + sizeof(struct pcsx_spu_audio_state) + PCSX_SPU_XA_FRAMES * 4u, 1},
		{bytes - 4, 1u << 31},
	};
	snapshot_capture(current, bytes, scratch, scratch_bytes);
	for (unsigned i = 0; i < sizeof(fields) / sizeof(fields[0]); i++) {
		memcpy(bad, record, bytes); memcpy(bad + fields[i].offset, &fields[i].value, 4);
		psxRegisters before = psxRegs; PcsxConfig config = Config;
		assert(pcsx_pico_spu_snapshot_check(bad, bytes, psxRegs.cycle) == PCSX_SPU_FORMAT);
		assert(pcsx_pico_spu_snapshot_restore(bad, bytes, scratch, scratch_bytes) == PCSX_SPU_FORMAT);
		assert(!memcmp(&before, &psxRegs, sizeof(before)) && !memcmp(&config, &Config, sizeof(config)));
		snapshot_capture(bad, bytes, scratch, scratch_bytes);
		assert(!memcmp(bad, current, bytes));
	}
}
static void audio_advance(unsigned frames)
{
	while (frames) {
		unsigned n = frames > 256 ? 256 : frames;
		psxRegs.cycle += n * 768u;
		assert(!pcsx_pico_spu_flush(psxRegs.cycle)); frames -= n;
	}
}
static void xa_pattern(xa_decode_t *xa, int mono, unsigned seed)
{
	memset(xa, 0, sizeof(*xa));
	xa->freq = mono ? 37800 : 18900; xa->nsamples = 373; xa->stereo = !mono; xa->nbits = 4;
	for (unsigned i = 0; i < (unsigned)xa->nsamples * (mono ? 1u : 2u); i++)
		xa->pcm[i] = (int16_t)((i * 331u + seed * 1777u) % 20001u - 10000);
}
static struct pcsx_spu_audio_state audio_header(const uint8_t *record)
{
	struct pcsx_spu_audio_state s;
	memcpy(&s, record + sizeof(SPUFreeze_t) + 4u + sizeof(SPUOSSFreeze_t) + 0x80000u, sizeof(s));
	return s;
}
static void queue_replay(struct pcm_capture *pcm, int16_t *expected, uint8_t *record, uint8_t *current,
	size_t bytes, void *scratch, size_t scratch_bytes)
{
	int16_t cd[512 * 2];
	/* Two long CDDA continuations cross the physical ring boundary; both
	 * checkpoints exceed the legacy 8192-frame truncation limit. */
	for (unsigned pass = 0; pass < 2; pass++) {
		for (unsigned packet = 0; packet < 20; packet++) {
			for (unsigned i = 0; i < 1024; i++) cd[i] = (int16_t)((i * 13 + packet * 997 + pass * 51) % 18001 - 9000);
			assert(!SPU_playCDDAchannel(cd, sizeof(cd), psxRegs.cycle, 0));
		}
		snapshot_capture(record, bytes, scratch, scratch_bytes);
		struct pcsx_spu_audio_state s = audio_header(record);
		unsigned queued = (s.cdda_feed + PCSX_SPU_CDDA_FRAMES - s.cdda_play) % PCSX_SPU_CDDA_FRAMES;
		assert(queued > 8192 && (!pass || s.cdda_feed < s.cdda_play));
		uint32_t cycle = psxRegs.cycle;
		pcm->frames = pcm->calls = 0; audio_advance(11000);
		unsigned count = pcm->frames; assert(count > 8192);
		memcpy(expected, pcm->samples, count * 4u);
		SPU_setCDvol(0, 128, 128, 0, psxRegs.cycle); psxRegs.cycle = cycle;
		assert(!pcsx_pico_spu_snapshot_restore(record, bytes, scratch, scratch_bytes));
		pcm->frames = pcm->calls = 0; audio_advance(11000);
		assert(pcm->frames == count && !memcmp(expected, pcm->samples, count * 4u));
	}
	/* The first XA checkpoint wraps with two different queued packets. The
	 * continuation feeds a third packet, proving restored Gaussian history
	 * as well as replay of already resampled audio. Also cover mono/37.8kHz. */
	for (unsigned mono = 0; mono < 2; mono++) {
		xa_decode_t *xa = malloc(sizeof(*xa)); assert(xa); xa_pattern(xa, mono, 1);
		if (!mono) for (unsigned packet = 0; packet < 49; packet++) {
			SPU_playADPCMchannel(xa, psxRegs.cycle, !packet);
			pcm->frames = pcm->calls = 0; audio_advance(1000);
			assert(spu.XAPlay == spu.XAFeed);
		}
		SPU_playADPCMchannel(xa, psxRegs.cycle, mono);
		xa_pattern(xa, mono, 2); SPU_playADPCMchannel(xa, psxRegs.cycle, 0);
		snapshot_capture(record, bytes, scratch, scratch_bytes);
		struct pcsx_spu_audio_state s = audio_header(record);
		assert(s.xa_play != s.xa_feed && (mono || s.xa_feed < s.xa_play));
		unsigned history = 0; for (unsigned i = 0; i < 8; i++) history |= s.history[i] != 0;
		assert(history && s.gauss_pos <= 3);
		/* The feeder consumes the packet synchronously. A typed capture must
		 * never dereference the legacy last-caller pointer after its lifetime. */
		free(xa); snapshot_capture(current, bytes, scratch, scratch_bytes);
		assert(!memcmp(record, current, bytes));
		xa = malloc(sizeof(*xa)); assert(xa); xa_pattern(xa, mono, 3);
		uint32_t cycle = psxRegs.cycle;
		pcm->frames = pcm->calls = 0; audio_advance(200);
		SPU_playADPCMchannel(xa, psxRegs.cycle, 0); audio_advance(3200);
		unsigned count = pcm->frames; memcpy(expected, pcm->samples, count * 4u);
		xa_pattern(xa, !mono, 4); SPU_playADPCMchannel(xa, psxRegs.cycle, 1);
		psxRegs.cycle = cycle; unsigned calls = pcm->calls;
		assert(!pcsx_pico_spu_snapshot_restore(record, bytes, scratch, scratch_bytes) && pcm->calls == calls);
		pcm->frames = pcm->calls = 0; audio_advance(200);
		xa_pattern(xa, mono, 3); SPU_playADPCMchannel(xa, psxRegs.cycle, 0); audio_advance(3200);
		assert(pcm->frames == count && !memcmp(expected, pcm->samples, count * 4u));
		/* Empty FIFO with an active last-sample repeat is a valid checkpoint. */
		SPU_playADPCMchannel(xa, psxRegs.cycle, 1);
		while (spu.XAPlay != spu.XAFeed) { pcm->frames = pcm->calls = 0; audio_advance(256); }
		assert(spu.XARepeat > 0);
		snapshot_capture(record, bytes, scratch, scratch_bytes); cycle = psxRegs.cycle;
		pcm->frames = pcm->calls = 0; audio_advance(1024); count = pcm->frames;
		memcpy(expected, pcm->samples, count * 4u); psxRegs.cycle = cycle;
		assert(!pcsx_pico_spu_snapshot_restore(record, bytes, scratch, scratch_bytes));
		pcm->frames = pcm->calls = 0; audio_advance(1024);
		assert(pcm->frames == count && !memcmp(expected, pcm->samples, count * 4u)); free(xa);
	}
}

void pcsx_probe_spu_test(fat_vol *vol)
{
	const uint8_t adpcm[16] = {4, 7, 0x17, 0xef, 0x24, 0xdc, 0x17, 0xef,
		0x24, 0xdc, 0x17, 0xef, 0x24, 0xdc, 0x17, 0xef};
	size_t bytes = pcsx_pico_spu_bytes();
	uint8_t *raw = malloc(bytes + 64), *arena;
	struct pcm_capture *pcm = calloc(1, sizeof(*pcm));
	int16_t *expected = malloc(sizeof(pcm->samples));
	SPUFreeze_t *state = calloc(1, sizeof(*state));
	uint8_t *extra = calloc(1, SPUFREEZE_F2_MAX_SIZE), *saved_ram = malloc(0x80000);
	size_t state_bytes = pcsx_pico_spu_snapshot_bytes(), scratch_bytes = pcsx_pico_spu_snapshot_scratch_bytes();
	uint8_t *state_raw = malloc(state_bytes + 33), *work_raw = malloc(scratch_bytes + 192);
	uint8_t *record = state_raw ? state_raw + 17 : NULL, *bad = malloc(state_bytes), *current = malloc(state_bytes);
	uint8_t *scratch = (uint8_t *)(((uintptr_t)work_raw + 127u) & ~(uintptr_t)63u);
	u16 *spu_ram;
	u32 saved_cycle, next_cycle;
	unsigned expected_frames, nonzero = 0;
	uint64_t left = 0, right = 0;
	fat_file file;
	assert(raw && pcm && expected && state && extra && saved_ram && state_raw && work_raw && bad && current);
	memset(state_raw, 0xcc, state_bytes + 33); memset(scratch - 64, 0xcc, scratch_bytes + 128);
	arena = (uint8_t *)(((uintptr_t)raw + 31u) & ~(uintptr_t)15u);
	memset(raw, 0xcc, bytes + 64);
	assert(!pcsx_pico_timing_reset(PSX_TYPE_NTSC, 0));
	assert(!fat_open(vol, "/roms/ps1/FIXTURE.EXE", &file));
	assert(pcsx_pico_spu_open(arena, bytes - 1, capture, pcm) == PCSX_SPU_ARGUMENT);
	assert(pcsx_pico_spu_open(arena + 1, bytes, capture, pcm) == PCSX_SPU_ARGUMENT);
	assert(pcsx_pico_spu_open(arena, bytes, NULL, pcm) == PCSX_SPU_ARGUMENT);
	assert(pcsx_pico_spu_open((void *)((uintptr_t)-16), bytes, capture, pcm) == PCSX_SPU_ARGUMENT);
	assert(pcsx_pico_spu_open(psxRegs.ptrs.psxM, bytes, capture, pcm) == PCSX_SPU_ARGUMENT);
	for (size_t i = 0; i < bytes + 64; i++) assert(raw[i] == 0xcc);
	pcm->arena = arena; pcm->bytes = bytes; pcm->reenter = 1;
	pcm->file = &file;
	assert(!pcsx_pico_spu_open(arena, bytes, capture, pcm));
	assert(pcsx_pico_boot_exe(&file, 0, 0) == PS1_EXE_ARGUMENT);
	assert(pcsx_pico_timing_reset(0, 0) < 0);
	assert(pcsx_pico_spu_open(arena, bytes, capture, pcm) == PCSX_SPU_BUSY);
	assert(pcsx_pico_spu_flush(psxRegs.cycle + 0x1000000u) == PCSX_SPU_ARGUMENT);
	/* Transfer the original compressed sample through the actual DMA4 engine. */
	memcpy(psxRegs.ptrs.psxM + 0x12000, adpcm, sizeof(adpcm));
	reg16(0x1f801da4, 0x200); /* IRQ address = sample start 0x1000 */
	reg16(0x1f801daa, 0xc060); /* enable, unmute, IRQ and DMA write mode */
	reg16(0x1f801da6, 0x200);
	reg32(0x1f8010f0, 0x00080000); /* DMA4 enable */
	reg32(0x1f8010f4, 0x00900000); /* DMA4 and master interrupt enable */
	reg32(0x1f8010c0, 0x12000); reg32(0x1f8010c4, 0x00010004);
	reg32(0x1f8010c8, 0x01000201);
	assert(psxMemRead16(&psxRegs, 0x1f801070) & 0x200); /* actual SPU RAM IRQ callback */
	reg16(0x1f801daa, 0xc020); /* disable RAM IRQ */
	dma_done();
	reg16(0x1f801da6, 0x200);
	memset(psxRegs.ptrs.psxM + 0x12100 - 4, 0xcc, 24);
	reg32(0x1f8010c0, 0x12100); reg32(0x1f8010c4, 0x00010004);
	reg32(0x1f8010c8, 0x01000200);
	assert(!memcmp(psxRegs.ptrs.psxM + 0x12100, adpcm, sizeof(adpcm)));
	assert(psxMu32(0x120fcu) == 0xccccccccu && psxMu32(0x12110u) == 0xccccccccu);
	dma_done();
	/* Actual ordering-table DMA6, including the terminal pointer and event. */
	memset(psxRegs.ptrs.psxM + 0x121fc, 0xcc, 24);
	reg32(0x1f8010f0, 0x08080000);
	reg32(0x1f8010e0, 0x1220c); reg32(0x1f8010e4, 4); reg32(0x1f8010e8, 0x11000002);
	assert(psxMu32(0x12200) == 0xffffff && psxMu32(0x12204) == 0x12200);
	assert(psxMu32(0x12208) == 0x12204 && psxMu32(0x1220c) == 0x12208);
	assert(psxMu32(0x121fc) == 0xccccccccu && psxMu32(0x12210) == 0xccccccccu);
	psxRegs.cycle = psxRegs.event_cycles[PSXINT_GPUOTCDMA]; gen_interupt(&psxRegs.CP0);
	assert(!(psxMemRead32(&psxRegs, 0x1f8010e8) & 0x01000000));
	/* One audible looping voice; left and right volumes deliberately differ. */
	reg16(0x1f801d80, 0x3fff); reg16(0x1f801d82, 0x3fff);
	reg16(0x1f801c00, 0x3fff); reg16(0x1f801c02, 0x1fff);
	reg16(0x1f801c04, 0x1000); reg16(0x1f801c06, 0x200);
	reg16(0x1f801c08, 0x000f); reg16(0x1f801c0a, 0x1fc0); reg16(0x1f801c0e, 0x200);
	reg16(0x1f801daa, 0xc000); reg16(0x1f801d88, 1);
	psxRegs.cycle += 256u * 768u;
	assert(!pcsx_pico_spu_flush(psxRegs.cycle));
	assert(pcm->calls == 1 && pcm->frames >= 254 && pcm->frames <= 258 && pcm->rejected == 11);
	for (unsigned i = 0; i < pcm->frames; i++) {
		int l = pcm->samples[i * 2], r = pcm->samples[i * 2 + 1];
		nonzero += l != 0 || r != 0;
		left += (uint64_t)(l < 0 ? -l : l); right += (uint64_t)(r < 0 ? -r : r);
	}
	assert(nonzero > 200 && left > right && right > 0);
	/* Trusted in-memory backend state: not an external state-file parser. */
	saved_cycle = psxRegs.cycle;
	assert(SPU_freeze(1, state, &spu_ram, extra, saved_cycle) == 1);
	assert(!strcmp(state->PluginName, "PBOSS") && state->PluginVersion == 5);
	memcpy(saved_ram, spu_ram, 0x80000);
	snapshot_capture(record, state_bytes, scratch, scratch_bytes);
	assert(pcsx_pico_spu_snapshot_check(record, state_bytes - 1, saved_cycle) == PCSX_SPU_ARGUMENT);
	assert(pcsx_pico_spu_snapshot_check(record, state_bytes, saved_cycle + 0x1000000u) == PCSX_SPU_FORMAT);
	assert(pcsx_pico_spu_snapshot_restore(record, state_bytes, scratch + 1, scratch_bytes) == PCSX_SPU_ARGUMENT);
	assert(pcsx_pico_spu_snapshot_restore(record, state_bytes, scratch, scratch_bytes - 1) == PCSX_SPU_ARGUMENT);
	void *alias = (void *)(((uintptr_t)record + 63u) & ~(uintptr_t)63u);
	assert(pcsx_pico_spu_snapshot_restore(record, state_bytes, alias, scratch_bytes) == PCSX_SPU_ARGUMENT);
	assert(pcsx_pico_spu_snapshot_restore(record, state_bytes, psxRegs.ptrs.psxM, scratch_bytes) == PCSX_SPU_ARGUMENT);
	pcm->frames = pcm->calls = 0; pcm->reenter = 0;
	next_cycle = saved_cycle + 256u * 768u; psxRegs.cycle = next_cycle;
	assert(!pcsx_pico_spu_flush(next_cycle));
	expected_frames = pcm->frames; memcpy(expected, pcm->samples, expected_frames * 4u);
	reg16(0x1f801c00, 0); reg16(0x1f801c02, 0); memset(spu_ram, 0, 0x80000);
	memcpy(spu_ram, saved_ram, 0x80000); psxRegs.cycle = saved_cycle;
	assert(SPU_freeze(0, state, &spu_ram, extra, saved_cycle) == 1);
	pcm->frames = pcm->calls = 0; psxRegs.cycle = next_cycle;
	assert(!pcsx_pico_spu_flush(next_cycle));
	assert(pcm->frames == expected_frames && !memcmp(expected, pcm->samples, expected_frames * 4u));
	/* Production restore owns the real sound RAM, ports, channels and flags.
	 * Reject malformed native fields before mutating a different live device. */
	psxRegs.cycle = saved_cycle;
	assert(!pcsx_pico_spu_snapshot_restore(record, state_bytes, scratch, scratch_bytes));
	reg16(0x1f801c00, 0); reg16(0x1f801c02, 0); memset(spu_ram, 0, 0x80000);
	snapshot_rejections(record, state_bytes, bad, current, scratch, scratch_bytes);
	psxRegisters before = psxRegs; unsigned old_calls = pcm->calls;
	assert(!pcsx_pico_spu_snapshot_restore(record, state_bytes, scratch, scratch_bytes));
	assert(!memcmp(&before, &psxRegs, sizeof(before)) && pcm->calls == old_calls);
	pcm->frames = pcm->calls = 0; psxRegs.cycle = next_cycle;
	assert(!pcsx_pico_spu_flush(next_cycle));
	assert(pcm->frames == expected_frames && !memcmp(expected, pcm->samples, expected_frames * 4u));
	/* Preserve legal terminal cursors rather than folding them into RAM. */
	psxRegs.cycle = saved_cycle;
	for (uint32_t cursor = 0x80000; cursor <= 0x80010; cursor += 16) {
		memcpy(bad, record, state_bytes);
		size_t field = sizeof(SPUFreeze_t) + 4u + offsetof(SPUOSSFreeze_t, s_chan[0].iCurr);
		memcpy(bad + field, &cursor, sizeof(cursor));
		assert(!pcsx_pico_spu_snapshot_restore(bad, state_bytes, scratch, scratch_bytes));
		snapshot_capture(current, state_bytes, scratch, scratch_bytes);
		uint32_t restored; memcpy(&restored, current + field, sizeof(restored)); assert(restored == cursor);
	}
	assert(!pcsx_pico_spu_snapshot_restore(record, state_bytes, scratch, scratch_bytes));
	psxRegs.cycle = next_cycle;
	/* Queued original stereo CDDA and its CD-controller mixing matrix replay. */
	int16_t cd[512 * 2];
	for (unsigned i = 0; i < 512; i++) { cd[i * 2] = (int16_t)(i * 3); cd[i * 2 + 1] = (int16_t)(-900 + (int)i); }
	reg16(0x1f801db0, 0x7fff); reg16(0x1f801db2, 0x7fff); reg16(0x1f801daa, 0xc001);
	SPU_setCDvol(128, 0, 0, 128, psxRegs.cycle);
	assert(!SPU_playCDDAchannel(cd, sizeof(cd), psxRegs.cycle, 0));
	saved_cycle = psxRegs.cycle; snapshot_capture(record, state_bytes, scratch, scratch_bytes);
	pcm->frames = pcm->calls = 0; next_cycle = saved_cycle + 128u * 768u; psxRegs.cycle = next_cycle;
	assert(!pcsx_pico_spu_flush(next_cycle)); expected_frames = pcm->frames;
	memcpy(expected, pcm->samples, expected_frames * 4u);
	SPU_setCDvol(0, 128, 128, 0, psxRegs.cycle); psxRegs.cycle = saved_cycle;
	assert(!pcsx_pico_spu_snapshot_restore(record, state_bytes, scratch, scratch_bytes));
	pcm->frames = pcm->calls = 0; psxRegs.cycle = next_cycle;
	assert(!pcsx_pico_spu_flush(next_cycle));
	assert(pcm->frames == expected_frames && !memcmp(expected, pcm->samples, expected_frames * 4u));
	queue_replay(pcm, expected, bad, current, state_bytes, scratch, scratch_bytes);
	void *token = NULL; size_t used = 123;
	assert(!pcsx_pico_state_begin(bad, state_bytes - 1, PCSX_STATE_WRITE, &token));
	assert(pcsx_pico_spu_snapshot_capture(token, scratch, scratch_bytes) == PCSX_SPU_ENGINE);
	assert(pcsx_pico_state_finish(token, &used) == PCSX_STATE_BOUNDS && used == 123);
	psxRegs.interrupt |= (1u << PSXINT_SPUDMA) | (1u << PSXINT_SPU_IRQ) | (1u << PSXINT_SPU_UPDATE);
	HW_DMA4_CHCR |= SWAP32(0x01000000u);
	HW_DMA_ICR |= SWAP32((1u << 28) | (1u << 26)); /* DMA4 plus an unrelated DMA2 flag */
	assert(!pcsx_pico_spu_close() && !pcsx_pico_spu_close());
	assert(!(psxMemRead32(&psxRegs, 0x1f8010c8) & 0x01000000u));
	assert(!(psxMemRead32(&psxRegs, 0x1f8010f4) & (1u << 28)));
	assert(psxMemRead32(&psxRegs, 0x1f8010f4) & (1u << 26));
	assert(!(psxRegs.interrupt & ((1u << PSXINT_SPUDMA) | (1u << PSXINT_SPU_IRQ) | (1u << PSXINT_SPU_UPDATE))));
	assert(!SPU_async && !SPU_freeze && !SPU_writeRegister && !SPU_readDMAMem);
	assert(arena[-1] == 0xcc && arena[bytes] == 0xcc);
	assert(!pcsx_pico_timing_reset(PSX_TYPE_NTSC, 0));
	pcm->frames = pcm->calls = 0;
	psxRegs.cycle = 0xffff0000u;
	assert(!pcsx_pico_spu_open(arena, bytes, capture, pcm));
	psxRegs.cycle += 256u * 768u; assert(!pcsx_pico_spu_flush(psxRegs.cycle));
	for (unsigned i = 0; i < pcm->frames * 2; i++) assert(pcm->samples[i] == 0);
	assert(!pcsx_pico_spu_close() && arena[-1] == 0xcc && arena[bytes] == 0xcc);
	/* A valid saved played-cycle of zero must not become the CPU's fractional
	 * one-sample lead when the legacy freeze's fallback used to run. */
	assert(!pcsx_pico_timing_reset(PSX_TYPE_NTSC, 0)); pcm->frames = pcm->calls = 0;
	assert(!pcsx_pico_spu_open(arena, bytes, capture, pcm)); psxRegs.cycle = 768;
	snapshot_capture(record, state_bytes, scratch, scratch_bytes);
	size_t clock_at = sizeof(SPUFreeze_t) + 4u + offsetof(SPUOSSFreeze_t, cycles_played);
	uint32_t clock; memcpy(&clock, record + clock_at, sizeof(clock)); assert(!clock);
	psxRegs.cycle += 4u * 768u; assert(!pcsx_pico_spu_flush(psxRegs.cycle)); psxRegs.cycle = 768;
	assert(!pcsx_pico_spu_snapshot_restore(record, state_bytes, scratch, scratch_bytes));
	snapshot_capture(current, state_bytes, scratch, scratch_bytes);
	memcpy(&clock, current + clock_at, sizeof(clock)); assert(!clock);
	assert(!pcsx_pico_spu_close());
	for (unsigned i = 0; i < 17; i++) assert(state_raw[i] == 0xcc);
	for (unsigned i = 0; i < 16; i++) assert(state_raw[17 + state_bytes + i] == 0xcc);
	for (unsigned i = 0; i < 64; i++) assert(scratch[-64 + (int)i] == 0xcc && scratch[scratch_bytes + i] == 0xcc);
	puts("PCSX production SPU typed preflight/owned scratch, exact ADPCM/wrapped large CDDA/XA FIFO and future stereo/mono Gaussian continuation, repeat/terminal/zero-cycle replay and malformed-state rejection passed");
	printf("PCSX real SPU ADPCM/stereo, DMA4/6, RAM IRQ and state replay passed: %u nonzero frames, %zu workspace bytes\n", nonzero, bytes);
	free(current); free(bad); free(work_raw); free(state_raw);
	free(saved_ram); free(extra); free(state); free(expected); free(pcm); free(raw);
}
