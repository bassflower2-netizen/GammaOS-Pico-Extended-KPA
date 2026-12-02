/* SPDX-License-Identifier: GPL-2.0-or-later
 * Probe-only peripheral providers. The fixture never accesses devices/BIOS.
 * Any such call fails immediately instead of simulating a working machine. */
#include "r3000a.h"
#include "psxhw.h"
#include "psxbios.h"
#include "psxhle.h"
#include "psxevents.h"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

PcsxConfig Config;
Rcnt rcnts[4];

static void unavailable(void)
{
	fputs("Unexpected PS1 peripheral/BIOS call in CPU-only probe\n", stderr);
	abort();
}
void (*biosA0[256])() = {[0 ... 255] = unavailable};
static void (*bios_other[256])() = {[0 ... 255] = unavailable};
void (**biosB0)() = bios_other;
void (*biosC0[256 + 128])() = {[0 ... 383] = unavailable};
void (* const psxHLEt[hleop_count_])() = {[0 ... hleop_count_ - 1] = unavailable};

void SysPrintf(const char *fmt, ...)
{
	va_list ap; va_start(ap, fmt); vfprintf(stderr, fmt, ap); va_end(ap);
}
void SysMessage(const char *fmt, ...)
{
	va_list ap; va_start(ap, fmt); vfprintf(stderr, fmt, ap); va_end(ap);
}
void irq_test(psxCP0Regs *cp0)
{
	assert(!(cp0->n.SR & 1u) && !psxRegs.interrupt);
}
void psxRcntUpdate(void) { unavailable(); }
void psxBiosCheckBranch(void) { unavailable(); }
void psxBiosInit(void) { unavailable(); }
void psxBiosShutdown(void) { unavailable(); }
void psxBiosSetupBootState(void) { unavailable(); }
int BiosBootBypass(void) { unavailable(); return 0; }
void psxHwReset(void) { unavailable(); }
void padReset(void) { unavailable(); }
void MiscShutdown(void) { unavailable(); }

u8 psxHwRead8(psxRegisters *r, u32 a)
{ (void)r; (void)a; unavailable(); return 0; }
u16 psxHwRead16(psxRegisters *r, u32 a)
{ (void)r; (void)a; unavailable(); return 0; }
u32 psxHwRead32(psxRegisters *r, u32 a)
{ (void)r; (void)a; unavailable(); return 0; }
void psxHwWrite8(psxRegisters *r, u32 a, u32 v)
{ (void)r; (void)a; (void)v; unavailable(); }
void psxHwWrite16(psxRegisters *r, u32 a, u32 v)
{ (void)r; (void)a; (void)v; unavailable(); }
void psxHwWrite32(psxRegisters *r, u32 a, u32 v)
{ (void)r; (void)a; (void)v; unavailable(); }
