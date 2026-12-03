/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "pcsx_io.h"
#include "pcsx_gpu.h"
#include "pcsx_spu.h"
#include "pcsx_bios.h"
#include "sio.h"
#include "psxevents.h"
#include "psxhw.h"
#include <assert.h>
#include <stdint.h>

static unsigned live, enabled, dirty, exhausted;
static uint64_t revisions[2];
static uint16_t buttons[2];
static unsigned connected[2];
static const char tokens[2][8] = {"pico:1", "pico:2"};
static char *card(unsigned slot) { return slot ? Mcd2Data : Mcd1Data; }
static int transition(void)
{
	return pcsx_pico_gpu_state() == PCSX_GPU_TRANSITION ||
		pcsx_pico_spu_state() == PCSX_SPU_TRANSITION ||
		pcsx_pico_bios_state() == PCSX_BIOS_TRANSITION;
}
static int ready(void)
{
	return psxCpu == &psxInt && psxRegs.ptrs.psxM && psxRegs.ptrs.psxH &&
		psxRegs.ptrs.psxR && psxRegs.ptrs.memRLUT && psxRegs.ptrs.memWLUT;
}
static void changed(unsigned slot)
{
	dirty |= 1u << slot;
	if (revisions[slot] == UINT64_MAX) exhausted |= 1u << slot;
	else revisions[slot]++;
}
static void format(unsigned slot)
{
	uint8_t *p = (uint8_t *)card(slot);
	memset(p, 0, MCD_SIZE); p[0] = 'M'; p[1] = 'C'; p[127] = 'M' ^ 'C';
	for (unsigned i = 1; i < 16; i++) {
		p[i * 128] = p[i * 128 + 127] = 0xa0;
		p[i * 128 + 8] = p[i * 128 + 9] = 0xff;
	}
	for (unsigned i = 16; i < 36; i++) {
		memset(p + i * 128, 0xff, 4);
		p[i * 128 + 8] = p[i * 128 + 9] = 0xff;
	}
	McdFlag[slot] = 8;
	changed(slot);
}
static int token(const char *path)
{
	if (!live || !path) return -1;
	for (unsigned i = 0; i < 2; i++)
		if ((enabled & (1u << i)) && !strcmp(path, tokens[i])) return (int)i;
	return -1;
}

/* Called by the actual SIO and BIOS engines. Never opens a desktop path. */
void SaveMcd(char *path, char *data, uint32_t offset, int size)
{
	int slot = token(path);
	if (slot < 0 || data != card((unsigned)slot) || size <= 0 ||
		offset >= MCD_SIZE || (unsigned)size > MCD_SIZE - offset) return;
	changed((unsigned)slot);
}
void LoadMcd(int number, char *path)
{
	if (number < 1 || number > 2 || token(path) != number - 1) return;
	/* Images were loaded before open. HLE format calls this after CreateMcd;
	 * rereading disk here would discard the newly formatted RAM image. */
	McdDisable[number - 1] = 0; McdFlag[number - 1] |= 8;
}
void LoadMcds(char *a, char *b) { LoadMcd(1, a); LoadMcd(2, b); }
void CreateMcd(char *path)
{
	int slot = token(path);
	if (slot >= 0) format((unsigned)slot);
}

static void read_pad(unsigned port, PadDataS *pad, int *multitap)
{
	if (multitap) *multitap = 0;
	pad->controllerType = live && connected[port] ? PSE_PAD_TYPE_STANDARD : PSE_PAD_TYPE_NONE;
	pad->buttonStatus = (uint16_t)~buttons[port];
	pad->portMultitap = 0;
}
void PAD1_readPort(PadDataS *pad, int *multitap) { read_pad(0, pad, multitap); }
void PAD2_readPort(PadDataS *pad, int *multitap) { read_pad(1, pad, multitap); }
/* These paths cannot be selected by the digital-only frontend. */
void pl_gun_byte2(int port, unsigned char byte)
{ (void)port; (void)byte; assert(0 && "PS1 lightgun is not exposed"); }
void plat_trigger_vibrate(int pad, int low, int high)
{ (void)pad; (void)low; (void)high; assert(0 && "PS1 analog rumble is not exposed"); }

