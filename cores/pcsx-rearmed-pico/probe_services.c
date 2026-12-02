/* SPDX-License-Identifier: GPL-2.0-or-later
 * Probe-only unbound CD/controller/MDEC/card providers. CPU/MMIO/timers/IRQs,
 * GPU, SPU and BIOS HLE use the actual engine. EmuUpdate counts frame notices. */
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
	fputs("Unbound PS1 CD/controller/MDEC/card provider in machine probe\n", stderr);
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
void padReset(void) { unavailable(); }
void MiscShutdown(void) { unavailable(); }
int CheckCdrom(void) { unavailable(); return -1; }
int LoadCdromMainExe(const char *path) { (void)path; unavailable(); return -1; }
int LoadCdromFile(const char *path, int full, EXE_HEADER *head, u8 *time)
{ (void)path; (void)full; (void)head; (void)time; unavailable(); return -1; }
char Mcd1Data[MCD_SIZE], Mcd2Data[MCD_SIZE];
unsigned char McdDisable[2], McdFlag[2];
void LoadMcd(int card, char *path) { (void)card; (void)path; unavailable(); }
void SaveMcd(char *path, char *data, uint32_t adr, int size)
{ (void)path; (void)data; (void)adr; (void)size; unavailable(); }
void CreateMcd(char *path) { (void)path; unavailable(); }
unsigned char PAD1_startPoll(void) { unavailable(); return 0; }
unsigned char PAD2_startPoll(void) { unavailable(); return 0; }
unsigned char PAD1_poll(unsigned char value, int *more)
{ (void)value; (void)more; unavailable(); return 0; }
unsigned char PAD2_poll(unsigned char value, int *more)
{ (void)value; (void)more; unavailable(); return 0; }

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

#define FAIL_VOID(name) void name(void) { unavailable(); }
FAIL_VOID(sioInterrupt)
FAIL_VOID(sioReset)
FAIL_VOID(cdrInterrupt)
FAIL_VOID(cdrPlayReadInterrupt)
FAIL_VOID(cdrLidSeekInterrupt)
FAIL_VOID(cdrDmaInterrupt)
FAIL_VOID(cdrReset)
FAIL_VOID(mdec0Interrupt)
FAIL_VOID(mdec1Interrupt)
FAIL_VOID(mdecInit)
#define FAIL_DMA(name) void name(u32 a, u32 b, u32 c) \
	{ (void)a; (void)b; (void)c; unavailable(); }
FAIL_DMA(psxDma0)
FAIL_DMA(psxDma1)
FAIL_DMA(psxDma3)
#define FAIL_READ8(name) u8 name(void) { unavailable(); return 0; }
FAIL_READ8(sioRead8)
FAIL_READ8(cdrRead0)
FAIL_READ8(cdrRead1)
FAIL_READ8(cdrRead2)
FAIL_READ8(cdrRead3)
#define FAIL_WRITE8(name) void name(u8 value) { (void)value; unavailable(); }
FAIL_WRITE8(sioWrite8)
FAIL_WRITE8(cdrWrite0)
FAIL_WRITE8(cdrWrite1)
FAIL_WRITE8(cdrWrite2)
FAIL_WRITE8(cdrWrite3)
void sioWriteMode16(u16 value) { (void)value; unavailable(); }
void sioWriteCtrl16(u16 value) { (void)value; unavailable(); }
u32 mdecRead0(void) { unavailable(); return 0; }
u32 mdecRead1(void) { unavailable(); return 0; }
void mdecWrite0(u32 value) { (void)value; unavailable(); }
void mdecWrite1(u32 value) { (void)value; unavailable(); }
