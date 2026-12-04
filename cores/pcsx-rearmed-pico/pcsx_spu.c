/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "pcsx_spu.h"
#include "spu_audio_state.h"
#include "pcsx_gpu.h"
#include "pcsx_cd.h"
#include "pcsx_bios.h"
#include "pcsx_memory.h"
#include "pcsx_runtime.h"
#include "pcsx_state.h"
#include "r3000a.h"
#include "psxmem.h"
#include "psxevents.h"
#include "psxhw.h"
#include "spu.h"
#include "plugins.h"
#include "plugins/dfsound/externals.h"
#include "plugins/dfsound/spu_config.h"
#include "plugins/dfsound/out.h"
#include <assert.h>

/* Use the upstream declarations with exactly the same namespace mapping as
 * the backend compilation. Core SPU callback typedefs above remain intact. */
#include "spu_backend_names.h"
#include "plugins/dfsound/spu.h"
#undef SPUopen
#undef SPUinit
#undef SPUshutdown
#undef SPUclose
#undef SPUconfigure
#undef SPUwriteRegister
#undef SPUreadRegister
#undef SPUregisterCallback
#undef SPUregisterScheduleCb
#undef SPUfreeze
#undef SPUasync
#undef SPUupdate
#undef SPUreadDMAMem
#undef SPUwriteDMAMem
#undef SPUplayADPCMchannel
#undef SPUplayCDDAchannel
#undef SPUsetCDvol
#undef malloc
#undef calloc
#undef free

/* All seven allocations in the pinned, non-threaded SPUinit/SetupStreams.
 * Preflight the complete plan before entering its unchecked allocation sites.
 * The manifest pins those sources; assertions catch a port/build mismatch. */
static const size_t sizes[] = {
	512u * 1024u + 16u, (MAXCHAN + 1u) * sizeof(SPUCHAN), sizeof(REVERBInfo),
	32768u, NSSIZE * 2u * sizeof(int), 44100u * sizeof(uint32_t), 65536u
};
static void *slots[7];
static unsigned freed, allocated;
static int live, busy, fault;
static pcsx_pico_pcm_fn output;
static void *output_ctx;
SPUasync SPU_async;
SPUreadRegister SPU_readRegister;
SPUwriteRegister SPU_writeRegister;
SPUreadDMAMem SPU_readDMAMem;
SPUwriteDMAMem SPU_writeDMAMem;
SPUfreeze SPU_freeze;
SPUplayADPCMchannel SPU_playADPCMchannel;
SPUplayCDDAchannel SPU_playCDDAchannel;
SPUsetCDvol SPU_setCDvol;
int pcsx_pico_spu_state(void)
{
	return busy ? PCSX_SPU_TRANSITION : live ? PCSX_SPU_OPEN : PCSX_SPU_CLOSED;
}

size_t pcsx_pico_spu_bytes(void)
{
	size_t total = 0;
	for (unsigned i = 0; i < 7; i++) total += (sizes[i] + 15u) & ~(size_t)15u;
	return total;
}

void *pcsx_spu_malloc(size_t size)
{
	assert(busy && !live && allocated < 7 && size == sizes[allocated]);
	return slots[allocated++];
}
void *pcsx_spu_calloc(size_t count, size_t size)
{
	void *p;
	assert(!count || size <= (size_t)-1 / count);
	p = pcsx_spu_malloc(count * size);
	memset(p, 0, count * size);
	return p;
}
void pcsx_spu_free(void *ptr)
{
	unsigned i;
	if (!ptr) return;
	for (i = 0; i < 7 && slots[i] != ptr; i++) {}
	assert(busy && !live && i < 7 && !(freed & (1u << i)));
	freed |= 1u << i;
}

static int overlaps(uintptr_t lo, size_t bytes, const void *other, size_t length)
{
	uintptr_t hi = (uintptr_t)other;
	return lo <= hi ? hi - lo < bytes : lo - hi < length;
}
int pcsx_pico_spu_overlaps(const void *ptr, size_t bytes)
{
	return (live || busy) && overlaps((uintptr_t)ptr, bytes, slots[0], pcsx_pico_spu_bytes());
}

