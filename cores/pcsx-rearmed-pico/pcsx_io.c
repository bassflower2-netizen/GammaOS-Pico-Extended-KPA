/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "pcsx_io.h"
#include "pcsx_gpu.h"
#include "pcsx_spu.h"
#include "pcsx_bios.h"
#include "pcsx_state.h"
#include "pcsx_memory.h"
#include "pcsx_runtime.h"
#include "pcsx_cd.h"
#include "io_state_layout.h"
#include "sio.h"
#include "psxevents.h"
#include "psxhw.h"
#include <assert.h>
#include <stdint.h>

static unsigned live, enabled, dirty, exhausted;
static uint64_t revisions[2];
static uint16_t buttons[2];
static unsigned connected[2];
static int state_busy;
static const char tokens[2][8] = {"pico:1", "pico:2"};
static char *card(unsigned slot) { return slot ? Mcd2Data : Mcd1Data; }
static int transition(void)
{
	return state_busy || pcsx_pico_gpu_state() == PCSX_GPU_TRANSITION ||
		pcsx_pico_spu_state() == PCSX_SPU_TRANSITION ||
		pcsx_pico_bios_state() == PCSX_BIOS_TRANSITION;
}
size_t pcsx_backend_sio_state_bytes(void);
int pcsx_backend_sio_capture(void *, unsigned);
int pcsx_backend_sio_state_check(const void *, size_t, unsigned);
int pcsx_backend_sio_event_check(uint32_t pending, uint32_t sio_cycles);
int pcsx_backend_sio_state_compatible(const void *, size_t);
int pcsx_backend_sio_state_hw_check(const void *, size_t, const void *, size_t);
int pcsx_backend_sio_state_restore(const void *, size_t, unsigned);
int pcsx_backend_sio_overlaps(const void *, size_t);
size_t pcsx_backend_pad_state_bytes(void);
int pcsx_backend_pad_capture(void *);
int pcsx_backend_pad_state_check(const void *, size_t);
int pcsx_backend_pad_state_restore(const void *, size_t);
int pcsx_backend_pad_overlaps(const void *, size_t);
int pcsx_pico_io_overlaps(const void *ptr, size_t bytes)
{
	uintptr_t x = (uintptr_t)ptr;
#define IO_OVERLAP(v) do { uintptr_t y = (uintptr_t)&(v); \
	if (bytes && (x <= y ? y - x < bytes : x - y < sizeof(v))) return 1; } while (0)
	IO_OVERLAP(live); IO_OVERLAP(enabled); IO_OVERLAP(dirty); IO_OVERLAP(exhausted);
	IO_OVERLAP(revisions); IO_OVERLAP(buttons); IO_OVERLAP(connected); IO_OVERLAP(state_busy);
	IO_OVERLAP(Mcd1Data); IO_OVERLAP(Mcd2Data); IO_OVERLAP(McdFlag); IO_OVERLAP(McdDisable);
