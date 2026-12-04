/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "pcsx_runtime.h"
#include "pcsx_memory.h"
#include "pcsx_gpu.h"
#include "pcsx_spu.h"
#include "pcsx_bios.h"
#include "r3000a.h"
#include "psxinterpreter.h"
#include "psxcounters.h"
#include <stdarg.h>
#include <stdio.h>

/* Production-owned configuration; frontend settings/persistence are separate.
 * Preserve the actual pinned PcsxConfig ABI used by every engine unit. */
PcsxConfig Config = {.Cpu = CPU_INTERPRETER, .HLE = 1, .cycle_multiplier = CYCLE_MULT_DEFAULT};
static pcsx_pico_frame_fn frame_output;
static pcsx_pico_log_fn log_output;
static void *output_ctx;
static int live, busy, error;
int pcsx_pico_runtime_live(void) { return live || busy; }
int pcsx_pico_runtime_busy(void) { return busy; }
int pcsx_pico_runtime_error(void) { return error; }
void pcsx_pico_runtime_legacy_stop(void)
{
	if (!error) error = PCSX_RUNTIME_LIFECYCLE;
	psxRegs.stop = PCSX_RUNTIME_STOP;
}
static int transition(void)
{
	return pcsx_pico_gpu_state() == PCSX_GPU_TRANSITION || pcsx_pico_spu_state() == PCSX_SPU_TRANSITION ||
		pcsx_pico_bios_state() == PCSX_BIOS_TRANSITION;
}
int pcsx_pico_runtime_open(pcsx_pico_frame_fn frame, pcsx_pico_log_fn log, void *ctx)
{
	if (live || busy || transition()) return PCSX_RUNTIME_BUSY;
	if (!frame || pcsx_pico_memory_state() != PCSX_MEMORY_OPEN || psxCpu != &psxInt ||
		Config.PsxStdIn || Config.PsxStdOut) return PCSX_RUNTIME_ARGUMENT;
	frame_output = frame; log_output = log; output_ctx = ctx;
	error = 0; live = 1;
	return PCSX_RUNTIME_OK;
}
int pcsx_pico_runtime_close(void)
{
	if (busy || transition()) return PCSX_RUNTIME_BUSY;
	live = 0; frame_output = NULL; log_output = NULL; output_ctx = NULL;
	return PCSX_RUNTIME_OK;
}
void EmuUpdate(void)
{
	if (error) { psxRegs.stop = PCSX_RUNTIME_STOP; return; }
	if (busy || !live || pcsx_pico_memory_state() != PCSX_MEMORY_OPEN || psxCpu != &psxInt) {
		error = busy ? PCSX_RUNTIME_REENTRY : PCSX_RUNTIME_UNBOUND;
		psxRegs.stop = PCSX_RUNTIME_STOP;
		return;
	}
	busy = 1; frame_output(output_ctx, frame_counter, psxRegs.cycle); busy = 0;
}
static void diagnostic(unsigned message, const char *fmt, va_list args)
{
	char text[PCSX_RUNTIME_LOG_BYTES];
	int n;
	/* Detached/recursive diagnostics are dropped. Debug-terminal guest output
	 * is not a supported native entry; do not format its guest-owned pointers. */
	if (!live || busy || !log_output || !fmt || Config.PsxStdIn || Config.PsxStdOut) return;
	busy = 1;
	n = vsnprintf(text, sizeof(text), fmt, args);
	if (n >= 0) {
		size_t bytes = (size_t)n < sizeof(text) ? (size_t)n : sizeof(text) - 1u;
		log_output(output_ctx, message, text, bytes);
	}
	busy = 0;
}
void SysPrintf(const char *fmt, ...)
{
	va_list args; va_start(args, fmt); diagnostic(0, fmt, args); va_end(args);
}
void SysMessage(const char *fmt, ...)
{
	va_list args; va_start(args, fmt); diagnostic(1, fmt, args); va_end(args);
}