static void feed(void *data, int bytes)
{
	if (!live || !busy || data != spu.pSpuBuffer || bytes < 0 || bytes > 32768 || (bytes & 3)) {
		fault = 1; return;
	}
	if (bytes) output(output_ctx, data, (unsigned)bytes / 4u);
}
static int sound_init(void) { return 0; }
static void sound_finish(void) {}
static int sound_busy(void) { return 0; }
static struct out_driver driver = {"pico-callback", sound_init, sound_finish, sound_busy, feed};
void pcsx_backend_SPUxa_reset(void);
struct out_driver *out_current;
void SetupSound(void) { out_current = &driver; }

static int cycle_valid(uint32_t cycle)
{
	int32_t delta = (int32_t)(cycle - spu.cycles_played);
	return delta >= -1536 && delta <= NSSIZE * 768;
}
static int catchup_valid(uint32_t cycle)
{
	int32_t delta = (int32_t)(cycle - spu.cycles_played);
	return delta >= -1536 && delta <= PSXCLK / 4;
}
/* The caller holds busy throughout every synchronous output callback. HLE
 * services may advance more than one normal audio block before dispatch. */
static int advance_audio(unsigned cycle, unsigned flags)
{
	while ((int32_t)(cycle - spu.cycles_played) > NSSIZE * 768) {
		unsigned before = spu.cycles_played;
		pcsx_backend_SPUasync(before + NSSIZE * 768u, 1);
		if ((int32_t)(spu.cycles_played - before) <= 0) { fault = 1; return 0; }
	}
	pcsx_backend_SPUasync(cycle, flags);
	return !fault;
}
static void audio_async(unsigned cycle, unsigned flags)
{
	if (!live || busy || pcsx_pico_gpu_state() == PCSX_GPU_TRANSITION) return;
	if (!catchup_valid(cycle)) { fault = 1; return; }
	busy = 1;
	(void)advance_audio(cycle, flags);
	busy = 0;
}

static int cd_ready(unsigned cycle)
{
	if (!live || busy || pcsx_pico_gpu_state() == PCSX_GPU_TRANSITION) return 0;
	if (!cycle_valid(cycle)) { fault = 1; return 0; }
	return 1;
}
static void cd_xa(xa_decode_t *decoded, unsigned cycle, int start)
{
	if (!decoded || !cd_ready(cycle)) return;
	busy = 1; pcsx_backend_SPUplayADPCMchannel(decoded, cycle, start); busy = 0;
}
static int cd_pcm(short *samples, int bytes, unsigned cycle, int unused)
{
	int rc;
	if (!samples || bytes <= 0 || bytes > 2352 || (bytes & 3) || !cd_ready(cycle)) return -1;
	busy = 1; rc = pcsx_backend_SPUplayCDDAchannel(samples, bytes, cycle, unused); busy = 0;
	return rc;
}
static void cd_volume(unsigned char ll, unsigned char lr, unsigned char rl, unsigned char rr, unsigned cycle)
{
	if (!cd_ready(cycle)) return;
	busy = 1; pcsx_backend_SPUsetCDvol(ll, lr, rl, rr, cycle); busy = 0;
}

