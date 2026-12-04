/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_PCSX_GPU_H
#define PICO_PCSX_GPU_H
#include <stddef.h>
#include <stdint.h>

enum { PCSX_GPU_OK = 0, PCSX_GPU_ARGUMENT = -1, PCSX_GPU_BUSY = -2, PCSX_GPU_ENGINE = -3,
	PCSX_GPU_FORMAT = -4 };
enum { PCSX_GPU_CLOSED = 0, PCSX_GPU_OPEN = 1, PCSX_GPU_TRANSITION = 2 };
struct pcsx_pico_frame {
	const uint8_t *pixels; /* NULL for blanking; otherwise native PS1 pixels */
	size_t available;
	unsigned stride_bytes, bgr24;
	unsigned x, y, w, h, output_w, output_h;
};
typedef void (*pcsx_pico_video_fn)(void *ctx, const struct pcsx_pico_frame *frame);

/* Caller-owned 64-byte aligned VRAM/guard workspace. Output is synchronous;
 * copy/consume the checked 16/24-bit view before returning. A parked, owned
 * interpreter and disjoint CPU/SPU storage are required. No render thread. */
size_t pcsx_pico_gpu_bytes(void);
int pcsx_pico_gpu_state(void);
int pcsx_pico_gpu_overlaps(const void *ptr, size_t bytes);
int pcsx_pico_gpu_open(void *arena, size_t bytes, pcsx_pico_video_fn sink, void *ctx);
int pcsx_pico_gpu_present(void);
struct GPUFreeze;
/* Internal snapshot participant. Pending command/image-transfer data cannot
 * be represented by the pinned plugin freeze ABI and therefore rejects. */
int pcsx_pico_gpu_capture(struct GPUFreeze *header, uint16_t **vram);
/* Native state participant: actual freeze header, GP0 read latch and 1 MiB
 * VRAM. Capture writes through the production token; always check finish.
 * Check accepts exact native-endian, pointer-free bytes, including unaligned
 * source data, without touching the live engine. */
size_t pcsx_pico_gpu_snapshot_bytes(void);
int pcsx_pico_gpu_snapshot_capture(void *token);
int pcsx_pico_gpu_snapshot_check(const void *buffer, size_t bytes);
/* Nonmutating live/quiescent admission, including pending transfer and fault. */
int pcsx_pico_gpu_snapshot_ready(void);
/* Parked owned live GPU, no pending command/image transfer or callback/state
 * transaction. Trusted same-build bytes only, after full-container validation.
 * Restores device registers/GP0/VRAM, clears overdraw guards, rebuilds renderer
 * and invalidates output caches without presenting. CPU/Config are untouched.
 * ENGINE failure requires discard/cold reopen; this is not a machine loader
 * or permission to restore arbitrary external files. */
int pcsx_pico_gpu_snapshot_restore(const void *buffer, size_t bytes);
/* CD must be closed before its video device; active callbacks also reject. */
int pcsx_pico_gpu_close(void);
#endif
