/* SPDX-License-Identifier: GPL-2.0-or-later
 * Original MIPS serial program and original card contents; no game/BIOS data. */
#include "pcsx_io.h"
#include "pcsx_exe.h"
#include "pcsx_bios.h"
#include "pcsx_gpu.h"
#include "pcsx_spu.h"
#include "pcsx_timing.h"
#include "pcsx_state.h"
#include "io_state_layout.h"
#include "sio_state_layout.h"
#include "pad_state_layout.h"
#include "probe_services.h"
#include "../../emu/ps1/ps1_cards.h"
#include "../../emu/gba/fat_wr.h"
#include "sio.h"
#include "psxevents.h"
#include "psxinterpreter.h"
#include "psxhw.h"
#include "psxcounters.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void put32(uint8_t *p, u32 v)
{ p[0] = (u8)v; p[1] = (u8)(v >> 8); p[2] = (u8)(v >> 16); p[3] = (u8)(v >> 24); }
static void emit(uint8_t *data, unsigned *n, u32 op)
{ assert(*n < 2048); put32(data + PS1_EXE_HEADER_BYTES + (*n)++ * 4, op); }

static void serial_program(fat_vol *vol, fat_file *file, unsigned slot, const uint8_t *tx, unsigned count)
{
	uint8_t data[PS1_EXE_HEADER_BYTES + 8192] = {0};
	unsigned n = 0;
	assert(count <= 140 && slot < 2);
	memcpy(data, "PS-X EXE", 8); put32(data + 0x10, 0x80010000u);
	put32(data + 0x18, 0x80010000u); put32(data + 0x1c, 8192);
	emit(data, &n, 0x3c081f80u); /* t0 = MMIO base */
	emit(data, &n, 0x3c108001u); emit(data, &n, 0x36108000u); /* s0 = results at 0x18000 */
	emit(data, &n, 0xa500104au); /* deselect cancels the last transaction */
	emit(data, &n, 0x34091003u | (slot << 13)); emit(data, &n, 0xa509104au); /* select, ACK IRQ */
	for (unsigned i = 0; i < count; i++) {
		emit(data, &n, 0x34090000u | tx[i]); emit(data, &n, 0xa1091040u); /* sb TX */
		emit(data, &n, 0x340a0190u); /* 400 iterations: cross real SIO IRQ deadline */
		emit(data, &n, 0x254affffu); emit(data, &n, 0x1540fffeu); emit(data, &n, 0);
		emit(data, &n, 0x910b1040u); emit(data, &n, 0); /* lbu RX, load delay */
		emit(data, &n, 0xa20b0000u | i);
	}
	emit(data, &n, 0x3411beefu); emit(data, &n, 0x1000ffffu); emit(data, &n, 0);
	assert(!fat_wr_put(vol, "/roms/ps1", "SERIAL.EXE", data, sizeof(data)));
	assert(!fat_open(vol, "/roms/ps1/SERIAL.EXE", file));
}
static void run(fat_vol *vol, unsigned slot, const uint8_t *tx, unsigned count)
{
	fat_file file;
	serial_program(vol, &file, slot, tx, count);
	memset(psxRegs.ptrs.psxM + 0x18000, 0xee, 256);
	assert(!pcsx_pico_load_exe(&file)); psxRegs.GPR.r[17] = 0;
	for (unsigned i = 0; i < 100000 && psxRegs.GPR.r[17] != 0xbeef; i++)
		psxInt.ExecuteBlock(&psxRegs, EXEC_CALLER_OTHER);
	assert(psxRegs.GPR.r[17] == 0xbeef);
	assert(psxHu32(0x1070) & 0x80); /* actual scheduled SIO interrupt */
}
static void write_card(fat_vol *vol, unsigned slot, unsigned sector, const uint8_t *data, int corrupt)
{
	uint8_t tx[138] = {0x81, 0x57, 0, 0};
	tx[4] = sector >> 8; tx[5] = sector;
	memcpy(tx + 6, data, 128); tx[134] = tx[4] ^ tx[5];
	for (unsigned i = 0; i < 128; i++) tx[134] ^= data[i];
	tx[134] ^= !!corrupt;
	run(vol, slot, tx, sizeof(tx));
	assert(psxMu8(0x18089) == (corrupt ? 0x4e : 0x47));
}
static void read_card(fat_vol *vol, unsigned slot, unsigned sector, const uint8_t *expected)
{
	uint8_t tx[140] = {0x81, 0x52, 0, 0};
	uint8_t checksum = (uint8_t)(sector >> 8) ^ (uint8_t)sector;
	tx[4] = sector >> 8; tx[5] = sector;
	run(vol, slot, tx, sizeof(tx));
	assert(psxMu8(0x18006) == 0x5c && psxMu8(0x18007) == 0x5d);
	assert(!memcmp(psxRegs.ptrs.psxM + 0x1800a, expected, 128));
	for (unsigned i = 0; i < 128; i++) checksum ^= expected[i];
	assert(psxMu8(0x1808a) == checksum && psxMu8(0x1808b) == 0x47);
}
static void audio(void *ctx, const int16_t *samples, unsigned frames)
{
	(void)ctx; (void)samples; (void)frames; assert(pcsx_pico_io_close(1) == PCSX_IO_BUSY);
	assert(pcsx_pico_io_capture(NULL) == PCSX_IO_BUSY);
	assert(pcsx_pico_io_snapshot_restore(NULL, 0) == PCSX_IO_BUSY);
}
static void video(void *ctx, const struct pcsx_pico_frame *frame)
{
	(void)ctx; (void)frame; assert(pcsx_pico_pad_set(0, 0, 1) == PCSX_IO_BUSY);
	assert(pcsx_pico_io_capture(NULL) == PCSX_IO_BUSY);
	assert(pcsx_pico_io_snapshot_restore(NULL, 0) == PCSX_IO_BUSY);
}
struct short_read {
	fat_read_fn rd;
	void *ctx;
	uintptr_t lo;
	unsigned hits;
};
static unsigned short_card_read(void *ctx, uint32_t lba, uint32_t count, void *dst)
{
	struct short_read *f = ctx;
	uintptr_t p = (uintptr_t)dst;
	if (p >= f->lo && p - f->lo < PCSX_CARD_BYTES) { f->hits++; return 0; }
	return f->rd(f->ctx, lba, count, dst);
}