int pcsx_pico_spu_open(void *arena, size_t bytes, pcsx_pico_pcm_fn sink, void *ctx)
{
	size_t required = pcsx_pico_spu_bytes(), offset = 0;
	size_t lut_bytes = (1u << (32 - PSXM_SHIFT)) * sizeof(uintptr_t);
	uintptr_t start = (uintptr_t)arena;
	if (live || busy || pcsx_pico_gpu_state() == PCSX_GPU_TRANSITION) return PCSX_SPU_BUSY;
	if (!arena || (start & 15u) || bytes < required || required > (uintptr_t)-1 - start || !sink ||
		psxCpu != &psxInt || !psxRegs.ptrs.psxM || !psxRegs.ptrs.psxH || !psxRegs.ptrs.psxR ||
		!psxRegs.ptrs.memRLUT || !psxRegs.ptrs.memWLUT)
		return PCSX_SPU_ARGUMENT;
	if (overlaps(start, required, psxRegs.ptrs.psxM, 0x210000) ||
		overlaps(start, required, psxRegs.ptrs.psxH, 0x10000) ||
		overlaps(start, required, psxRegs.ptrs.psxR, 0x80000) ||
		overlaps(start, required, psxRegs.ptrs.memRLUT, lut_bytes) ||
		overlaps(start, required, psxRegs.ptrs.memWLUT, lut_bytes) ||
		pcsx_pico_gpu_overlaps(arena, required))
		return PCSX_SPU_ARGUMENT;
	busy = 1; allocated = freed = 0; fault = 0;
	for (unsigned i = 0; i < 7; i++) {
		slots[i] = (uint8_t *)arena + offset;
		offset += (sizes[i] + 15u) & ~(size_t)15u;
	}
	output = sink; output_ctx = ctx;
	memset(&spu_config, 0, sizeof(spu_config));
	spu_config.iVolume = 1024; spu_config.iUseReverb = 1; spu_config.iUseInterpolation = 2;
	pcsx_backend_SPUinit();
	pcsx_backend_SPUxa_reset();
	assert(allocated == 7);
	pcsx_backend_SPUregisterCallback(SPUirq);
	pcsx_backend_SPUregisterScheduleCb(SPUschedule);
	spu.cycles_played = psxRegs.cycle;
	pcsx_backend_SPUopen();
	SPU_readRegister = pcsx_backend_SPUreadRegister;
	SPU_writeRegister = pcsx_backend_SPUwriteRegister;
	SPU_readDMAMem = pcsx_backend_SPUreadDMAMem;
	SPU_writeDMAMem = pcsx_backend_SPUwriteDMAMem;
	SPU_freeze = pcsx_backend_SPUfreeze;
	SPU_async = audio_async;
	SPU_playADPCMchannel = cd_xa; SPU_playCDDAchannel = cd_pcm; SPU_setCDvol = cd_volume;
	live = 1; busy = 0;
	return PCSX_SPU_OK;
}

int pcsx_pico_spu_flush(uint32_t cycle)
{
	if (busy || pcsx_pico_gpu_state() == PCSX_GPU_TRANSITION) return PCSX_SPU_BUSY;
	if (!live || !cycle_valid(cycle)) return PCSX_SPU_ARGUMENT;
	audio_async(cycle, 1);
	return fault ? PCSX_SPU_ENGINE : PCSX_SPU_OK;
}
int pcsx_pico_spu_capture(struct SPUFreeze *header, uint16_t **ram, void *extra, uint32_t cycle)
{
	long rc;
	if (busy || pcsx_pico_gpu_state() == PCSX_GPU_TRANSITION) return PCSX_SPU_BUSY;
	if (!live || !header || !ram || !extra || !catchup_valid(cycle)) return PCSX_SPU_ARGUMENT;
	if (fault) return PCSX_SPU_ENGINE;
	busy = 1;
	if (!advance_audio(cycle, 1)) { busy = 0; return PCSX_SPU_ENGINE; }
	rc = pcsx_backend_SPUfreeze(3, header, ram, extra, cycle); busy = 0;
	return rc == 1 && !fault ? PCSX_SPU_OK : PCSX_SPU_ENGINE;
}

