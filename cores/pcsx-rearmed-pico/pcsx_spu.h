/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_PCSX_SPU_H
#define PICO_PCSX_SPU_H
#include <stddef.h>
#include <stdint.h>

typedef void (*pcsx_pico_pcm_fn)(void *ctx, const int16_t *stereo, unsigned frames);
enum { PCSX_SPU_OK = 0, PCSX_SPU_ARGUMENT = -1, PCSX_SPU_BUSY = -2, PCSX_SPU_ENGINE = -3,
	PCSX_SPU_FORMAT = -4 };
enum { PCSX_SPU_CLOSED = 0, PCSX_SPU_OPEN = 1, PCSX_SPU_TRANSITION = 2 };

/* Caller-owned 16-byte aligned workspace, distinct from all CPU mapper/LUT
 * allocations and GPU workspace. Calls require an initialized, owned parked CPU.
 * Output is synchronous signed stereo at 44100 Hz; consume it before return.
 * No native sound thread or OS audio driver is created. */
size_t pcsx_pico_spu_bytes(void);
int pcsx_pico_spu_state(void);
int pcsx_pico_spu_overlaps(const void *ptr, size_t bytes);
int pcsx_pico_spu_open(void *arena, size_t bytes, pcsx_pico_pcm_fn sink, void *ctx);
int pcsx_pico_spu_flush(uint32_t cycle);
struct SPUFreeze;
/* Internal snapshot participant: native header/extra scratch and a RAM view.
 * Native mode omits the legacy lossy CD packet/queue fields; the complete
 * queues/history are supplied by the typed participant below. The raw backend
 * SPU_freeze API retains its existing trusted v5 behavior.
 * Caller supplies disjoint storage sized to the pinned plugin ABI. Sound may
 * catch up at most 1/4 second in bounded guarded blocks before capture. */
int pcsx_pico_spu_capture(struct SPUFreeze *header, uint16_t **ram, void *extra, uint32_t cycle);
/* Native state participant: actual v5 header/extra/RAM plus CD volumes, capture
 * clearing/dead-channel and channel-start/loop flags omitted by legacy freeze,
 * complete physical XA/CDDA FIFOs/cursors and Gaussian resampler history.
 * Scratch is caller-owned, 64-byte aligned and disjoint from stream/live arenas.
 * Capture requires an active write token; always check finish. Capture drains
 * audio to the current CPU cycle and may synchronously deliver PCM. */
size_t pcsx_pico_spu_snapshot_bytes(void);
size_t pcsx_pico_spu_snapshot_scratch_bytes(void);
int pcsx_pico_spu_snapshot_capture(void *token, void *scratch, size_t scratch_bytes);
/* Exact native-endian payload and typed private fields; cycle is independently
 * taken from the saved CPU section, not live globals. No mutation/alignment
 * requirement on source bytes. Queue indices, history bounds and canonical
 * inactive slots are checked; the legacy lossy packet field must be zero. */
int pcsx_pico_spu_snapshot_check(const void *buffer, size_t bytes, uint32_t cycle);
/* Nonmutating current binding/fault/callback admission for a machine load. */
int pcsx_pico_spu_snapshot_ready(void);
/* Parked owned live SPU, trusted same-build component bytes only, after full
 * container validation. CPU cycle must already match the state. Restore emits
 * no PCM and retains bindings; native SPU IRQ deadlines may be regenerated.
 * Not a full machine loader or arbitrary external-file permission. ENGINE
 * failure after mutation requires discard/cold reopen. */
int pcsx_pico_spu_snapshot_restore(const void *buffer, size_t bytes, void *scratch, size_t scratch_bytes);
/* CD must be closed before its sound device; active callbacks also reject. */
int pcsx_pico_spu_close(void);

#endif
