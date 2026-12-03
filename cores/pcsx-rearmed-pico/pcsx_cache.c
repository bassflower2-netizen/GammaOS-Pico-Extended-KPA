/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "pcsx_cache.h"
#include "pcsx_state.h"
#include "pcsx_memory.h"
#include "pcsx_runtime.h"
#include "pcsx_gpu.h"
#include "pcsx_spu.h"
#include "pcsx_bios.h"
#include "pcsx_cd.h"
#include "r3000a.h"
#include <stdint.h>
#include <string.h>

int pcsx_backend_cache_capture(void *token);
int pcsx_backend_cache_restore(const void *buffer);
static int blocked(void)
{
	return pcsx_pico_runtime_busy() || pcsx_pico_cd_busy() ||
		pcsx_pico_gpu_state() == PCSX_GPU_TRANSITION || pcsx_pico_spu_state() == PCSX_SPU_TRANSITION ||
		pcsx_pico_bios_state() == PCSX_BIOS_TRANSITION;
}
static int ready(void) { return pcsx_pico_memory_state() == PCSX_MEMORY_OPEN && psxCpu == &psxInt; }
int pcsx_pico_cache_capture(void *token)
{
	if (blocked()) return PCSX_CACHE_BUSY;
	if (!ready() || !pcsx_pico_state_live() || !token) return PCSX_CACHE_ARGUMENT;
	return pcsx_backend_cache_capture(token) ? PCSX_CACHE_ENGINE : PCSX_CACHE_OK;
}
int pcsx_pico_cache_check(const void *buffer, size_t bytes)
{
	const uint8_t *p = buffer;
	if (!p || bytes != PCSX_CACHE_BYTES || bytes > (uintptr_t)-1 - (uintptr_t)p) return PCSX_CACHE_ARGUMENT;
	for (unsigned i = 0; i < 256; i++) {
		uint32_t tag;
		memcpy(&tag, p + i * 20u, sizeof(tag)); /* caller bytes need not be aligned */
		/* Invalid entries use the real engine's all-ones sentinel. A valid
		 * tag is a cached aligned PC, in the slot selected by its low bits. */
		if (tag != UINT32_MAX && (tag >= 0xa0000000u || (tag & 3u) || ((tag >> 4) & 255u) != i))
			return PCSX_CACHE_FORMAT;
	}
	return PCSX_CACHE_OK;
}
int pcsx_pico_cache_restore(const void *buffer, size_t bytes)
{
	void *token = NULL;
	if (blocked() || pcsx_pico_state_live()) return PCSX_CACHE_BUSY;
	if (!ready() || !buffer || bytes != PCSX_CACHE_BYTES) return PCSX_CACHE_ARGUMENT;
	/* Reuse the production transport's owned-region/metadata alias checks,
	 * but release its lease before the one complete cache copy. */
	if (pcsx_pico_state_begin((void *)buffer, bytes, PCSX_STATE_READ, &token)) return PCSX_CACHE_ARGUMENT;
	if (pcsx_pico_state_abort(token)) return PCSX_CACHE_BUSY;
	int rc = pcsx_pico_cache_check(buffer, bytes);
	if (rc) return rc;
	return pcsx_backend_cache_restore(buffer) ? PCSX_CACHE_ARGUMENT : PCSX_CACHE_OK;
}