size_t pcsx_backend_SPUextra_bytes(void);
int pcsx_backend_SPUcheck(const SPUFreeze_t *header, const void *extra, size_t bytes, uint32_t cycle);
struct native_spu_meta {
	uint8_t cdv[4];
	int32_t clear_samples;
	uint32_t dead, starting, ignore_loop;
};
#define STATE_EXTRA_OFFSET 576u
typedef char state_header_fits[(sizeof(SPUFreeze_t) <= STATE_EXTRA_OFFSET) ? 1 : -1];
typedef char state_meta_fixed[(sizeof(struct native_spu_meta) == 20 && sizeof(spu.cdv) == 4) ? 1 : -1];
typedef char state_audio_fixed[(sizeof(struct pcsx_spu_audio_state) == 56 && sizeof(unsigned int) == 4) ? 1 : -1];
static size_t audio_bytes(void)
{
	return sizeof(struct pcsx_spu_audio_state) + (PCSX_SPU_XA_FRAMES + PCSX_SPU_CDDA_FRAMES) * 4u;
}
size_t pcsx_pico_spu_snapshot_bytes(void)
{
	return sizeof(SPUFreeze_t) + 4u + pcsx_backend_SPUextra_bytes() + 0x80000u + audio_bytes() + sizeof(struct native_spu_meta);
}
size_t pcsx_pico_spu_snapshot_scratch_bytes(void) { return STATE_EXTRA_OFFSET + SPUFREEZE_F2_MAX_SIZE; }
static int state_blocked(void)
{
	return busy || pcsx_pico_runtime_busy() || pcsx_pico_cd_busy() ||
		pcsx_pico_gpu_state() == PCSX_GPU_TRANSITION || pcsx_pico_bios_state() == PCSX_BIOS_TRANSITION;
}
static int scratch_ok(void *scratch, size_t bytes)
{
	return bytes >= pcsx_pico_spu_snapshot_scratch_bytes() && !((uintptr_t)scratch & 63u) &&
		!pcsx_pico_state_scratch(scratch, pcsx_pico_spu_snapshot_scratch_bytes());
}
int pcsx_pico_spu_snapshot_ready(void)
{
	return !state_blocked() && live && !fault && psxCpu == &psxInt && pcsx_pico_memory_bound();
}
static int queue_active(unsigned i, unsigned play, unsigned feed)
{
	return play <= feed ? i >= play && i < feed : i >= play || i < feed;
}
static int queue_check(const uint8_t *p, unsigned capacity, unsigned play, unsigned feed)
{
	if (play >= capacity || feed >= capacity) return -1;
	for (unsigned i = 0; i < capacity; i++) if (!queue_active(i, play, feed)) {
		uint32_t sample; memcpy(&sample, p + i * 4u, 4);
		if (sample) return -1; /* unused physical slots never expose stale audio */
	}
	return 0;
}
static int audio_check(const uint8_t *p)
{
	struct pcsx_spu_audio_state s;
	memcpy(&s, p, sizeof(s)); p += sizeof(s);
	if (s.tag != PCSX_SPU_AUDIO_TAG || s.gauss_pos > 3) return -1;
	for (unsigned i = 0; i < 8; i++) if (s.history[i] < -32768 || s.history[i] > 32767) return -1;
	return queue_check(p, PCSX_SPU_XA_FRAMES, s.xa_play, s.xa_feed) ||
		queue_check(p + PCSX_SPU_XA_FRAMES * 4u, PCSX_SPU_CDDA_FRAMES, s.cdda_play, s.cdda_feed);
}
static int queue_write(void *token, const unsigned int *ring, unsigned capacity, unsigned play, unsigned feed)
{
	uint32_t block[128];
	for (unsigned at = 0; at < capacity; at += 128) {
		unsigned n = capacity - at; if (n > 128) n = 128;
		for (unsigned i = 0; i < n; i++) block[i] = queue_active(at + i, play, feed) ? ring[at + i] : 0;
		if (SaveFuncs.write(token, block, n * 4u) != (int)(n * 4u)) return -1;
	}
	return 0;
}
static int queue_index(const unsigned int *start, const unsigned int *end, const unsigned int *p,
	unsigned capacity, uint32_t *index)
{
	uintptr_t a = (uintptr_t)start, b = (uintptr_t)end, v = (uintptr_t)p;
	if (!a || b < a || b - a != capacity * 4u || v < a || v >= b || ((v - a) & 3u)) return -1;
	*index = (uint32_t)((v - a) / 4u); return 0;
}
int pcsx_pico_spu_snapshot_check(const void *buffer, size_t bytes, uint32_t cycle)
{
	SPUFreeze_t h;
	struct native_spu_meta meta;
	uint32_t extra;
	if (!buffer || bytes != pcsx_pico_spu_snapshot_bytes() || bytes > (uintptr_t)-1 - (uintptr_t)buffer)
		return PCSX_SPU_ARGUMENT;
	memcpy(&h, buffer, sizeof(h));
	memcpy(&extra, (const uint8_t *)buffer + sizeof(h), sizeof(extra));
	if (extra != pcsx_backend_SPUextra_bytes() || extra > SPUFREEZE_F2_MAX_SIZE ||
		pcsx_backend_SPUcheck(&h, (const uint8_t *)buffer + sizeof(h) + 4u, extra, cycle)) return PCSX_SPU_FORMAT;
	if (audio_check((const uint8_t *)buffer + sizeof(h) + 4u + extra + 0x80000u)) return PCSX_SPU_FORMAT;
	memcpy(&meta, (const uint8_t *)buffer + bytes - sizeof(meta), sizeof(meta));
	if (meta.clear_samples < -NSSIZE || meta.clear_samples > 512 ||
		((meta.dead | meta.starting | meta.ignore_loop) & ~0xffffffu)) return PCSX_SPU_FORMAT;
	return PCSX_SPU_OK;
}
int pcsx_pico_spu_snapshot_capture(void *token, void *scratch, size_t scratch_bytes)
{
	SPUFreeze_t *h = scratch;
	struct native_spu_meta meta = {{0}, 0, 0, 0, 0};
	struct pcsx_spu_audio_state audio = {0};
	uint16_t *ram = NULL;
	uint32_t extra = (uint32_t)pcsx_backend_SPUextra_bytes();
	if (state_blocked()) return PCSX_SPU_BUSY;
	if (!live || !token || !pcsx_pico_state_live() || psxCpu != &psxInt ||
		pcsx_pico_memory_state() != PCSX_MEMORY_OPEN || !scratch_ok(scratch, scratch_bytes)) return PCSX_SPU_ARGUMENT;
	memset(scratch, 0, pcsx_pico_spu_snapshot_scratch_bytes());
	int rc = pcsx_pico_spu_capture(h, &ram, (uint8_t *)scratch + STATE_EXTRA_OFFSET, psxRegs.cycle);
	if (rc) return rc;
	if (pcsx_backend_SPUcheck(h, (uint8_t *)scratch + STATE_EXTRA_OFFSET, extra, psxRegs.cycle)) return PCSX_SPU_FORMAT;
	audio.tag = PCSX_SPU_AUDIO_TAG;
	if (queue_index(spu.XAStart, spu.XAEnd, spu.XAPlay, PCSX_SPU_XA_FRAMES, &audio.xa_play) ||
		queue_index(spu.XAStart, spu.XAEnd, spu.XAFeed, PCSX_SPU_XA_FRAMES, &audio.xa_feed) ||
		queue_index(spu.CDDAStart, spu.CDDAEnd, spu.CDDAPlay, PCSX_SPU_CDDA_FRAMES, &audio.cdda_play) ||
		queue_index(spu.CDDAStart, spu.CDDAEnd, spu.CDDAFeed, PCSX_SPU_CDDA_FRAMES, &audio.cdda_feed) ||
		pcsx_backend_SPUxa_state(&audio.gauss_pos, audio.history, 0)) return PCSX_SPU_ENGINE;
	memcpy(meta.cdv, &spu.cdv, sizeof(meta.cdv)); meta.clear_samples = spu.cdClearSamples; meta.dead = spu.dwChannelDead;
	for (unsigned i = 0; i < MAXCHAN; i++) {
		if (spu.s_chan[i].bStarting) meta.starting |= 1u << i;
		if (spu.s_chan[i].bIgnoreLoop) meta.ignore_loop |= 1u << i;
	}
	if (SaveFuncs.write(token, h, sizeof(*h)) != (int)sizeof(*h) ||
		SaveFuncs.write(token, &extra, sizeof(extra)) != (int)sizeof(extra) ||
		SaveFuncs.write(token, (uint8_t *)scratch + STATE_EXTRA_OFFSET, extra) != (int)extra ||
		SaveFuncs.write(token, ram, 0x80000u) != 0x80000 ||
		SaveFuncs.write(token, &audio, sizeof(audio)) != (int)sizeof(audio) ||
		queue_write(token, spu.XAStart, PCSX_SPU_XA_FRAMES, audio.xa_play, audio.xa_feed) ||
		queue_write(token, spu.CDDAStart, PCSX_SPU_CDDA_FRAMES, audio.cdda_play, audio.cdda_feed) ||
		SaveFuncs.write(token, &meta, sizeof(meta)) != (int)sizeof(meta)) return PCSX_SPU_ENGINE;
	return PCSX_SPU_OK;
}
int pcsx_pico_spu_snapshot_restore(const void *buffer, size_t bytes, void *scratch, size_t scratch_bytes)
{
	SPUFreeze_t *h = scratch;
	struct native_spu_meta meta;
	struct pcsx_spu_audio_state audio;
	uint16_t *ram = NULL;
	void *token = NULL;
	size_t extra = pcsx_backend_SPUextra_bytes();
	if (state_blocked() || pcsx_pico_state_live()) return PCSX_SPU_BUSY;
	if (!live || !buffer || bytes != pcsx_pico_spu_snapshot_bytes() || psxCpu != &psxInt ||
		pcsx_pico_memory_state() != PCSX_MEMORY_OPEN) return PCSX_SPU_ARGUMENT;
	if (fault) return PCSX_SPU_ENGINE;
	if (pcsx_pico_state_begin((void *)buffer, bytes, PCSX_STATE_READ, &token)) return PCSX_SPU_ARGUMENT;
	if (!scratch_ok(scratch, scratch_bytes)) { (void)pcsx_pico_state_abort(token); return PCSX_SPU_ARGUMENT; }
	int rc = pcsx_pico_spu_snapshot_check(buffer, bytes, psxRegs.cycle);
	if (rc) { (void)pcsx_pico_state_abort(token); return rc; }
	memcpy(h, buffer, sizeof(*h));
	memcpy((uint8_t *)scratch + STATE_EXTRA_OFFSET, (const uint8_t *)buffer + sizeof(*h) + 4u, extra);
	memcpy(&meta, (const uint8_t *)buffer + bytes - sizeof(meta), sizeof(meta));
	const uint8_t *queues = (const uint8_t *)buffer + sizeof(*h) + 4u + extra + 0x80000u;
	memcpy(&audio, queues, sizeof(audio)); queues += sizeof(audio);
	if (pcsx_pico_state_abort(token)) return PCSX_SPU_BUSY;
	busy = 1;
	memcpy(spu.spuMemC, (const uint8_t *)buffer + sizeof(*h) + 4u + extra, 0x80000u);
	memset(spu.spuMemC + 0x80000u, 0, 16); spu.spuMemC[0x80001u] = 1; /* end/mute guard */
	long result = pcsx_backend_SPUfreeze(0, h, &ram, (uint8_t *)scratch + STATE_EXTRA_OFFSET, psxRegs.cycle);
	if (result != 1 || ram != spu.spuMem) { fault = 1; busy = 0; return PCSX_SPU_ENGINE; }
	memcpy(&spu.cdv, meta.cdv, sizeof(meta.cdv)); spu.cdClearSamples = meta.clear_samples; spu.dwChannelDead = meta.dead;
	for (unsigned i = 0; i < MAXCHAN; i++) {
		spu.s_chan[i].bStarting = !!(meta.starting & (1u << i));
		spu.s_chan[i].bIgnoreLoop = !!(meta.ignore_loop & (1u << i));
	}
	spu.xapGlobal = NULL;
	memcpy(spu.XAStart, queues, PCSX_SPU_XA_FRAMES * 4u);
	memcpy(spu.CDDAStart, queues + PCSX_SPU_XA_FRAMES * 4u, PCSX_SPU_CDDA_FRAMES * 4u);
	spu.XAPlay = spu.XAStart + audio.xa_play; spu.XAFeed = spu.XAStart + audio.xa_feed;
	spu.CDDAPlay = spu.CDDAStart + audio.cdda_play; spu.CDDAFeed = spu.CDDAStart + audio.cdda_feed;
	if (pcsx_backend_SPUxa_state(&audio.gauss_pos, audio.history, 1)) fault = 1;
	busy = 0;
	return fault ? PCSX_SPU_ENGINE : PCSX_SPU_OK;
}

