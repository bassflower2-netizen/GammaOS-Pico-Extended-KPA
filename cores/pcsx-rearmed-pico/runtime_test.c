/* SPDX-License-Identifier: GPL-2.0-or-later; production frontend binding tests. */
#include "pcsx_runtime.h"
#include "pcsx_machine.h"
#include "pcsx_memory.h"
#include "../../include/lib/zlib.h"
#include "r3000a.h"
#include "psxcounters.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

struct capture {
	unsigned frames, logs, frame, cycle, message, recurse, detached;
	size_t bytes;
	char text[PCSX_RUNTIME_LOG_BYTES];
};
static void frame_notice(void *ctx, unsigned frame, unsigned cycle);
static void log_notice(void *ctx, unsigned message, const char *text, size_t bytes);
static void rejection(struct capture *c)
{
	assert(pcsx_pico_runtime_close() == PCSX_RUNTIME_BUSY);
	assert(pcsx_pico_runtime_open(frame_notice, log_notice, c) == PCSX_RUNTIME_BUSY);
	assert(pcsx_pico_memory_close() == PCSX_MEMORY_BUSY);
	assert(pcsx_pico_machine_close(1) == PCSX_MACHINE_BUSY);
}
static void frame_notice(void *ctx, unsigned frame, unsigned cycle)
{
	struct capture *c = ctx; assert(!c->detached);
	c->frames++; c->frame = frame; c->cycle = cycle;
	rejection(c);
	if (c->recurse) EmuUpdate();
}
static void log_notice(void *ctx, unsigned message, const char *text, size_t bytes)
{
	struct capture *c = ctx; assert(!c->detached);
	assert(bytes < sizeof(c->text) && text[bytes] == 0);
	c->logs++; c->message = message; c->bytes = bytes;
	memcpy(c->text, text, bytes + 1u);
	rejection(c); SysMessage("recursive diagnostic must be dropped");
}
void pcsx_probe_runtime_test(void)
{
	struct capture c = {0};
	psxRegisters before = psxRegs;
	assert(!pcsx_pico_runtime_live() && !pcsx_pico_runtime_close());
	assert(pcsx_pico_runtime_open(NULL, log_notice, &c) == PCSX_RUNTIME_ARGUMENT);
	Config.PsxStdIn = 1;
	assert(pcsx_pico_runtime_open(frame_notice, log_notice, &c) == PCSX_RUNTIME_ARGUMENT); Config.PsxStdIn = 0;
	Config.PsxStdOut = 1;
	assert(pcsx_pico_runtime_open(frame_notice, log_notice, &c) == PCSX_RUNTIME_ARGUMENT); Config.PsxStdOut = 0;
	assert(!memcmp(&before, &psxRegs, sizeof(before)) && !pcsx_pico_runtime_live());
	EmuUpdate(); assert(pcsx_pico_runtime_error() == PCSX_RUNTIME_UNBOUND && psxRegs.stop == PCSX_RUNTIME_STOP);
	assert(!pcsx_pico_runtime_open(frame_notice, log_notice, &c) && !pcsx_pico_runtime_error());
	assert(psxRegs.stop == PCSX_RUNTIME_STOP); /* bind never resumes a failed CPU */
	psxRegs.stop = 0;
	unsigned old_frame = frame_counter; frame_counter = 123; psxRegs.cycle = 0xfffffffeu;
	EmuUpdate(); assert(c.frames == 1 && c.frame == 123 && c.cycle == 0xfffffffeu && !psxRegs.stop);
	assert(pcsx_pico_memory_close() == PCSX_MEMORY_BUSY);
	SysPrintf("native %u %s", 42u, "diagnostic");
	assert(c.logs == 1 && c.message == 0 && !strcmp(c.text, "native 42 diagnostic"));
	char long_text[512]; memset(long_text, 'X', sizeof(long_text)); long_text[511] = 0;
	SysMessage("%s", long_text);
	assert(c.logs == 2 && c.message == 1 && c.bytes == PCSX_RUNTIME_LOG_BYTES - 1u);
	for (unsigned i = 0; i < c.bytes; i++) assert(c.text[i] == 'X');
	Config.PsxStdOut = 1; SysPrintf("unsupported guest output %s", long_text); Config.PsxStdOut = 0;
	assert(c.logs == 2); /* no formatting/delivery of HLE debug-console data */
	c.recurse = 1; EmuUpdate();
	assert(c.frames == 2 && pcsx_pico_runtime_error() == PCSX_RUNTIME_REENTRY && psxRegs.stop == PCSX_RUNTIME_STOP);
	EmuUpdate(); assert(c.frames == 2 && pcsx_pico_runtime_error() == PCSX_RUNTIME_REENTRY);
	assert(!pcsx_pico_runtime_close() && !pcsx_pico_runtime_live()); c.detached = 1;
	SysMessage("detached diagnostic"); EmuUpdate();
	assert(c.frames == 2 && c.logs == 2 && pcsx_pico_runtime_error() == PCSX_RUNTIME_REENTRY);
	assert(!pcsx_pico_runtime_close());
	c.recurse = c.detached = 0;
	assert(!pcsx_pico_runtime_open(frame_notice, NULL, &c) && !pcsx_pico_runtime_error());
	SysPrintf("optional diagnostic sink absent"); EmuUpdate(); assert(c.frames == 3 && c.logs == 2);
	/* The production legacy reset cannot bootstrap through real-BIOS or
	 * desktop services without owned scratch/device/media arguments. */
	psxRegisters saved = psxRegs; PcsxConfig cfg = Config;
	u32 ram = crc32(0, psxRegs.ptrs.psxM, 0x210000), hw = crc32(0, psxRegs.ptrs.psxH, 0x10000);
	u32 rom = crc32(0, psxRegs.ptrs.psxR, 0x80000);
	psxReset(); saved.stop = PCSX_RUNTIME_STOP;
	assert(pcsx_pico_runtime_error() == PCSX_RUNTIME_LIFECYCLE && !memcmp(&saved, &psxRegs, sizeof(saved)));
	assert(!memcmp(&cfg, &Config, sizeof(cfg)) && ram == crc32(0, psxRegs.ptrs.psxM, 0x210000) &&
		hw == crc32(0, psxRegs.ptrs.psxH, 0x10000) && rom == crc32(0, psxRegs.ptrs.psxR, 0x80000));
	EmuUpdate(); assert(c.frames == 3 && pcsx_pico_runtime_error() == PCSX_RUNTIME_LIFECYCLE);
	assert(!pcsx_pico_runtime_close() && pcsx_pico_runtime_error() == PCSX_RUNTIME_LIFECYCLE);
	assert(!pcsx_pico_runtime_open(frame_notice, NULL, &c) && !pcsx_pico_runtime_error());
	assert(psxRegs.stop == PCSX_RUNTIME_STOP); /* explicit rebind never resumes CPU */
	assert(!pcsx_pico_runtime_close()); frame_counter = old_frame;
	puts("PCSX production legacy reset stopped without guest/arena mutation; fault latch and explicit rebind passed");
	puts("PCSX native config/frame/diagnostic binding, bounded logs, reentry/stop, detach and reuse passed");
}
