/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "pcsx_machine.h"
#include "pcsx_memory.h"
#include "pcsx_runtime.h"
#include "pcsx_state.h"
#include "pcsx_gpu.h"
#include "pcsx_spu.h"
#include "pcsx_bios.h"
#include "pcsx_io.h"
#include "pcsx_cd.h"
#include "r3000a.h"

int pcsx_pico_machine_close(unsigned discard)
{
	int failed = 0, memory = pcsx_pico_memory_state();
	if (discard > 1) return PCSX_MACHINE_ARGUMENT;
	if (memory == PCSX_MEMORY_TRANSITION || pcsx_pico_state_live() ||
		pcsx_pico_runtime_busy() || pcsx_pico_cd_busy() || psxRegs.cpuInRecursion ||
		pcsx_pico_gpu_state() == PCSX_GPU_TRANSITION || pcsx_pico_spu_state() == PCSX_SPU_TRANSITION ||
		pcsx_pico_bios_state() == PCSX_BIOS_TRANSITION) return PCSX_MACHINE_BUSY;
	if (memory == PCSX_MEMORY_CLOSED) {
		return !psxCpu && !psxRegs.ptrs.psxM && !psxRegs.ptrs.psxP && !psxRegs.ptrs.psxH &&
			!psxRegs.ptrs.psxR && !psxRegs.ptrs.memRLUT && !psxRegs.ptrs.memWLUT &&
			!pcsx_pico_runtime_live() && !pcsx_pico_cd_live() && !pcsx_pico_io_live() &&
			pcsx_pico_gpu_state() == PCSX_GPU_CLOSED && pcsx_pico_spu_state() == PCSX_SPU_CLOSED &&
			pcsx_pico_bios_state() == PCSX_BIOS_CLOSED ? PCSX_MACHINE_OK : PCSX_MACHINE_ARGUMENT;
	}
	if (!pcsx_pico_memory_bound()) return PCSX_MACHINE_ARGUMENT;
	if (!psxRegs.stop) return PCSX_MACHINE_BUSY;
	if (!discard && pcsx_pico_card_dirty()) return PCSX_MACHINE_DIRTY;
	/* All admission happens above. Existing participants enforce their own
	 * exact bindings; keep trying dependent cleanup on an unexpected failure. */
	failed |= pcsx_pico_runtime_close() != 0;
	failed |= pcsx_pico_cd_close() != 0;
	failed |= pcsx_pico_io_close(discard) != 0;
	failed |= pcsx_pico_gpu_close() != 0;
	failed |= pcsx_pico_spu_close() != 0;
	failed |= pcsx_pico_bios_close() != 0;
	failed |= pcsx_pico_memory_close() != 0;
	if (failed) psxRegs.stop = PCSX_RUNTIME_STOP;
	return failed ? PCSX_MACHINE_ENGINE : PCSX_MACHINE_OK;
}
