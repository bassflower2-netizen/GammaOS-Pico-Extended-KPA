/* SPDX-License-Identifier: GPL-2.0-or-later; production state transport tests. */
#include "pcsx_state.h"
#include "pcsx_memory.h"
#include "pcsx_runtime.h"
#include "r3000a.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

static void frame(void *ctx, unsigned count, unsigned cycle)
{
	uint8_t *bytes = ctx; void *token = NULL;
	(void)count; (void)cycle;
	assert(pcsx_pico_state_begin(bytes, 32, PCSX_STATE_WRITE, &token) == PCSX_STATE_BUSY && !token);
}
void pcsx_probe_state_test(void)
{
	uint8_t guarded[96], output[16], source[16];
	uint8_t *bytes = guarded + 16;
	void *token = (void *)1, *other = NULL;
	size_t count = 0xabcdefu;
	memset(guarded, 0xcc, sizeof(guarded)); memset(source, 0x5a, sizeof(source));
	assert(!SaveFuncs.open("not-a-file", "wb"));
	assert(pcsx_pico_state_begin(NULL, 64, PCSX_STATE_WRITE, &token) == PCSX_STATE_ARGUMENT && token == (void *)1);
	assert(pcsx_pico_state_begin(bytes, PCSX_STATE_MAX_BYTES + 1u, PCSX_STATE_WRITE, &token) == PCSX_STATE_ARGUMENT);
	assert(pcsx_pico_state_begin((void *)((uintptr_t)-32), 64, PCSX_STATE_WRITE, &token) == PCSX_STATE_ARGUMENT);
	assert(pcsx_pico_state_begin(psxRegs.ptrs.psxM, 64, PCSX_STATE_WRITE, &token) == PCSX_STATE_ARGUMENT);
	assert(pcsx_pico_state_begin(bytes, 64, 2, &token) == PCSX_STATE_ARGUMENT);
	assert(pcsx_pico_state_begin(bytes, 64, PCSX_STATE_WRITE, (void **)bytes) == PCSX_STATE_ARGUMENT);
	assert(!pcsx_pico_state_begin(bytes, 64, PCSX_STATE_WRITE, &token));
	assert(pcsx_pico_memory_close() == PCSX_MEMORY_BUSY);
	assert(pcsx_pico_state_begin(bytes, 64, PCSX_STATE_WRITE, &other) == PCSX_STATE_BUSY && !other);
	assert(SaveFuncs.write(token, source, 16) == 16 && SaveFuncs.seek(token, -8, 1) == 8);
	assert(SaveFuncs.write(token, "ABCD", 4) == 4 && SaveFuncs.seek(token, 0, 2) == 16);
	assert(!pcsx_pico_state_finish(token, &count) && count == 16);
	assert(!memcmp(bytes, source, 8) && !memcmp(bytes + 8, "ABCD", 4) && !memcmp(bytes + 12, source + 12, 4));
	void *old_token = token;
	assert(pcsx_pico_state_begin(bytes, 64, PCSX_STATE_WRITE, old_token) == PCSX_STATE_ARGUMENT);
	assert(!pcsx_pico_state_begin(bytes, count, PCSX_STATE_READ, &token));
	memset(output, 0xcc, sizeof(output));
	assert(SaveFuncs.read((void *)1, output, 16) == 0 && output[0] == 0xcc);
	assert(SaveFuncs.read(token, output, 16) == 16 && !memcmp(output, bytes, 16));
	assert(!pcsx_pico_state_finish(token, &count) && count == 16);
	assert(SaveFuncs.read(token, output, 1) == 0 && pcsx_pico_state_abort(token) == PCSX_STATE_ARGUMENT);
	/* Complete transfers only: failure cannot partially fill the destination. */
	assert(!pcsx_pico_state_begin(bytes, 4, PCSX_STATE_READ, &token));
	memset(output, 0xee, sizeof(output));
	assert(SaveFuncs.read(token, output, 5) == 0 && output[0] == 0xee && output[4] == 0xee);
	assert(SaveFuncs.read(token, output, 4) == 0); count = 123;
	assert(pcsx_pico_state_finish(token, &count) == PCSX_STATE_BOUNDS && count == 123);
	assert(!pcsx_pico_state_begin(bytes, 4, PCSX_STATE_WRITE, &token));
	uint8_t saved[4]; memcpy(saved, bytes, 4);
	assert(!SaveFuncs.write(token, source, 5) && !memcmp(saved, bytes, 4));
	assert(pcsx_pico_state_finish(token, &count) == PCSX_STATE_BOUNDS && count == 123);
	assert(!pcsx_pico_state_begin(bytes, 4, PCSX_STATE_READ, &token));
	assert(SaveFuncs.read(token, output, 3) == 3);
	assert(pcsx_pico_state_finish(token, &count) == PCSX_STATE_TRAILING && count == 123);
	assert(!pcsx_pico_state_begin(bytes, 16, PCSX_STATE_WRITE, &token));
	assert(!SaveFuncs.read(token, output, 1));
	assert(pcsx_pico_state_finish(token, &count) == PCSX_STATE_ARGUMENT);
	assert(!pcsx_pico_state_begin(bytes, 16, PCSX_STATE_WRITE, &token));
	assert(!SaveFuncs.write(token, bytes, 1));
	assert(pcsx_pico_state_finish(token, &count) == PCSX_STATE_ARGUMENT);
	assert(!pcsx_pico_state_begin(bytes, 16, PCSX_STATE_WRITE, &token));
	assert(SaveFuncs.seek(token, LONG_MIN, 1) == -1);
	assert(pcsx_pico_state_finish(token, &count) == PCSX_STATE_BOUNDS);
	assert(!pcsx_pico_state_begin(bytes, 16, PCSX_STATE_WRITE, &token));
	assert(SaveFuncs.seek(token, 1, 0) == -1); /* no uninitialized holes */
	assert(!pcsx_pico_state_abort(token));
	assert(!pcsx_pico_state_begin(bytes, 16, PCSX_STATE_WRITE, &token));
	assert(pcsx_pico_state_finish(token, (size_t *)bytes) == PCSX_STATE_ARGUMENT && pcsx_pico_state_live());
	SaveFuncs.close(token); assert(!pcsx_pico_state_live());
	for (unsigned i = 0; i < 16; i++) assert(guarded[i] == 0xcc && guarded[95 - i] == 0xcc);
	assert(!pcsx_pico_runtime_open(frame, NULL, bytes));
	EmuUpdate(); assert(!pcsx_pico_runtime_error() && !pcsx_pico_state_live());
	assert(!pcsx_pico_runtime_close());
	puts("PCSX production SaveFuncs bounds/seek/backpatch, no partial transfers, sticky errors, CPU lease and callback admission passed");
}
