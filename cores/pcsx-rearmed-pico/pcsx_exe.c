/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "pcsx_exe.h"
#include "pcsx_timing.h"
#include "pcsx_spu.h"
#include "pcsx_gpu.h"
#include "pcsx_bios.h"
#include "pcsx_io.h"
#include "pcsx_cd.h"
#include "r3000a.h"
#include "psxinterpreter.h"
#include "psxmem.h"
#include <stddef.h>

static void apply_exe(const ps1_exe_info *info)
{
	psxCpu->Clear(info->load_address, info->load_size / 4u);
	psxRegs.pc = info->pc;
	psxRegs.GPR.n.gp = info->gp;
	psxRegs.GPR.n.sp = psxRegs.GPR.n.fp = info->sp;
	psxCpu->Notify(R3000ACPU_NOTIFY_AFTER_LOAD, NULL);
}

int pcsx_pico_load_exe(fat_file *file)
{
	ps1_exe_info info;
	int rc;
	if (psxCpu != &psxInt || !psxRegs.ptrs.psxM)
		return PS1_EXE_ARGUMENT;
	rc = ps1_exe_load(file, psxRegs.ptrs.psxM, PS1_RAM_BYTES, &info);
	if (rc) return rc;
	apply_exe(&info);
	return PS1_EXE_OK;
}

int pcsx_pico_boot_exe(fat_file *file, unsigned region, unsigned fractional)
{
	ps1_exe_info info;
	int rc;
	if (psxCpu != &psxInt || !psxRegs.ptrs.psxM || !psxRegs.ptrs.psxH ||
		!psxRegs.ptrs.psxR || !psxRegs.ptrs.memRLUT || !psxRegs.ptrs.memWLUT ||
		pcsx_pico_spu_state() != PCSX_SPU_CLOSED ||
		pcsx_pico_gpu_state() != PCSX_GPU_CLOSED ||
		pcsx_pico_bios_state() != PCSX_BIOS_CLOSED ||
		pcsx_pico_io_live() || pcsx_pico_cd_live() ||
		region > PSX_TYPE_PAL || fractional > 1u)
		return PS1_EXE_ARGUMENT;
	rc = ps1_exe_load(file, psxRegs.ptrs.psxM, PS1_RAM_BYTES, &info);
	if (rc) return rc;
	/* Preserve the actual mapper/LUT allocation, reset only CPU state. */
	memset(&psxRegs, 0, offsetof(psxRegisters, ptrs));
	Config.Cpu = CPU_INTERPRETER;
	Config.HLE = 0; /* No BIOS service is initialized by this CPU-stage entry. */
	Config.cycle_multiplier = CYCLE_MULT_DEFAULT;
	psxRegs.CP0.n.SR = (0x10600000u | (1u << 30)) & ~(1u << 22);
	psxRegs.CP0.n.PRid = 2;
	psxRegs.biosBranchCheck = 0xffffffffu;
	psxCpu->Reset();
	psxCpu->ApplyConfig();
	psxMemOnIsolate(0);
	/* Preconditions above make reset infallible; no callbacks run in it. */
	if (pcsx_pico_timing_reset(region, fractional)) return PS1_EXE_ARGUMENT;
	apply_exe(&info);
	return PS1_EXE_OK;
}