#undef IO_OVERLAP
	return pcsx_backend_sio_overlaps(ptr, bytes) || pcsx_backend_pad_overlaps(ptr, bytes);
}
static int state_blocked(void)
{
	return transition() || pcsx_pico_runtime_busy() || pcsx_pico_cd_busy() || psxRegs.cpuInRecursion;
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
size_t pcsx_pico_io_snapshot_bytes(void)
{
	return sizeof(PcsxNativeIoState) + 2 * MCD_SIZE +
		pcsx_backend_sio_state_bytes() + pcsx_backend_pad_state_bytes();
}
int pcsx_pico_io_capture(void *token)
{
	PcsxNativeIoState s = {{PCSX_NATIVE_IO_TAG, live, enabled, dirty, exhausted,
		buttons[0], buttons[1], connected[0], connected[1]}, 0, {0, 0}, {0, 0}, {0, 0}, 0};
	if (state_blocked()) return PCSX_IO_BUSY;
	if (!live || !ready() || !token || !pcsx_pico_state_live()) return PCSX_IO_ARGUMENT;
	memcpy(s.revisions, revisions, sizeof(revisions));
	memcpy(s.flags, McdFlag, sizeof(McdFlag)); memcpy(s.disabled, McdDisable, sizeof(McdDisable));
	if (SaveFuncs.write(token, &s, sizeof(s)) != sizeof(s) ||
		SaveFuncs.write(token, Mcd1Data, MCD_SIZE) != MCD_SIZE ||
		SaveFuncs.write(token, Mcd2Data, MCD_SIZE) != MCD_SIZE ||
		pcsx_backend_sio_capture(token, enabled) || pcsx_backend_pad_capture(token)) return PCSX_IO_ENGINE;
	return PCSX_IO_OK;
}
int pcsx_pico_io_snapshot_check(const void *buffer, size_t bytes)
{
	const uint8_t *p = buffer;
	PcsxNativeIoState s;
	if (!p || bytes != pcsx_pico_io_snapshot_bytes() || bytes > (uintptr_t)-1 - (uintptr_t)p)
		return PCSX_IO_ARGUMENT;
	memcpy(&s, p, sizeof(s));
	unsigned mask = s.meta[2], saved_dirty = s.meta[3], saved_exhausted = s.meta[4];
	if (s.meta[0] != PCSX_NATIVE_IO_TAG || s.meta[1] != 1 || mask > 3 ||
		(saved_dirty & ~mask) || (saved_exhausted & ~saved_dirty) ||
		s.meta[5] > UINT16_MAX || s.meta[6] > UINT16_MAX || s.meta[7] > 1 || s.meta[8] > 1 ||
		s.reserved0 || s.reserved1) return PCSX_IO_FORMAT;
	for (unsigned i = 0; i < 2; i++) {
		if ((s.flags[i] & ~8u) || s.disabled[i] != !(mask & (1u << i)) ||
			((saved_exhausted & (1u << i)) && s.revisions[i] != UINT64_MAX)) return PCSX_IO_FORMAT;
		if (!(mask & (1u << i)))
			for (unsigned j = 0; j < MCD_SIZE; j++)
				if (p[sizeof(s) + i * MCD_SIZE + j]) return PCSX_IO_FORMAT;
	}
	p += sizeof(s) + 2 * MCD_SIZE;
	if (pcsx_backend_sio_state_check(p, pcsx_backend_sio_state_bytes(), mask)) return PCSX_IO_FORMAT;
	p += pcsx_backend_sio_state_bytes();
	return pcsx_backend_pad_state_check(p, pcsx_backend_pad_state_bytes()) ? PCSX_IO_FORMAT : PCSX_IO_OK;
}
int pcsx_pico_io_snapshot_context_check(const void *buffer, size_t bytes,
	const void *config, size_t config_bytes, const void *hw, size_t hw_bytes)
{
	PcsxNativeIoState s;
	PcsxConfig cfg;
	if (!config || config_bytes != sizeof(cfg) || config_bytes > (uintptr_t)-1 - (uintptr_t)config ||
		!hw || hw_bytes != 0x10000 || hw_bytes > (uintptr_t)-1 - (uintptr_t)hw)
		return PCSX_IO_ARGUMENT;
	int rc = pcsx_pico_io_snapshot_check(buffer, bytes);
	if (rc) return rc;
	memcpy(&s, buffer, sizeof(s)); memcpy(&cfg, config, sizeof(cfg));
	unsigned mask = s.meta[2];
	if (memcmp(cfg.Mcd1, mask & 1 ? tokens[0] : "none", mask & 1 ? 7 : 5) ||
		memcmp(cfg.Mcd2, mask & 2 ? tokens[1] : "none", mask & 2 ? 7 : 5) ||
		pcsx_backend_sio_state_hw_check((const uint8_t *)buffer + sizeof(s) + 2 * MCD_SIZE,
			pcsx_backend_sio_state_bytes(), hw, hw_bytes)) return PCSX_IO_FORMAT;
	return PCSX_IO_OK;
}
int pcsx_pico_io_snapshot_event_check(const void *buffer, size_t bytes,
	uint32_t pending, uint32_t sio_cycles)
{
	int rc = pcsx_pico_io_snapshot_check(buffer, bytes);
	if (rc) return rc;
	return pcsx_backend_sio_event_check(pending, sio_cycles) ? PCSX_IO_FORMAT : PCSX_IO_OK;
}
int pcsx_pico_io_snapshot_bound(const void *buffer, size_t bytes)
{
	PcsxNativeIoState s;
	if (state_blocked() || pcsx_pico_state_live()) return PCSX_IO_BUSY;
	if (!live || !ready() || !pcsx_pico_memory_bound()) return PCSX_IO_ARGUMENT;
	int rc = pcsx_pico_io_snapshot_check(buffer, bytes);
	if (rc) return rc;
	memcpy(&s, buffer, sizeof(s));
	return s.meta[2] == enabled ? PCSX_IO_OK : PCSX_IO_ARGUMENT;
}
int pcsx_pico_io_snapshot_reopen_check(const void *buffer, size_t bytes, struct pcsx_pico_io_binding *out)
{
	uintptr_t a = (uintptr_t)buffer, b = (uintptr_t)out; void *token = NULL;
	if (!out || sizeof(*out) > (uintptr_t)-1 - b || !buffer || bytes > (uintptr_t)-1 - a ||
		(a <= b ? b - a < bytes : a - b < sizeof(*out))) return PCSX_IO_ARGUMENT;
	int rc = pcsx_pico_io_snapshot_bound(buffer, bytes);
	if (rc) return rc;
	if (dirty || exhausted) return PCSX_IO_DIRTY;
	PcsxNativeIoState s; memcpy(&s, buffer, sizeof(s));
	for (unsigned i = 0; i < 2; i++) {
		if (revisions[i] == UINT64_MAX || s.revisions[i] == UINT64_MAX) return PCSX_IO_DIRTY;
		if ((enabled & (1u << i)) && memcmp(card(i), (const uint8_t *)buffer + sizeof(s) + i * MCD_SIZE, MCD_SIZE))
			return PCSX_IO_FORMAT;
	}
	if (pcsx_pico_state_begin(out, sizeof(*out), PCSX_STATE_WRITE, &token)) return PCSX_IO_ARGUMENT;
	if (pcsx_pico_state_abort(token)) return PCSX_IO_BUSY;
	struct pcsx_pico_io_binding plan = {{revisions[0], revisions[1]}};
	memcpy(out, &plan, sizeof(plan));
	return PCSX_IO_OK;
}
int pcsx_pico_io_snapshot_restore(const void *buffer, size_t bytes)
{
	PcsxNativeIoState s;
	const uint8_t *p = buffer;
	void *token = NULL;
	if (state_blocked() || pcsx_pico_state_live()) return PCSX_IO_BUSY;
	if (!live || !ready() || pcsx_pico_memory_state() != PCSX_MEMORY_OPEN || !p ||
		bytes != pcsx_pico_io_snapshot_bytes() || bytes > (uintptr_t)-1 - (uintptr_t)p)
		return PCSX_IO_ARGUMENT;
	if (pcsx_pico_state_begin((void *)buffer, bytes, PCSX_STATE_READ, &token)) return PCSX_IO_ARGUMENT;
	int rc = pcsx_pico_io_snapshot_check(buffer, bytes);
	if (pcsx_pico_state_abort(token)) return PCSX_IO_BUSY;
	if (rc) return rc;
	memcpy(&s, p, sizeof(s));
	p += sizeof(s) + 2 * MCD_SIZE;
	/* No mutation until the entire record, slot binding and live HW match. */
	if (s.meta[2] != enabled || memcmp(Config.Mcd1, enabled & 1 ? tokens[0] : "none", enabled & 1 ? 7 : 5) ||
		memcmp(Config.Mcd2, enabled & 2 ? tokens[1] : "none", enabled & 2 ? 7 : 5) ||
		pcsx_backend_sio_state_compatible(p, pcsx_backend_sio_state_bytes())) return PCSX_IO_ARGUMENT;
	state_busy = 1;
	rc = pcsx_backend_sio_state_restore(p, pcsx_backend_sio_state_bytes(), enabled);
	if (!rc) rc = pcsx_backend_pad_state_restore(p + pcsx_backend_sio_state_bytes(), pcsx_backend_pad_state_bytes());
	if (!rc) {
		memcpy(Mcd1Data, (const uint8_t *)buffer + sizeof(s), MCD_SIZE);
		memcpy(Mcd2Data, (const uint8_t *)buffer + sizeof(s) + MCD_SIZE, MCD_SIZE);
		memcpy(McdFlag, s.flags, sizeof(McdFlag)); memcpy(McdDisable, s.disabled, sizeof(McdDisable));
		buttons[0] = s.meta[5]; buttons[1] = s.meta[6]; connected[0] = s.meta[7]; connected[1] = s.meta[8];
		dirty = enabled; exhausted = 0;
		for (unsigned i = 0; i < 2; i++) {
			if (revisions[i] < s.revisions[i]) revisions[i] = s.revisions[i];
			if (enabled & (1u << i)) {
				if (revisions[i] == UINT64_MAX) exhausted |= 1u << i;
				else revisions[i]++;
			}
		}
	}
	state_busy = 0;
	return rc ? PCSX_IO_ENGINE : PCSX_IO_OK;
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