static void capture_io(uint8_t *record, size_t bytes)
{
	void *token = NULL;
	size_t used = 0;
	assert(!pcsx_pico_state_begin(record, bytes, PCSX_STATE_WRITE, &token));
	assert(!pcsx_pico_io_capture(token));
	assert(!pcsx_pico_state_finish(token, &used) && used == bytes);
	assert(!pcsx_pico_io_snapshot_check(record, bytes));
}
static void serial_select(unsigned slot)
{
	psxMemWrite16(&psxRegs, 0x1f80104a, 0);
	psxMemWrite16(&psxRegs, 0x1f80104a, 0x1003 | (slot << 13));
	psxHwWriteIstat(~0x80u);
}
static void serial_send(uint8_t value)
{
	u16 ctrl = psxHu16(0x104a);
	psxMemWrite16(&psxRegs, 0x1f80104a, ctrl | 0x10); /* acknowledge old IRQ */
	psxHwWriteIstat(~0x80u);
	psxMemWrite8(&psxRegs, 0x1f801040, value);
}
static uint8_t serial_receive(void)
{
	if (psxRegs.interrupt & (1u << PSXINT_SIO)) {
		psxRegs.cycle = psxRegs.event_cycles[PSXINT_SIO];
		gen_interupt(&psxRegs.CP0); /* actual controller IRQ, not a test provider */
		assert(psxHu32(0x1070) & 0x80);
	}
	return psxMemRead8(&psxRegs, 0x1f801040);
}
static uint8_t serial_exchange(uint8_t value) { serial_send(value); return serial_receive(); }
static void clean_cards(fat_vol *vol, uint8_t *image)
{
	for (unsigned i = 0; i < 2; i++) {
		uint64_t revision;
		assert(!pcsx_pico_card_copy(i, image, PCSX_CARD_BYTES, &revision));
		assert(!ps1_card_sd_write(vol, i, image, PCSX_CARD_BYTES));
		assert(!pcsx_pico_card_ack(i, revision));
	}
	assert(!pcsx_pico_card_dirty());
}
static void reject_io(const uint8_t *bad, size_t bytes, int expected, uint8_t *before, uint8_t *after)
{
	size_t n = pcsx_pico_io_snapshot_bytes();
	capture_io(before, n);
	psxRegisters cpu = psxRegs;
	uint8_t hw[16]; memcpy(hw, psxRegs.ptrs.psxH + 0x1040, sizeof(hw));
	assert(pcsx_pico_io_snapshot_restore(bad, bytes) == expected);
	capture_io(after, n);
	assert(!memcmp(before, after, n) && !memcmp(&cpu, &psxRegs, sizeof(cpu)));
	assert(!memcmp(hw, psxRegs.ptrs.psxH + 0x1040, sizeof(hw)));
}
static void snapshot_io_test(fat_vol *vol, uint8_t *image)
{
	size_t n = pcsx_pico_io_snapshot_bytes(), sio_at = sizeof(PcsxNativeIoState) + 2 * PCSX_CARD_BYTES;
	size_t pad_at = sio_at + sizeof(PcsxNativeSioState);
	uint8_t *raw = malloc(n + 2), *record = raw + 1, *check = malloc(n), *before = malloc(n), *after = malloc(n);
	uint8_t *hw = malloc(0x10000);
	assert(raw && check && before && after && hw);
	assert(n == pad_at + sizeof(PcsxNativePadState));
	raw[0] = raw[n + 1] = 0xcc;
	/* Both ports pause after the low button byte is transmitted, before its
	 * real IRQ/read. Changing the other poll destroys the shared reqPos. */
	for (unsigned slot = 0; slot < 2; slot++) {
		uint16_t pressed = slot ? 0x2020 : 0x4018;
		assert(!pcsx_pico_pad_set(slot, pressed, 1));
		serial_select(slot);
		assert(serial_exchange(1) == 0xff && serial_exchange(0x42) == 0x41);
		assert(serial_exchange(0) == 0x5a);
		serial_send(0);
		assert(psxRegs.interrupt & (1u << PSXINT_SIO));
		capture_io(record, n);
		PcsxNativePadState p; memcpy(&p, record + pad_at, sizeof(p));
		assert(p.req_pos == 3 && p.pads[slot].controllerType == PSE_PAD_TYPE_STANDARD);
		psxRegisters cpu = psxRegs; memcpy(hw, psxRegs.ptrs.psxH, 0x10000);
		uint8_t lo = serial_receive(), hi = serial_exchange(0);
		assert(lo == (uint8_t)~pressed && hi == (uint8_t)(~pressed >> 8));
		assert(!pcsx_pico_pad_set(slot, 0xffff, 0));
		serial_select(slot ^ 1);
		(void)serial_exchange(1); (void)serial_exchange(0x42);
		psxRegs = cpu; memcpy(psxRegs.ptrs.psxH, hw, 0x10000);
		assert(!pcsx_pico_io_snapshot_restore(record, n));
		assert(!memcmp(&cpu, &psxRegs, sizeof(cpu)) && !memcmp(hw, psxRegs.ptrs.psxH, 0x10000));
		capture_io(check, n);
		assert(!memcmp(record + sizeof(PcsxNativeIoState), check + sizeof(PcsxNativeIoState),
			n - sizeof(PcsxNativeIoState)));
		assert(serial_receive() == lo && serial_exchange(0) == hi);
		serial_select(slot);
		(void)serial_exchange(1); assert(serial_exchange(0x42) == 0x41); /* input also restored */
		assert(serial_exchange(0) == 0x5a && serial_exchange(0) == lo && serial_exchange(0) == hi);
	}
	for (unsigned slot = 0; slot < 2; slot++) for (unsigned corrupt = 0; corrupt < 2; corrupt++) {
		uint8_t tx[138] = {0x81, 0x57, 0, 0}, gold[68], changed[128], expected[128];
		uint64_t old_revision, stale_revision, restored_revision, end_revision;
		unsigned sector = 100 + slot;
		tx[4] = sector >> 8; tx[5] = sector; tx[134] = tx[4] ^ tx[5];
		for (unsigned i = 0; i < 128; i++) { tx[6 + i] = i * 19u + slot; tx[134] ^= tx[6 + i]; changed[i] = i ^ 0x65; }
		tx[134] ^= corrupt;
		clean_cards(vol, image);
		assert(!pcsx_pico_card_copy(slot, image, PCSX_CARD_BYTES, &old_revision));
		serial_select(slot);
		for (unsigned i = 0; i < 70; i++) (void)serial_exchange(tx[i]);
		serial_send(tx[70]); /* partial card data, pending IRQ, no card commit */
		capture_io(record, n);
		psxRegisters cpu = psxRegs; memcpy(hw, psxRegs.ptrs.psxH, 0x10000);
		gold[0] = serial_receive();
		for (unsigned i = 71; i < 138; i++) gold[i - 70] = serial_exchange(tx[i]);
		memcpy(expected, (slot ? Mcd2Data : Mcd1Data) + sector * 128, 128);
		assert(gold[67] == (corrupt ? 0x4e : 0x47));
		write_card(vol, slot, sector, changed, 0); /* genuine new revision after save */
		assert(!pcsx_pico_card_copy(slot, image, PCSX_CARD_BYTES, &stale_revision));
		assert(stale_revision > old_revision);
		psxRegs = cpu; memcpy(psxRegs.ptrs.psxH, hw, 0x10000);
		assert(!pcsx_pico_io_snapshot_restore(record, n));
		assert(!memcmp(&cpu, &psxRegs, sizeof(cpu)) && !memcmp(hw, psxRegs.ptrs.psxH, 0x10000));
		capture_io(check, n);
		assert(!memcmp(record + sizeof(PcsxNativeIoState), check + sizeof(PcsxNativeIoState),
			n - sizeof(PcsxNativeIoState)));
		assert(pcsx_pico_card_dirty() == 3); /* even a clean saved card needs persistence */
		assert(pcsx_pico_card_ack(slot, old_revision) == PCSX_IO_DIRTY);
		assert(pcsx_pico_card_ack(slot, stale_revision) == PCSX_IO_DIRTY);
		assert(!pcsx_pico_card_copy(slot, image, PCSX_CARD_BYTES, &restored_revision));
		assert(restored_revision > stale_revision && serial_receive() == gold[0]);
		for (unsigned i = 71; i < 138; i++) assert(serial_exchange(tx[i]) == gold[i - 70]);
		assert(!memcmp(expected, (slot ? Mcd2Data : Mcd1Data) + sector * 128, 128));
		assert(!pcsx_pico_card_copy(slot, image, PCSX_CARD_BYTES, &end_revision));
		assert(end_revision == restored_revision + !corrupt);
		if (!corrupt) assert(pcsx_pico_card_ack(slot, restored_revision) == PCSX_IO_DIRTY);
	}
	for (unsigned slot = 0; slot < 2; slot++) {
		uint8_t tx[140] = {0x81, 0x52, 0, 0}, gold[120];
		tx[5] = 100 + slot;
		serial_select(slot);
		for (unsigned i = 0; i < 20; i++) (void)serial_exchange(tx[i]);
		serial_send(tx[20]);
		capture_io(record, n);
		psxRegisters cpu = psxRegs; memcpy(hw, psxRegs.ptrs.psxH, 0x10000);
		gold[0] = serial_receive();
		for (unsigned i = 21; i < 140; i++) gold[i - 20] = serial_exchange(tx[i]);
		serial_select(slot ^ 1);
		(void)serial_exchange(1); (void)serial_exchange(0x42);
		psxRegs = cpu; memcpy(psxRegs.ptrs.psxH, hw, 0x10000);
		assert(!pcsx_pico_io_snapshot_restore(record, n));
		assert(serial_receive() == gold[0]);
		for (unsigned i = 21; i < 140; i++) assert(serial_exchange(tx[i]) == gold[i - 20]);
		/* Read past the final byte before consuming it: this used to advance
		 * an unbounded mcdst=5 cursor into memory beyond buf[256]. */
		serial_select(slot);
		for (unsigned i = 0; i < 7; i++) (void)serial_exchange(tx[i]);
		for (unsigned i = 0; i < 600; i++) psxMemWrite8(&psxRegs, 0x1f801040, 0);
		capture_io(check, n);
	}
	/* The native 32-frame replug delay is continuation, not a reason to run
	 * padChanged during load. A later successful poll must not erase it. */
	serial_select(0); assert(!pcsx_pico_pad_set(0, 0x4018, 1));
	padChanged();
	unsigned saved_frame = frame_counter;
	capture_io(record, n);
	psxRegisters replug_cpu = psxRegs; memcpy(hw, psxRegs.ptrs.psxH, 0x10000);
	frame_counter += 40;
	(void)serial_exchange(1); assert(serial_exchange(0x42) == 0xff); /* consumes delay boundary */
	serial_select(0); (void)serial_exchange(1); assert(serial_exchange(0x42) == 0x41);
	frame_counter = saved_frame; psxRegs = replug_cpu; memcpy(psxRegs.ptrs.psxH, hw, 0x10000);
	assert(!pcsx_pico_io_snapshot_restore(record, n));
	capture_io(check, n); assert(!memcmp(record + pad_at, check + pad_at, n - pad_at));
	(void)serial_exchange(1); assert(serial_exchange(0x42) == 0xff);
	/* Return the real pad to a clean cold protocol for subsequent tests. */
	padReset();
	serial_select(0);
	capture_io(record, n);
	/* Every rejected load preserves a different current input/card/protocol. */
	assert(!pcsx_pico_pad_set(0, 0xeeee, 1)); (void)serial_exchange(1);
	memcpy(hw, psxRegs.ptrs.psxH, 0x10000);
	reject_io(record, n, PCSX_IO_ARGUMENT, before, after); /* SIO HW mismatch */
	serial_select(0);
	const struct { size_t offset; uint32_t value; } invalid[] = {
		{0, 0}, {4, 0}, {8, 4}, {12, 4}, {16, 1}, {20, 0x10000}, {28, 2}, {36, 1}, {60, 1},
		{sio_at, 0}, {sio_at + offsetof(PcsxNativeSioState, bufcount), 256},
		{sio_at + offsetof(PcsxNativeSioState, parp), 255},
		{sio_at + offsetof(PcsxNativeSioState, mcdst), 6},
		{sio_at + offsetof(PcsxNativeSioState, rdwr), 3},
		{sio_at + offsetof(PcsxNativeSioState, padst), 3},
		{pad_at, 0}, {pad_at + 4, 257},
		{pad_at + offsetof(PcsxNativePadState, pads) + offsetof(PadDataS, portMultitap), 1},
		{pad_at + offsetof(PcsxNativePadState, pads) + offsetof(PadDataS, requestPadIndex), 8}
	};
	for (unsigned i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++) {
		memcpy(check, record, n); memcpy(check + invalid[i].offset, &invalid[i].value, 4);
		assert(pcsx_pico_io_snapshot_check(check, n) == PCSX_IO_FORMAT);
		reject_io(check, n, PCSX_IO_FORMAT, before, after);
	}
	const size_t bad_byte[] = {56, 58, sio_at + offsetof(PcsxNativeSioState, stat),
		sio_at + offsetof(PcsxNativeSioState, mode) + 1,
		pad_at + 12 + offsetof(PadDataS, controllerType),
		pad_at + 12 + offsetof(PadDataS, respSize),
		pad_at + 12 + offsetof(PadDataS, reserved1)};
	for (unsigned i = 0; i < sizeof(bad_byte) / sizeof(bad_byte[0]); i++) {
		memcpy(check, record, n); check[bad_byte[i]] = 0x80;
		reject_io(check, n, PCSX_IO_FORMAT, before, after);
	}
	reject_io(record, n - 1, PCSX_IO_ARGUMENT, before, after);
	void *token = NULL; size_t used = 123;
	assert(pcsx_pico_state_begin(Mcd1Data, MCD_SIZE, PCSX_STATE_WRITE, &token) == PCSX_STATE_ARGUMENT);
	assert(pcsx_pico_state_begin(McdFlag, 2, PCSX_STATE_WRITE, &token) == PCSX_STATE_ARGUMENT);
	assert(pcsx_pico_io_snapshot_restore(Mcd1Data, n) == PCSX_IO_ARGUMENT);
	assert(pcsx_pico_io_snapshot_restore(psxRegs.ptrs.psxM, n) == PCSX_IO_ARGUMENT);
	assert(pcsx_pico_io_snapshot_restore(&Config, n) == PCSX_IO_ARGUMENT);
	assert(!pcsx_pico_state_begin(check, 8, PCSX_STATE_WRITE, &token));
	assert(pcsx_pico_state_scratch(Mcd2Data, MCD_SIZE) == PCSX_STATE_ARGUMENT);
	assert(pcsx_pico_io_snapshot_restore(record, n) == PCSX_IO_BUSY);
	assert(pcsx_pico_io_capture(token) == PCSX_IO_ENGINE);
	assert(pcsx_pico_state_finish(token, &used) == PCSX_STATE_BOUNDS && used == 123);
	assert(!pcsx_pico_state_begin(check, n, PCSX_STATE_READ, &token));
	assert(pcsx_pico_io_capture(token) == PCSX_IO_ENGINE);
	assert(pcsx_pico_state_finish(token, &used) == PCSX_STATE_ARGUMENT);
	psxRegs.cpuInRecursion = 1;
	assert(pcsx_pico_io_capture(NULL) == PCSX_IO_BUSY);
	assert(pcsx_pico_io_snapshot_restore(record, n) == PCSX_IO_BUSY);
	psxRegs.cpuInRecursion = 0;
	/* UINT64_MAX is a valid final revision; exhausted requires that exact
	 * value. Pure inspection does not poison future live card sessions. */
	PcsxNativeIoState header; memcpy(&header, record, sizeof(header));
	header.revisions[0] = UINT64_MAX; header.meta[3] |= 1; header.meta[4] |= 1;
	memcpy(check, record, n); memcpy(check, &header, sizeof(header));
	assert(!pcsx_pico_io_snapshot_check(check, n));
	header.revisions[0]--; memcpy(check, &header, sizeof(header));
	assert(pcsx_pico_io_snapshot_check(check, n) == PCSX_IO_FORMAT);
	/* Disabled card slots have canonical zero payload and never accept a
	 * pending card transaction. Other slot masks reject before mutation. */
	memcpy(check, record, n); memcpy(&header, record, sizeof(header));
	header.meta[2] = 1; header.meta[3] &= 1; header.meta[4] &= 1; header.disabled[1] = 1;
	memcpy(check, &header, sizeof(header));
	memset(check + sizeof(header) + PCSX_CARD_BYTES, 0, PCSX_CARD_BYTES);
	assert(!pcsx_pico_io_snapshot_check(check, n));
	reject_io(check, n, PCSX_IO_ARGUMENT, before, after);
	check[sizeof(header) + PCSX_CARD_BYTES] = 1;
	assert(pcsx_pico_io_snapshot_check(check, n) == PCSX_IO_FORMAT);
	/* Excess card clocks abort without indexing past the serial buffer or
	 * committing data. Extra pad clocks likewise terminate a pending poll. */
	serial_select(0);
	(void)serial_exchange(0x81); (void)serial_exchange(0x52);
	for (unsigned i = 0; i < 600; i++) psxMemWrite8(&psxRegs, 0x1f801040, 0);
	capture_io(check, n);
	serial_select(0); (void)serial_exchange(1);
	for (unsigned i = 0; i < 600; i++) psxMemWrite8(&psxRegs, 0x1f801040, 0x42);
	capture_io(check, n);
	assert(raw[0] == 0xcc && raw[n + 1] == 0xcc);
	clean_cards(vol, image);
	free(hw); free(raw); free(check); free(before); free(after);
	printf("PCSX typed SIO/pad/card partial-transfer/IRQ replay and monotonic dirty revisions passed: bytes=%zu\n", n);
}