int pcsx_pico_spu_close(void)
{
	if (busy || pcsx_pico_cd_live() || pcsx_pico_gpu_state() == PCSX_GPU_TRANSITION) return PCSX_SPU_BUSY;
	if (!live) return PCSX_SPU_OK;
	busy = 1; live = 0;
	psxRegs.interrupt &= ~((1u << PSXINT_SPUDMA) | (1u << PSXINT_SPU_IRQ) | (1u << PSXINT_SPU_UPDATE));
	HW_DMA4_CHCR &= SWAP32(~0x01000000u);
	/* Cancel only this device's DMA completion, preserve other DMA flags. */
	psxHwWriteDmaIcr32((psxHu32(0x10f4) & 0x00ffffffu) | (1u << 28));
	pcsx_backend_SPUshutdown();
	assert(freed == 0x7f);
	SPU_async = NULL; SPU_readRegister = NULL; SPU_writeRegister = NULL;
	SPU_readDMAMem = SPU_writeDMAMem = NULL; SPU_freeze = NULL;
	SPU_playADPCMchannel = NULL; SPU_playCDDAchannel = NULL; SPU_setCDvol = NULL;
	output = NULL; output_ctx = NULL; out_current = NULL;
	schedule_timeslice(&psxRegs);
	busy = 0;
	return PCSX_SPU_OK;
}
