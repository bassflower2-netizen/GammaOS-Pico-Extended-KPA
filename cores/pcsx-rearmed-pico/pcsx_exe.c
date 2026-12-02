/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "pcsx_exe.h"
#include "r3000a.h"
#include "psxinterpreter.h"

int pcsx_pico_load_exe(fat_file *file)
{
	ps1_exe_info info;
	int rc;
	if (psxCpu != &psxInt || !psxRegs.ptrs.psxM)
		return PS1_EXE_ARGUMENT;
	rc = ps1_exe_load(file, psxRegs.ptrs.psxM, PS1_RAM_BYTES, &info);
	if (rc) return rc;
	psxCpu->Clear(info.load_address, info.load_size / 4u);
	psxRegs.pc = info.pc;
	psxRegs.GPR.n.gp = info.gp;
	psxRegs.GPR.n.sp = psxRegs.GPR.n.fp = info.sp;
	psxCpu->Notify(R3000ACPU_NOTIFY_AFTER_LOAD, NULL);
	return PS1_EXE_OK;
}