int pcsx_pico_io_live(void) { return (int)live; }
int pcsx_pico_io_capture(void *token)
{
	uint32_t meta[] = {live, enabled, dirty, exhausted, buttons[0], buttons[1], connected[0], connected[1]};
	if (transition() || !ready()) return PCSX_IO_BUSY;
	SaveFuncs.write(token, meta, sizeof(meta));
	SaveFuncs.write(token, revisions, sizeof(revisions));
	SaveFuncs.write(token, McdFlag, sizeof(McdFlag));
	SaveFuncs.write(token, McdDisable, sizeof(McdDisable));
	SaveFuncs.write(token, Mcd1Data, MCD_SIZE); SaveFuncs.write(token, Mcd2Data, MCD_SIZE);
	return PCSX_IO_OK;
}
unsigned pcsx_pico_card_dirty(void) { return dirty; }
int pcsx_pico_io_open(const void *a, const void *b, size_t bytes, unsigned mask)
{
	const void *images[2] = {a, b};
	if (live || transition()) return PCSX_IO_BUSY;
	if (!ready() || bytes != MCD_SIZE || mask > 3u ||
		(a && !(mask & 1)) || (b && !(mask & 2)) ||
		(a && (uintptr_t)a > (uintptr_t)-1 - MCD_SIZE) ||
		(b && (uintptr_t)b > (uintptr_t)-1 - MCD_SIZE)) return PCSX_IO_ARGUMENT;
	/* Caller images must be disjoint from the core's destination card arrays. */
	for (unsigned i = 0; i < 2; i++) for (unsigned j = 0; j < 2; j++) {
		uintptr_t x = (uintptr_t)images[i], y = (uintptr_t)card(j);
		if (images[i] && (x <= y ? y - x < MCD_SIZE : x - y < MCD_SIZE)) return PCSX_IO_ARGUMENT;
	}
	enabled = mask; dirty = exhausted = 0;
	memset(buttons, 0, sizeof(buttons)); memset(connected, 0, sizeof(connected));
	padReset(); sioReset();
	psxHwWriteIstat(~0x80u);
	for (unsigned i = 0; i < 2; i++) {
		McdDisable[i] = !(mask & (1u << i));
		if (!(mask & (1u << i))) memset(card(i), 0, MCD_SIZE);
		else if (images[i]) memcpy(card(i), images[i], MCD_SIZE);
		else format(i);
	}
	strcpy(Config.Mcd1, mask & 1 ? tokens[0] : "none");
	strcpy(Config.Mcd2, mask & 2 ? tokens[1] : "none");
	live = 1;
	return PCSX_IO_OK;
}
int pcsx_pico_pad_set(unsigned port, uint16_t pressed, unsigned present)
{
	if (transition()) return PCSX_IO_BUSY;
	if (!live || port > 1 || present > 1) return PCSX_IO_ARGUMENT;
	buttons[port] = pressed; connected[port] = present;
	return PCSX_IO_OK;
}
int pcsx_pico_card_copy(unsigned slot, void *dst, size_t bytes, uint64_t *revision)
{
	uintptr_t x = (uintptr_t)dst;
	if (transition()) return PCSX_IO_BUSY;
	if (!live || slot > 1 || !(enabled & (1u << slot)) || !dst || bytes != MCD_SIZE ||
		!revision || x > (uintptr_t)-1 - MCD_SIZE) return PCSX_IO_ARGUMENT;
	for (unsigned j = 0; j < 2; j++) {
		uintptr_t y = (uintptr_t)card(j);
		if (x <= y ? y - x < MCD_SIZE : x - y < MCD_SIZE) return PCSX_IO_ARGUMENT;
	}
	memcpy(dst, card(slot), MCD_SIZE); *revision = revisions[slot];
	return PCSX_IO_OK;
}
int pcsx_pico_card_ack(unsigned slot, uint64_t revision)
{
	if (transition()) return PCSX_IO_BUSY;
	if (!live || slot > 1 || !(enabled & (1u << slot))) return PCSX_IO_ARGUMENT;
	if (revision != revisions[slot] || (exhausted & (1u << slot))) return PCSX_IO_DIRTY;
	dirty &= ~(1u << slot);
	return PCSX_IO_OK;
}
int pcsx_pico_io_close(unsigned discard)
{
	if (transition()) return PCSX_IO_BUSY;
	if (discard > 1) return PCSX_IO_ARGUMENT;
	if (dirty && !discard) return PCSX_IO_DIRTY;
	if (!live) return PCSX_IO_OK;
	sioWriteCtrl16(0); padReset();
	psxHwWriteIstat(~0x80u);
	schedule_timeslice(&psxRegs);
	live = enabled = dirty = 0; McdDisable[0] = McdDisable[1] = 1;
	Config.Mcd1[0] = Config.Mcd2[0] = 0;
	return PCSX_IO_OK;
}
