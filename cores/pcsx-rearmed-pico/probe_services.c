/* SPDX-License-Identifier: GPL-2.0-or-later
 * Probe-only backend providers. CPU/MMIO/timers/IRQs use the actual engine.
 * Raster callback tests count notifications explicitly; other backend calls
 * fail instead of simulating a working GPU/SPU/CD/BIOS. */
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
void psxBiosCheckBranch(void) { unavailable(); }
void psxBiosInit(void) { unavailable(); }
void psxBiosShutdown(void) { unavailable(); }
void psxBiosSetupBootState(void) { unavailable(); }
int BiosBootBypass(void) { unavailable(); return 0; }
void padReset(void) { unavailable(); }
void MiscShutdown(void) { unavailable(); }

struct pcsx_probe_frames pcsx_probe_frame_counts;
static int frames_allowed;
void pcsx_probe_allow_frames(int allow)
{
	memset(&pcsx_probe_frame_counts, 0, sizeof(pcsx_probe_frame_counts));
	frames_allowed = allow;
}
static void raster_event(int entering, int field)
{
	assert(frames_allowed && (entering == 0 || entering == 1));
	assert(field == 0 || field == 1);
	if (entering) pcsx_probe_frame_counts.start++;
	else pcsx_probe_frame_counts.end++;
	pcsx_probe_frame_counts.last_field = (unsigned)field;
}
static u32 raster_status(void)
{
	assert(frames_allowed);
	return 0x10802000u;
}
static void audio_tick(unsigned int cycle, unsigned int flags)
{
	assert(frames_allowed && flags == 1);
	pcsx_probe_frame_counts.spu_ticks++;
	pcsx_probe_frame_counts.last_cycle = cycle;
}
void EmuUpdate(void)
{
	assert(frames_allowed);
	pcsx_probe_frame_counts.updates++;
}
static void bad_gpu_write(u32 value) { (void)value; unavailable(); }
static u32 bad_gpu_read(void) { unavailable(); return 0; }
static void bad_spu_write(unsigned long a, unsigned short v, unsigned int c)
{ (void)a; (void)v; (void)c; unavailable(); }
static unsigned short bad_spu_read(unsigned long a, unsigned int c)
{ (void)a; (void)c; unavailable(); return 0; }
GPUreadStatus GPU_readStatus = raster_status;
GPUreadData GPU_readData = bad_gpu_read;
GPUwriteData GPU_writeData = bad_gpu_write;
GPUwriteStatus GPU_writeStatus = bad_gpu_write;
GPUvBlank GPU_vBlank = raster_event;
SPUasync SPU_async = audio_tick;
SPUreadRegister SPU_readRegister = bad_spu_read;
SPUwriteRegister SPU_writeRegister = bad_spu_write;

#define FAIL_VOID(name) void name(void) { unavailable(); }
FAIL_VOID(sioInterrupt)
FAIL_VOID(sioReset)
FAIL_VOID(cdrInterrupt)
FAIL_VOID(cdrPlayReadInterrupt)
FAIL_VOID(cdrLidSeekInterrupt)
FAIL_VOID(cdrDmaInterrupt)
FAIL_VOID(cdrReset)
FAIL_VOID(gpuInterrupt)
FAIL_VOID(gpuotcInterrupt)
FAIL_VOID(mdec0Interrupt)
FAIL_VOID(mdec1Interrupt)
FAIL_VOID(mdecInit)
FAIL_VOID(spuInterrupt)
FAIL_VOID(spuDelayedIrq)
FAIL_VOID(spuUpdate)
FAIL_VOID(psxAbortDma2)
#define FAIL_DMA(name) void name(u32 a, u32 b, u32 c) \
	{ (void)a; (void)b; (void)c; unavailable(); }
FAIL_DMA(psxDma0)
FAIL_DMA(psxDma1)
FAIL_DMA(psxDma2)
FAIL_DMA(psxDma3)
FAIL_DMA(psxDma4)
FAIL_DMA(psxDma6)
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
