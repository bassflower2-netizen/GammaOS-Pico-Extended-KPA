/* SPDX-License-Identifier: GPL-2.0-or-later; original MIPS cache fixture only. */
#include "pcsx_cache.h"
#include "pcsx_state.h"
#include "pcsx_runtime.h"
#include "pcsx_timing.h"
#include "r3000a.h"
#include "psxinterpreter.h"
#include "psxmem.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static void capture(uint8_t *record)
{
	void *token = NULL;
	size_t bytes = 123;
	assert(!pcsx_pico_state_begin(record, PCSX_CACHE_BYTES, PCSX_STATE_WRITE, &token));
	assert(pcsx_pico_cache_restore(record, PCSX_CACHE_BYTES) == PCSX_CACHE_BUSY);
	assert(!pcsx_pico_cache_capture(token));
	assert(!pcsx_pico_state_finish(token, &bytes) && bytes == PCSX_CACHE_BYTES);
	assert(!pcsx_pico_cache_check(record, bytes));
}
static void frame(void *ctx, unsigned count, unsigned cycle)
{
	(void)count; (void)cycle;
	psxRegisters before = psxRegs;
	assert(pcsx_pico_cache_capture(NULL) == PCSX_CACHE_BUSY);
	assert(pcsx_pico_cache_restore(ctx, PCSX_CACHE_BYTES) == PCSX_CACHE_BUSY);
	assert(!pcsx_pico_cache_check(ctx, PCSX_CACHE_BYTES));
	assert(!memcmp(&before, &psxRegs, sizeof(before)));
}
static void execute(unsigned result)
{
	psxRegs.pc = 0x80030000u; psxRegs.stop = 0; psxRegs.GPR.r[16] = 0;
	psxInt.ExecuteBlock(&psxRegs, EXEC_CALLER_OTHER);
	assert(psxRegs.pc == 0x80030000u && psxRegs.GPR.r[16] == result && !psxRegs.stop);
}
void pcsx_probe_cache_test(void)
{
	uint8_t original[PCSX_CACHE_BYTES], guarded[PCSX_CACHE_BYTES + 32], current[PCSX_CACHE_BYTES];
	uint8_t changed[PCSX_CACHE_BYTES], unaligned[PCSX_CACHE_BYTES + 1], ram[16];
	uint8_t *record = guarded + 16;
	psxRegisters regs = psxRegs;
	PcsxConfig config = Config;
	memcpy(ram, psxRegs.ptrs.psxM + 0x30000, sizeof(ram));
	capture(original);
	assert(!pcsx_pico_timing_reset(0, 0));
	Config.icache_emulation = 1; Config.PreciseExceptions = 1; intApplyConfig();
	psxCpu->Notify(R3000ACPU_NOTIFY_AFTER_LOAD_STATE, NULL);
	psxMemWrite32(&psxRegs, 0x80030000u, 0x24101111u); /* addiu s0,zero,0x1111 */
	psxMemWrite32(&psxRegs, 0x80030004u, 0x0800c000u); /* j 0x80030000 */
	psxMemWrite32(&psxRegs, 0x80030008u, 0); psxMemWrite32(&psxRegs, 0x8003000cu, 0);
	execute(0x1111);
	psxMemWrite32(&psxRegs, 0x80030000u, 0x24102222u); /* RAM differs from the real cache */
	execute(0x1111);
	memset(guarded, 0xcc, sizeof(guarded)); psxRegs.stop = 1;
	capture(record); assert(psxRegs.stop == 1);
	psxRegisters parked = psxRegs;
	assert(!pcsx_pico_cache_check(record, PCSX_CACHE_BYTES));
	assert(pcsx_pico_cache_check(record, PCSX_CACHE_BYTES - 1) == PCSX_CACHE_ARGUMENT);
	assert(pcsx_pico_cache_check(NULL, PCSX_CACHE_BYTES) == PCSX_CACHE_ARGUMENT);
	assert(pcsx_pico_cache_check((void *)((uintptr_t)-8), PCSX_CACHE_BYTES) == PCSX_CACHE_ARGUMENT);
	assert(pcsx_pico_cache_restore(&psxRegs, PCSX_CACHE_BYTES) == PCSX_CACHE_ARGUMENT);
	assert(pcsx_pico_cache_restore(psxRegs.ptrs.psxM, PCSX_CACHE_BYTES) == PCSX_CACHE_ARGUMENT);
	assert(!memcmp(&parked, &psxRegs, sizeof(parked)));
	assert(!pcsx_pico_runtime_open(frame, NULL, record)); EmuUpdate();
	assert(!pcsx_pico_runtime_error() && !pcsx_pico_runtime_close());
	psxCpu->Notify(R3000ACPU_NOTIFY_AFTER_LOAD_STATE, NULL);
	execute(0x2222); capture(current);
	assert(memcmp(record, current, PCSX_CACHE_BYTES));
	memcpy(changed, record, sizeof(changed));
	const uint32_t invalid[] = {0xa0000000u, 0x80030001u, 0x80030010u};
	for (unsigned i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++) {
		memcpy(changed, &invalid[i], sizeof(invalid[i]));
		psxRegisters before = psxRegs;
		assert(pcsx_pico_cache_check(changed, sizeof(changed)) == PCSX_CACHE_FORMAT);
		assert(pcsx_pico_cache_restore(changed, sizeof(changed)) == PCSX_CACHE_FORMAT);
		assert(!memcmp(&before, &psxRegs, sizeof(before)));
		capture(unaligned); assert(!memcmp(current, unaligned, PCSX_CACHE_BYTES));
	}
	memcpy(unaligned + 1, record, PCSX_CACHE_BYTES);
	assert(!pcsx_pico_cache_check(unaligned + 1, PCSX_CACHE_BYTES));
	/* Config must have been applied before copying cache, without secretly
	 * selecting another fetch path or changing CPU/RAM during the copy. */
	Config.icache_emulation = 0;
	assert(pcsx_pico_cache_restore(unaligned + 1, PCSX_CACHE_BYTES) == PCSX_CACHE_ARGUMENT);
	Config.icache_emulation = 1;
	parked = psxRegs; PcsxConfig before_config = Config;
	assert(!pcsx_pico_cache_restore(unaligned + 1, PCSX_CACHE_BYTES));
	assert(!memcmp(&parked, &psxRegs, sizeof(parked)) && !memcmp(&before_config, &Config, sizeof(Config)));
	assert(psxMu32(0x30000) == 0x24102222u);
	execute(0x1111); /* restored cache must win over the changed RAM opcode */
	psxCpu->Notify(R3000ACPU_NOTIFY_AFTER_LOAD_STATE, NULL);
	execute(0x2222); /* a later upstream notification really does invalidate it */
	void *token = NULL; size_t bytes = 123;
	assert(!pcsx_pico_state_begin(changed, PCSX_CACHE_BYTES - 1, PCSX_STATE_WRITE, &token));
	memset(changed, 0xcc, sizeof(changed));
	assert(pcsx_pico_cache_capture(token) == PCSX_CACHE_ENGINE && changed[0] == 0xcc);
	assert(pcsx_pico_state_finish(token, &bytes) == PCSX_STATE_BOUNDS && bytes == 123);
	for (unsigned i = 0; i < 16; i++) assert(guarded[i] == 0xcc && guarded[PCSX_CACHE_BYTES + 16 + i] == 0xcc);
	memcpy(psxRegs.ptrs.psxM + 0x30000, ram, sizeof(ram));
	Config = config; psxRegs = regs; intApplyConfig();
	psxCpu->Notify(R3000ACPU_NOTIFY_AFTER_LOAD_STATE, NULL);
	assert(!pcsx_pico_cache_restore(original, sizeof(original)));
	psxRegs = regs;
	puts("PCSX actual interpreter cache capture/typed rejection/unaligned restore and stale-code replay passed");
}
