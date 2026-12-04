/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "pcsx_state.h"
#include "pcsx_memory.h"
#include "pcsx_runtime.h"
#include "pcsx_gpu.h"
#include "pcsx_spu.h"
#include "pcsx_bios.h"
#include "pcsx_io.h"
#include "pcsx_cd.h"
#include "pcsx_timing.h"
#include "pcsx_cpu.h"
#include "pcsx_snapshot.h"
#include "r3000a.h"
#include "psxinterpreter.h"
#include <string.h>

static struct {
	uint8_t *base;
	size_t capacity, position, used;
	unsigned mode;
	int live, error;
} stream;
int pcsx_pico_state_live(void) { return stream.live; }
static int overlaps(const void *a, size_t n, const void *b, size_t m)
{
	uintptr_t x = (uintptr_t)a, y = (uintptr_t)b;
	return n && m && (x <= y ? y - x < n : x - y < m);
}
static int range(const void *ptr, size_t n)
{
	return (!n || ptr) && n <= (uintptr_t)-1 - (uintptr_t)ptr;
}
static int blocked(void)
{
	return pcsx_pico_runtime_busy() || pcsx_pico_gpu_state() == PCSX_GPU_TRANSITION ||
		pcsx_pico_spu_state() == PCSX_SPU_TRANSITION || pcsx_pico_bios_state() == PCSX_BIOS_TRANSITION;
}
static int fail(int error)
{
	if (!stream.error) stream.error = error;
	return 0; /* actual SaveFuncs short transfer; inspect finish for detail */
}
static int transfer(void *token, void *data, u32 bytes, unsigned mode)
{
	if (!stream.live || token != &stream) return 0;
	if (stream.error) return 0;
	if (blocked()) return fail(PCSX_STATE_BUSY);
	if (mode != stream.mode || !range(data, bytes) ||
		overlaps(data, bytes, stream.base, stream.capacity) || overlaps(data, bytes, &stream, sizeof(stream)))
		return fail(PCSX_STATE_ARGUMENT);
	size_t limit = mode == PCSX_STATE_WRITE ? stream.capacity : stream.used;
	if (bytes > limit - stream.position) return fail(PCSX_STATE_BOUNDS);
	if (bytes) {
		if (mode == PCSX_STATE_WRITE) memcpy(stream.base + stream.position, data, bytes);
		else memcpy(data, stream.base + stream.position, bytes);
	}
	stream.position += bytes;
	if (mode == PCSX_STATE_WRITE && stream.used < stream.position) stream.used = stream.position;
	return (int)bytes; /* max span is below INT_MAX on supported host/ARM */
}
static int read_bytes(void *token, void *dst, u32 bytes) { return transfer(token, dst, bytes, PCSX_STATE_READ); }
static int write_bytes(void *token, const void *src, u32 bytes) { return transfer(token, (void *)src, bytes, PCSX_STATE_WRITE); }
static long seek_bytes(void *token, long offset, int origin)
{
	size_t base, next;
	if (!stream.live || token != &stream || stream.error) return -1;
	if (blocked()) { fail(PCSX_STATE_BUSY); return -1; }
	if (origin == 0) base = 0;
	else if (origin == 1) base = stream.position;
	else if (origin == 2) base = stream.used;
	else { fail(PCSX_STATE_ARGUMENT); return -1; }
	if (offset < 0) {
		unsigned long n = (unsigned long)(-(offset + 1)) + 1ul; /* LONG_MIN-safe */
		if (n > base) { fail(PCSX_STATE_BOUNDS); return -1; }
		next = base - n;
	} else {
		if ((unsigned long)offset > stream.used - base) { fail(PCSX_STATE_BOUNDS); return -1; }
		next = base + (unsigned long)offset;
	}
	stream.position = next;
	return (long)next; /* seek only within initialized/readable extent; no holes */
}
static void *no_file(const char *name, const char *mode) { (void)name; (void)mode; return NULL; }
static void close_token(void *token) { (void)pcsx_pico_state_abort(token); }
struct PcsxSaveFuncs SaveFuncs = {no_file, read_bytes, write_bytes, seek_bytes, close_token};
static int owned(const void *ptr, size_t bytes)
{
	return pcsx_pico_memory_overlaps(ptr, bytes) || pcsx_pico_gpu_overlaps(ptr, bytes) || pcsx_pico_spu_overlaps(ptr, bytes) ||
		pcsx_pico_io_overlaps(ptr, bytes) || pcsx_pico_cd_overlaps(ptr, bytes) || pcsx_pico_timing_overlaps(ptr, bytes) ||
		pcsx_pico_cpu_overlaps(ptr, bytes) || pcsx_pico_snapshot_overlaps(ptr, bytes) ||
		overlaps(ptr, bytes, &stream, sizeof(stream)) || overlaps(ptr, bytes, &SaveFuncs, sizeof(SaveFuncs)) ||
		overlaps(ptr, bytes, &psxRegs, sizeof(psxRegs)) || overlaps(ptr, bytes, &Config, sizeof(Config));
}
int pcsx_pico_state_scratch(void *buffer, size_t bytes)
{
	if (blocked()) return PCSX_STATE_BUSY;
	if (!stream.live || !buffer || !bytes || bytes > PCSX_STATE_MAX_BYTES || !range(buffer, bytes) ||
		owned(buffer, bytes) || overlaps(buffer, bytes, stream.base, stream.capacity)) return PCSX_STATE_ARGUMENT;
	return PCSX_STATE_OK;
}
int pcsx_pico_state_begin(void *buffer, size_t bytes, unsigned mode, void **token)
{
	if (stream.live || blocked()) return PCSX_STATE_BUSY;
	if (!buffer || !bytes || bytes > PCSX_STATE_MAX_BYTES || mode > PCSX_STATE_WRITE ||
		!range(buffer, bytes) || !token || !range(token, sizeof(*token)) ||
		pcsx_pico_memory_state() != PCSX_MEMORY_OPEN || psxCpu != &psxInt ||
		owned(buffer, bytes) || owned(token, sizeof(*token)) ||
		overlaps(buffer, bytes, token, sizeof(*token))) return PCSX_STATE_ARGUMENT;
	stream.base = buffer; stream.capacity = bytes; stream.position = 0;
	stream.used = mode == PCSX_STATE_READ ? bytes : 0; stream.mode = mode;
	stream.live = 1; stream.error = 0; *token = &stream;
	return PCSX_STATE_OK;
}
int pcsx_pico_state_abort(void *token)
{
	if (!stream.live || token != &stream) return PCSX_STATE_ARGUMENT;
	if (blocked()) return PCSX_STATE_BUSY;
	memset(&stream, 0, sizeof(stream));
	return PCSX_STATE_OK;
}
int pcsx_pico_state_finish(void *token, size_t *bytes)
{
	if (!stream.live || token != &stream) return PCSX_STATE_ARGUMENT;
	if (blocked()) return PCSX_STATE_BUSY;
	if (!bytes || !range(bytes, sizeof(*bytes)) || overlaps(bytes, sizeof(*bytes), stream.base, stream.capacity) ||
		owned(bytes, sizeof(*bytes))) return PCSX_STATE_ARGUMENT;
	int rc = stream.error;
	if (!rc && stream.mode == PCSX_STATE_READ && stream.position != stream.used) rc = PCSX_STATE_TRAILING;
	if (!rc) *bytes = stream.used;
	memset(&stream, 0, sizeof(stream));
	return rc;
}
