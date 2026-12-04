/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "pcsx_mdec.h"
#include "pcsx_state.h"
#include "pcsx_memory.h"
#include "pcsx_runtime.h"
#include "pcsx_gpu.h"
#include "pcsx_spu.h"
#include "pcsx_bios.h"
#include "pcsx_cd.h"
#include "r3000a.h"
#include <stdint.h>

size_t pcsx_backend_mdec_state_bytes(void);
int pcsx_backend_mdec_capture(void *token);
int pcsx_backend_mdec_state_check(const void *buffer, size_t bytes);
int pcsx_backend_mdec_state_context_check(const void *buffer, size_t bytes,
	uint32_t pending, uint32_t input_cycles, uint32_t output_cycles);
int pcsx_backend_mdec_state_restore(const void *buffer, size_t bytes);
static int busy;
static int blocked(void)
{
	return busy || pcsx_pico_runtime_busy() || pcsx_pico_cd_busy() ||
		pcsx_pico_gpu_state() == PCSX_GPU_TRANSITION || pcsx_pico_spu_state() == PCSX_SPU_TRANSITION ||
		pcsx_pico_bios_state() == PCSX_BIOS_TRANSITION || psxRegs.cpuInRecursion;
}
static int ready(void)
{
	return pcsx_pico_memory_state() == PCSX_MEMORY_OPEN && psxCpu == &psxInt &&
		psxRegs.ptrs.psxM && psxRegs.ptrs.psxH;
}
size_t pcsx_pico_mdec_snapshot_bytes(void) { return pcsx_backend_mdec_state_bytes(); }
int pcsx_pico_mdec_snapshot_capture(void *token)
{
	if (blocked()) return PCSX_MDEC_BUSY;
	if (!ready() || !token || !pcsx_pico_state_live()) return PCSX_MDEC_ARGUMENT;
	return pcsx_backend_mdec_capture(token) ? PCSX_MDEC_ENGINE : PCSX_MDEC_OK;
}
int pcsx_pico_mdec_snapshot_check(const void *buffer, size_t bytes)
{
	if (!buffer || bytes != pcsx_pico_mdec_snapshot_bytes() || bytes > (uintptr_t)-1 - (uintptr_t)buffer)
		return PCSX_MDEC_ARGUMENT;
	return pcsx_backend_mdec_state_check(buffer, bytes) ? PCSX_MDEC_FORMAT : PCSX_MDEC_OK;
}
int pcsx_pico_mdec_snapshot_context_check(const void *buffer, size_t bytes,
	uint32_t pending, uint32_t input_cycles, uint32_t output_cycles)
{
	int rc = pcsx_pico_mdec_snapshot_check(buffer, bytes);
	if (rc) return rc;
	return pcsx_backend_mdec_state_context_check(buffer, bytes, pending, input_cycles, output_cycles) ?
		PCSX_MDEC_FORMAT : PCSX_MDEC_OK;
}
int pcsx_pico_mdec_snapshot_restore(const void *buffer, size_t bytes)
{
	void *token = NULL;
	if (blocked() || pcsx_pico_state_live()) return PCSX_MDEC_BUSY;
	if (!ready() || !buffer || bytes != pcsx_pico_mdec_snapshot_bytes() ||
		bytes > (uintptr_t)-1 - (uintptr_t)buffer) return PCSX_MDEC_ARGUMENT;
	if (pcsx_pico_state_begin((void *)buffer, bytes, PCSX_STATE_READ, &token)) return PCSX_MDEC_ARGUMENT;
	int rc = pcsx_pico_mdec_snapshot_check(buffer, bytes);
	if (pcsx_pico_state_abort(token)) return PCSX_MDEC_BUSY;
	if (rc) return rc;
	busy = 1;
	rc = pcsx_backend_mdec_state_restore(buffer, bytes);
	busy = 0;
	return rc ? PCSX_MDEC_ENGINE : PCSX_MDEC_OK;
}
