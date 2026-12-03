/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "pcsx_memory.h"
#include "pcsx_spu.h"
#include "pcsx_gpu.h"
#include "pcsx_bios.h"
#include "pcsx_io.h"
#include "pcsx_cd.h"
#include "pcsx_runtime.h"
#include "pcsx_state.h"
#include "r3000a.h"
#include "psxinterpreter.h"
#include "psxmem.h"
#include "psxmem_map.h"
#include <string.h>

/* Only the source-pinned memory unit receives these internal names. Keep its
 * real LUT/mirror/MMIO implementation; replace allocation and lifecycle entry. */
int pcsx_backend_mem_init(void);
void pcsx_backend_mem_shutdown(void);
void pcsx_backend_mem_reset(void);
static uint8_t *workspace;
static int phase, initializing, fault;
static unsigned mapped;
static const size_t fixed_sizes[] = {0x210000u, 0x10000u, 0x80000u};
static size_t slot_bytes(unsigned slot)
{
	return slot < 3 ? fixed_sizes[slot] : (1u << (32 - PSXM_SHIFT)) * sizeof(uintptr_t) * 2u;
}
static size_t slot_offset(unsigned slot)
{
	size_t offset = 0;
	for (unsigned i = 0; i < slot; i++) offset += slot_bytes(i);
	return offset;
}
size_t pcsx_pico_memory_bytes(void) { return slot_offset(4); }
int pcsx_pico_memory_state(void) { return phase; }
int pcsx_pico_memory_bound(void)
{
	uintptr_t *lut = (uintptr_t *)(workspace ? workspace + slot_offset(3) : NULL);
	return phase == PCSX_MEMORY_OPEN && workspace && mapped == 15u && psxCpu == &psxInt &&
		psxRegs.ptrs.psxM == workspace && psxRegs.ptrs.psxP == workspace + 0x200000u &&
		psxRegs.ptrs.psxH == workspace + slot_offset(1) && psxRegs.ptrs.psxR == workspace + slot_offset(2) &&
		psxRegs.ptrs.memRLUT == lut && psxRegs.ptrs.memWLUT == lut + (1u << (32 - PSXM_SHIFT));
}
static int overlaps(uintptr_t a, size_t bytes, const void *other, size_t length)
{
	uintptr_t b = (uintptr_t)other;
	return bytes && length && (a <= b ? b - a < bytes : a - b < length);
}
int pcsx_pico_memory_overlaps(const void *ptr, size_t bytes)
{
	return phase != PCSX_MEMORY_CLOSED && overlaps((uintptr_t)ptr, bytes, workspace, pcsx_pico_memory_bytes());
}
static int devices_closed(void)
{
	return pcsx_pico_gpu_state() == PCSX_GPU_CLOSED && pcsx_pico_spu_state() == PCSX_SPU_CLOSED &&
		pcsx_pico_bios_state() == PCSX_BIOS_CLOSED && !pcsx_pico_io_live() && !pcsx_pico_cd_live() &&
		!pcsx_pico_runtime_live() && !pcsx_pico_state_live();
}
/* Native replacements for the desktop mapper. Exact plan, no hooks, retries,
 * OS preferred addresses or allocation fallback. VRAM has its own arena API. */