void pcsx_probe_io_test(fat_vol *vol)
{
	const uint8_t poll[] = {1, 0x42, 0, 0, 0};
	uint8_t pattern[128], other[128], bad[128], *images[2];
	uint64_t revision, stale;
	size_t sound_bytes = pcsx_pico_spu_bytes(), gpu_bytes = pcsx_pico_gpu_bytes();
	uint8_t *sraw = malloc(sound_bytes + 32), *graw = malloc(gpu_bytes + 128);
	void *sound = (void *)(((uintptr_t)sraw + 31u) & ~(uintptr_t)15u);
	void *graphics = (void *)(((uintptr_t)graw + 127u) & ~(uintptr_t)63u);
	fat_file file;
	fat_write_fn writer = vol->wr;
	images[0] = malloc(PCSX_CARD_BYTES); images[1] = malloc(PCSX_CARD_BYTES);
	assert(sraw && graw && images[0] && images[1]);
	for (unsigned i = 0; i < 128; i++) { pattern[i] = (uint8_t)(i * 13 + 7); other[i] = ~pattern[i]; bad[i] = pattern[i] ^ 0x5a; }
	serial_program(vol, &file, 0, poll, sizeof(poll));
	assert(!pcsx_pico_boot_exe(&file, 0, 0));
	assert(pcsx_pico_io_open(NULL, NULL, PCSX_CARD_BYTES - 1, 3) == PCSX_IO_ARGUMENT);
	assert(pcsx_pico_io_open(NULL, NULL, PCSX_CARD_BYTES, 4) == PCSX_IO_ARGUMENT);
	assert(!pcsx_pico_io_live() && !pcsx_pico_card_dirty());
	assert(!pcsx_pico_io_open(NULL, NULL, PCSX_CARD_BYTES, 3));
	assert(pcsx_pico_card_dirty() == 3 && Mcd1Data[0] == 'M' && Mcd1Data[1] == 'C');
	assert(pcsx_pico_io_open(NULL, NULL, PCSX_CARD_BYTES, 3) == PCSX_IO_BUSY);
	assert(pcsx_pico_io_close(0) == PCSX_IO_DIRTY);
	assert(pcsx_pico_boot_exe(&file, 0, 0) == PS1_EXE_ARGUMENT);
	assert(pcsx_pico_timing_reset(0, 0) < 0);
	assert(pcsx_pico_bios_prepare(sound, sound_bytes, 0, 0) == PCSX_BIOS_BUSY);
	assert(!pcsx_pico_spu_open(sound, sound_bytes, audio, NULL));
	assert(!pcsx_pico_gpu_open(graphics, gpu_bytes, video, NULL));
	pcsx_probe_allow_frames(1);
	assert(pcsx_pico_pad_set(2, 0, 1) == PCSX_IO_ARGUMENT);
	assert(!pcsx_pico_pad_set(0, 0x4018, 1)); assert(!pcsx_pico_pad_set(1, 0x2020, 1));
	run(vol, 0, poll, sizeof(poll));
	assert(psxMu8(0x18000) == 0xff && psxMu8(0x18001) == 0x41 && psxMu8(0x18002) == 0x5a);
	assert(psxMu8(0x18003) == 0xe7 && psxMu8(0x18004) == 0xbf);
	run(vol, 1, poll, sizeof(poll)); assert(psxMu8(0x18003) == 0xdf && psxMu8(0x18004) == 0xdf);
	assert(!pcsx_pico_pad_set(1, 0, 0)); run(vol, 1, poll, sizeof(poll)); assert(psxMu8(0x18001) == 0xff);
	assert(!pcsx_pico_card_copy(0, images[0], PCSX_CARD_BYTES, &stale));
	write_card(vol, 0, 1023, pattern, 0); read_card(vol, 0, 1023, pattern);
	assert(pcsx_pico_card_ack(0, stale) == PCSX_IO_DIRTY);
	assert(!pcsx_pico_card_copy(0, images[0], PCSX_CARD_BYTES, &revision));
	write_card(vol, 0, 1023, bad, 1); read_card(vol, 0, 1023, pattern);
	assert(!pcsx_pico_card_ack(0, revision)); /* bad checksum did not create a revision */
	assert(pcsx_pico_card_dirty() == 2);
	const uint8_t invalid[] = {0x81, 0x52, 0, 0, 4, 0, 0};
	run(vol, 0, invalid, sizeof(invalid)); assert(psxMu8(0x18005) == 0xff && psxMu8(0x18006) == 0xff);
	assert(!memcmp(Mcd1Data + 1023 * 128, pattern, 128));
	write_card(vol, 1, 1, other, 0); read_card(vol, 1, 1, other);
	for (unsigned slot = 0; slot < 2; slot++) {
		assert(!pcsx_pico_card_copy(slot, images[slot], PCSX_CARD_BYTES, &revision));
		unsigned old_dirty = pcsx_pico_card_dirty();
		fat_set_writer(vol, NULL);
		assert(ps1_card_sd_write(vol, slot, images[slot], PCSX_CARD_BYTES) == PS1_CARD_IO);
		assert(pcsx_pico_card_dirty() == old_dirty);
		fat_set_writer(vol, writer);
		assert(!ps1_card_sd_write(vol, slot, images[slot], PCSX_CARD_BYTES));
		assert(!pcsx_pico_card_ack(slot, revision));
		memset(images[slot], 0xcc, PCSX_CARD_BYTES);
		assert(!ps1_card_sd_read(vol, slot, images[slot], PCSX_CARD_BYTES));
		assert(!memcmp(images[slot], slot ? Mcd2Data : Mcd1Data, PCSX_CARD_BYTES));
	}
	assert(!pcsx_pico_card_dirty());
	{
		fat_vol broken = *vol;
		struct short_read failure = {vol->rd, vol->ctx, (uintptr_t)images[0], 0};
		broken.rd = short_card_read; broken.ctx = &failure;
		assert(ps1_card_sd_read(&broken, 0, images[0], PCSX_CARD_BYTES) == PS1_CARD_IO);
		assert(failure.hits);
		for (unsigned i = 0; i < PCSX_CARD_BYTES; i++) assert(!images[0][i]);
	}
	/* Bad card size rejects before replacing RAM or formatting anything. */
	assert(!fat_wr_put(vol, "/saves/ps1", "CARD1.MCD", pattern, 128));
	memset(images[0], 0xcc, PCSX_CARD_BYTES);
	assert(ps1_card_sd_read(vol, 0, images[0], PCSX_CARD_BYTES) == PS1_CARD_FORMAT);
	for (unsigned i = 0; i < PCSX_CARD_BYTES; i++) assert(images[0][i] == 0xcc);
	assert(!pcsx_pico_card_copy(0, images[0], PCSX_CARD_BYTES, &revision));
	assert(!ps1_card_sd_write(vol, 0, images[0], PCSX_CARD_BYTES));
	snapshot_io_test(vol, images[0]);
	/* Reload both current images for the existing close/reopen persistence test. */
	for (unsigned i = 0; i < 2; i++) assert(!pcsx_pico_card_copy(i, images[i], PCSX_CARD_BYTES, &revision));
	psxMemWrite16(&psxRegs, 0x1f80104a, 0); psxMemWrite16(&psxRegs, 0x1f80104a, 0x1003);
	psxMemWrite8(&psxRegs, 0x1f801040, 1); /* close during a partial poll */
	assert(psxRegs.interrupt & (1u << PSXINT_SIO));
	psxHu32ref(0x1070) |= SWAPu32(0x90);
	psxHwWriteImask(0x80); psxRegs.CP0.n.Cause |= 0x400;
	assert(!pcsx_pico_io_close(0));
	assert(!(psxRegs.interrupt & (1u << PSXINT_SIO)) && (psxHu32(0x1070) & 0x90) == 0x10);
	assert(!(psxRegs.CP0.n.Cause & 0x400)); psxHwWriteImask(0);
	assert(!pcsx_pico_io_open(images[0], images[1], PCSX_CARD_BYTES, 3));
	assert(!pcsx_pico_card_dirty()); read_card(vol, 0, 1023, pattern); read_card(vol, 1, 1, other);
	run(vol, 0, poll, sizeof(poll)); assert(psxMu8(0x18001) == 0xff); /* no stuck input on reuse */
	assert(!pcsx_pico_io_close(0));
	assert(!pcsx_pico_gpu_close()); assert(!pcsx_pico_spu_close());
	printf("PCSX real MIPS SIO pads/IRQ and two raw FAT cards passed: checksum/bounds/revisions/reopen\n");
	free(images[0]); free(images[1]); free(sraw); free(graw);
}
