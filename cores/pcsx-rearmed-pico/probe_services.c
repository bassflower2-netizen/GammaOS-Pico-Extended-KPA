/* SPDX-License-Identifier: GPL-2.0-or-later
 * Probe-only unbound BIOS/ISO-executable providers. CPU/MMIO/timers/IRQs,
 * GPU, SPU, BIOS HLE, SIO, pads, cards, MDEC and CD controller use the actual engine. EmuUpdate counts frame notices. */
#include "r3000a.h"
#include "psxhw.h"
#include "psxbios.h"
#include "psxhle.h"
#include "psxevents.h"
#include "psxdma.h"
#include "mdec.h"
#include "cdrom.h"
#include "probe_services.h"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

PcsxConfig Config;

static void unavailable(void)
{
	fputs("Unbound PS1 BIOS/ISO-executable provider in machine probe\n", stderr);
	abort();
}

void SysPrintf(const char *fmt, ...)
{
	va_list ap; va_start(ap, fmt); vfprintf(stderr, fmt, ap); va_end(ap);
}
void SysMessage(const char *fmt, ...)
{
	va_list ap; va_start(ap, fmt); vfprintf(stderr, fmt, ap); va_end(ap);
}
int BiosBootBypass(void) { unavailable(); return 0; }
void MiscShutdown(void) { unavailable(); }
int CheckCdrom(void) { unavailable(); return -1; }
int LoadCdromMainExe(const char *path) { (void)path; unavailable(); return -1; }
int LoadCdromFile(const char *path, int full, EXE_HEADER *head, u8 *time)
{ (void)path; (void)full; (void)head; (void)time; unavailable(); return -1; }
struct pcsx_probe_frames pcsx_probe_frame_counts;
static int frames_allowed;
void pcsx_probe_allow_frames(int allow)
{
	memset(&pcsx_probe_frame_counts, 0, sizeof(pcsx_probe_frame_counts));
	frames_allowed = allow;
}
void EmuUpdate(void)
{
	assert(frames_allowed);
	pcsx_probe_frame_counts.updates++;
}

char CdromId[10]; /* ISO executable/region identification is a later binding. */