void *psxMap(unsigned long address, size_t bytes, int fixed, enum psxMapTag tag)
{
	unsigned slot;
	if (phase != PCSX_MEMORY_TRANSITION || !initializing || fixed) return (void *)-1;
	if (tag == MAP_TAG_RAM && !address) slot = 0;
	else if (tag == MAP_TAG_OTHER && address == 0x1f800000u) slot = 1;
	else if (tag == MAP_TAG_OTHER && address == 0x1fc00000u) slot = 2;
	else if (tag == MAP_TAG_LUTS && !address) slot = 3;
	else { fault = 1; return (void *)-1; }
	if (bytes != slot_bytes(slot) || mapped != (1u << slot) - 1u) { fault = 1; return (void *)-1; }
	mapped |= 1u << slot;
	return workspace + slot_offset(slot);
}
void psxUnmap(void *ptr, size_t bytes, enum psxMapTag tag)
{
	if (phase != PCSX_MEMORY_TRANSITION) return;
	for (unsigned slot = 0; slot < 4; slot++) {
		unsigned expected = slot == 0 ? MAP_TAG_RAM : slot == 3 ? MAP_TAG_LUTS : MAP_TAG_OTHER;
		if (ptr == workspace + slot_offset(slot) && bytes == slot_bytes(slot) && (unsigned)tag == expected && (mapped & (1u << slot))) {
			mapped &= ~(1u << slot); return;
		}
	}
	fault = 1;
}
int psxMemInit(void)
{
	return phase == PCSX_MEMORY_TRANSITION && initializing && !mapped ? pcsx_backend_mem_init() : -1;
}
void psxMemShutdown(void)
{
	if (phase == PCSX_MEMORY_TRANSITION) pcsx_backend_mem_shutdown();
}
void psxMemReset(void)
{
	if (phase == PCSX_MEMORY_OPEN && devices_closed()) pcsx_backend_mem_reset();
}
int pcsx_pico_memory_open(void *arena, size_t bytes)
{
	uintptr_t start = (uintptr_t)arena;
	size_t used = pcsx_pico_memory_bytes();
	if (phase != PCSX_MEMORY_CLOSED || !devices_closed()) return PCSX_MEMORY_BUSY;
	if (!arena || (start & 63u) || bytes < used || used > (uintptr_t)-1 - start ||
		(psxCpu && psxCpu != &psxInt) || psxRegs.ptrs.psxM || psxRegs.ptrs.psxP || psxRegs.ptrs.psxH ||
		psxRegs.ptrs.psxR || psxRegs.ptrs.memRLUT || psxRegs.ptrs.memWLUT ||
		overlaps(start, used, &psxRegs, sizeof(psxRegs)) || overlaps(start, used, &Config, sizeof(Config)))
		return PCSX_MEMORY_ARGUMENT;
	phase = PCSX_MEMORY_TRANSITION; initializing = 1; workspace = arena; mapped = 0; fault = 0;
	memset(workspace, 0, used); memset(&psxRegs, 0, sizeof(psxRegs));
	if (psxInit() || fault || mapped != 15u) {
		pcsx_backend_mem_shutdown();
		memset(workspace, 0, used); memset(&psxRegs, 0, sizeof(psxRegs)); psxCpu = NULL;
		workspace = NULL; mapped = 0; initializing = 0; phase = PCSX_MEMORY_CLOSED;
		return PCSX_MEMORY_ENGINE;
	}
	pcsx_backend_mem_reset(); /* PIO fill, writable mirrors and generated-ROM-only reset */
	initializing = 0; phase = PCSX_MEMORY_OPEN;
	return PCSX_MEMORY_OK;
}
int pcsx_pico_memory_close(void)
{
	int rc;
	if (phase == PCSX_MEMORY_TRANSITION) return PCSX_MEMORY_BUSY;
	if (phase == PCSX_MEMORY_CLOSED) return PCSX_MEMORY_OK;
	if (!devices_closed()) return PCSX_MEMORY_BUSY;
	phase = PCSX_MEMORY_TRANSITION; initializing = 0;
	psxInt.Shutdown(); pcsx_backend_mem_shutdown();
	rc = fault || mapped ? PCSX_MEMORY_ENGINE : PCSX_MEMORY_OK;
	memset(&psxRegs, 0, sizeof(psxRegs)); psxCpu = NULL; Config.HLE = 0;
	memset(workspace, 0, pcsx_pico_memory_bytes()); workspace = NULL; mapped = 0; fault = 0;
	phase = PCSX_MEMORY_CLOSED;
	return rc;
}
