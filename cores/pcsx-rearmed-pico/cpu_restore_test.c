/* SPDX-License-Identifier: GPL-2.0-or-later; original MIPS continuation only. */
#include "pcsx_cpu.h"
#include "pcsx_cache.h"
#include "pcsx_state.h"
#include "pcsx_memory.h"
#include "pcsx_timing.h"
#include "timer_state_layout.h"
#include "probe_services.h"
#include "r3000a.h"
#include "psxinterpreter.h"
#include "psxmem.h"
#include "psxevents.h"
#include "psxcounters.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PREFIX offsetof(psxRegisters, ptrs)
#define CPU_BYTES (PREFIX + sizeof(Config) + sizeof(frame_counter))
#define RECORD (CPU_BYTES + PCSX_CACHE_BYTES)
#define LOOP 0x80030000u
static void put(uint8_t *p, u32 v)
{
	for (unsigned i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8u * i));
}
static void capture_cache(uint8_t *out)
{
	void *token = NULL; size_t used = 0;
	assert(!pcsx_pico_state_begin(out, PCSX_CACHE_BYTES, PCSX_STATE_WRITE, &token));
	assert(!pcsx_pico_cache_capture(token));
	assert(!pcsx_pico_state_finish(token, &used) && used == PCSX_CACHE_BYTES);
}
static void capture(uint8_t *out)
{
	void *token = NULL; size_t used = 0;
	psxInt.Notify(R3000ACPU_NOTIFY_BEFORE_SAVE, NULL);
	assert(!pcsx_pico_state_begin(out, RECORD, PCSX_STATE_WRITE, &token));
	assert(!pcsx_pico_cpu_capture(token) && !pcsx_pico_cache_capture(token));
	assert(!pcsx_pico_state_finish(token, &used) && used == RECORD);
	assert(!pcsx_pico_cpu_section_check(out, RECORD));
}
static void timer_capture(uint8_t *out)
{
	void *token = NULL; size_t used = 0;
	assert(!pcsx_pico_state_begin(out, sizeof(PcsxNativeTimerState), PCSX_STATE_WRITE, &token));
	assert(!pcsx_pico_timing_snapshot_capture(token));
	assert(!pcsx_pico_state_finish(token, &used) && used == sizeof(PcsxNativeTimerState));
}
static void trace(void)
{
	psxRegs.stop = 0;
	for (unsigned i = 0; i < 6; i++) psxInt.ExecuteBlock(&psxRegs, EXEC_CALLER_OTHER);
	psxRegs.stop = 1;
}
static void rejected(const void *p, size_t n, int expected)
{
	psxRegisters cpu = psxRegs; PcsxConfig cfg = Config;
	uint8_t before[PCSX_CACHE_BYTES], after[PCSX_CACHE_BYTES];
	u32 frame = frame_counter;
	capture_cache(before);
	assert(pcsx_pico_cpu_restore(p, n) == expected);
	capture_cache(after);
	assert(!memcmp(&cpu, &psxRegs, sizeof(cpu)) && !memcmp(&cfg, &Config, sizeof(cfg)) &&
		frame_counter == frame && !memcmp(before, after, sizeof(before)) && !pcsx_pico_state_live());
}
static void case_test(unsigned profile, unsigned isolated, unsigned wrap)
{
	uint8_t guarded[RECORD + 2], golden[RECORD], replay[RECORD], bad[RECORD];
	uint8_t timer[sizeof(PcsxNativeTimerState)], timer_after[sizeof(PcsxNativeTimerState)];
	uint8_t timer_replay[sizeof(PcsxNativeTimerState)], cache[PCSX_CACHE_BYTES];
	uint8_t *record = guarded + 1, data[8], data_after[8];
	uint8_t *hw = malloc(0x10000), *hw_after = malloc(0x10000); assert(hw && hw_after);
	const u32 program[] = {
		0x26100001, /* addiu s0,s0,1 */
		0x00008812, /* mflo s1, with the actual configurable stall path */
		0x4a000006, /* real GTE NCLIP */
		0x3c088003, 0x8d130100, 0, /* lui t0,8003; lw s3,100(t0); nop */
		0xad100104, 0x0800c000, 0, /* sw s0,104(t0); j loop; nop */
	};
	const u32 handler[] = {
		0x26940001, 0x3c1a1f80, 0xaf401070, /* count, then acknowledge I_STAT */
		0x401a6800, 0, 0x335a007c, /* Cause's exception code, retaining native load delay */
		0x401b7000, 0x13400002, 0, /* EPC; beq k0,zero,return; nop */
		0x277b0004, 0x03600008, 0x42000010, /* only SYSCALL skips its opcode; jr, RFE */
	};
	memset(&psxRegs, 0, PREFIX);
	Config.Cpu = CPU_INTERPRETER; Config.HLE = 1;
	Config.PsxStdIn = Config.PsxStdOut = Config.CHD_Precache = 0;
	Config.cycle_multiplier = CYCLE_MULT_DEFAULT; Config.cycle_multiplier_override = profile == 6 ? 200 : 0;
	Config.icache_emulation = profile & 1; Config.PreciseExceptions = (profile >> 1) & 1;
	Config.DisableStalls = (profile >> 2) & 1;
	psxRegs.CP0.n.SR = (0x50600000u & ~(1u << 22)) | (isolated << 16);
	psxRegs.CP0.n.PRid = 2; psxRegs.biosBranchCheck = UINT32_MAX;
	intApplyConfig(); psxMemOnIsolate(isolated);
	assert(!pcsx_pico_timing_reset(profile & 1, (profile >> 1) & 1));
	for (unsigned i = 0; i < sizeof(program) / sizeof(program[0]); i++) put(psxRegs.ptrs.psxM + 0x30000 + i * 4, program[i]);
	for (unsigned i = 0; i < sizeof(handler) / sizeof(handler[0]); i++) put(psxRegs.ptrs.psxM + 0x80 + i * 4, handler[i]);
	put(psxRegs.ptrs.psxM + 0x30100, 0x12345678); put(psxRegs.ptrs.psxM + 0x30104, 0);
	put(psxRegs.ptrs.psxM + 0x30200, 0x0000000c); /* real SYSCALL exception */
	put(psxRegs.ptrs.psxM + 0x30204, 0x0800c000); put(psxRegs.ptrs.psxM + 0x30208, 0);
	psxRegs.pc = LOOP;
	psxInt.ExecuteBlock(&psxRegs, EXEC_CALLER_OTHER); /* prime the actual cache */
	assert(psxRegs.GPR.r[16] == 1 && psxRegs.pc == LOOP);
	if (Config.icache_emulation) put(psxRegs.ptrs.psxM + 0x30000, 0x26100009); /* RAM differs from cache */
	psxRegs.cycle = wrap ? 0xfffffff8u : 1000;
	for (unsigned i = 0; i < 4; i++) rcnts[i].cycleStart = psxRegs.cycle;
	psxRegs.subCycle = 0x4567; psxRegs.biuReg = 0x12340800;
	psxRegs.GPR.n.lo = 0xabcdef01; psxRegs.muldivBusyCycle = psxRegs.cycle + 7;
	psxRegs.gteBusyCycle = psxRegs.cycle + 12; psxRegs.gpuIdleAfter = psxRegs.cycle + 100;
	psxRegs.CP0.n.SR |= 0x401; intApplyConfig();
	psxMemWrite32(&psxRegs, 0x1f801070, 0);
	psxMemWrite16(&psxRegs, 0x1f801104, 0x18);
	psxMemWrite16(&psxRegs, 0x1f801108, 12);
	psxMemWrite16(&psxRegs, 0x1f801100, 0);
	psxMemWrite32(&psxRegs, 0x1f801074, 0x10);
	frame_counter = 100 + profile;
	if (Config.PreciseExceptions) {
		psxRegs.pc = LOOP + 0x200; execI(&psxRegs);
		assert(psxRegs.pc == 0x80000080u && (psxRegs.CP0.n.Cause & 0x7c) == R3000E_Syscall << 2);
	}
	psxRegs.stop = 1; guarded[0] = guarded[sizeof(guarded) - 1] = 0xcc;
	capture(record); timer_capture(timer);
	psxRegisters saved = psxRegs; PcsxConfig config = Config;
	memcpy(hw, psxRegs.ptrs.psxH, 0x10000); memcpy(data, psxRegs.ptrs.psxM + 0x30100, sizeof(data));
	trace(); capture(golden); timer_capture(timer_after);
	assert(psxRegs.GPR.r[20] && psxRegs.GPR.r[17] == 0xabcdef01); /* real handler and MFLO */
	memcpy(hw_after, psxRegs.ptrs.psxH, 0x10000);
	memcpy(data_after, psxRegs.ptrs.psxM + 0x30100, sizeof(data_after));
	/* Change Config, native fetch/COP/stall dispatch, cache and actual write LUT
	 * isolation. The CPU restore must reconstruct all of them from the record. */
	Config.icache_emulation ^= 1; Config.PreciseExceptions ^= 1; Config.DisableStalls ^= 1;
	Config.cycle_multiplier = 100; Config.cycle_multiplier_override = 0;
	psxRegs.CP0.n.SR ^= (1u << 30) | (1u << 16);
	intApplyConfig(); psxInt.Notify(R3000ACPU_NOTIFY_AFTER_LOAD_STATE, NULL);
	psxMemOnIsolate(!isolated);
	psxRegs.cycle = 0x12345678; psxRegs.subCycle = 0; psxRegs.GPR.r[16] = 0x9876; frame_counter += 99;
	if (!profile && !isolated && !wrap) {
		rejected(NULL, RECORD, PCSX_CPU_ARGUMENT); rejected(record, RECORD - 1, PCSX_CPU_ARGUMENT);
		rejected(record, RECORD + 1, PCSX_CPU_ARGUMENT);
		rejected((void *)(UINTPTR_MAX - 8), RECORD, PCSX_CPU_ARGUMENT);
		rejected(psxRegs.ptrs.psxM, RECORD, PCSX_CPU_ARGUMENT);
		rejected(psxRegs.ptrs.psxH, RECORD, PCSX_CPU_ARGUMENT);
		rejected(psxRegs.ptrs.memRLUT, RECORD, PCSX_CPU_ARGUMENT);
		rejected(&psxRegs, RECORD, PCSX_CPU_ARGUMENT); rejected(&Config, RECORD, PCSX_CPU_ARGUMENT);
		rejected(&psxInt, RECORD, PCSX_CPU_ARGUMENT);
		assert(pcsx_pico_cpu_overlaps(&psxInt, sizeof(psxInt)) && pcsx_pico_cpu_overlaps(&psxCpu, sizeof(psxCpu)));
		memcpy(bad, record, RECORD); bad[offsetof(psxRegisters, dloadSel)] = 2;
		rejected(bad, RECORD, PCSX_CPU_FORMAT);
		memcpy(bad, record, RECORD); put(bad + CPU_BYTES, 0xa0000000);
		rejected(bad, RECORD, PCSX_CPU_FORMAT);
		/* This tag is independently valid, but not for the saved disabled
		 * cache mode. Neither inspection nor restore may use live Config. */
		memcpy(bad, record, RECORD); put(bad + CPU_BYTES, LOOP);
		assert(!pcsx_pico_cpu_snapshot_check(bad, CPU_BYTES));
		assert(!pcsx_pico_cache_check(bad + CPU_BYTES, PCSX_CACHE_BYTES));
		assert(pcsx_pico_cpu_section_check(bad, RECORD) == PCSX_CPU_FORMAT);
		rejected(bad, RECORD, PCSX_CPU_FORMAT);
		assert(pcsx_pico_cpu_section_check(record, RECORD - 1) == PCSX_CPU_ARGUMENT);
		assert(pcsx_pico_cpu_section_check(NULL, RECORD) == PCSX_CPU_ARGUMENT);
		uint8_t *map = psxRegs.ptrs.psxM; psxRegs.ptrs.psxM++;
		rejected(record, RECORD, PCSX_CPU_ARGUMENT); psxRegs.ptrs.psxM = map;
		void (*notify)(enum R3000Anote, void *) = psxInt.Notify; psxInt.Notify = NULL;
		rejected(record, RECORD, PCSX_CPU_ARGUMENT); psxInt.Notify = notify;
		psxRegs.cpuInRecursion = 1; assert(pcsx_pico_cpu_restore(record, RECORD) == PCSX_CPU_BUSY); psxRegs.cpuInRecursion = 0;
		void *token = NULL; assert(!pcsx_pico_state_begin(bad, RECORD, PCSX_STATE_WRITE, &token));
		assert(pcsx_pico_cpu_restore(record, RECORD) == PCSX_CPU_BUSY && !pcsx_pico_state_abort(token));
	}
	/* Matching RAM/HW are caller-owned participants, never CPU restore side
	 * effects. Root counters are restored separately after the exact CPU clock. */
	memcpy(psxRegs.ptrs.psxH, hw, 0x10000); memcpy(psxRegs.ptrs.psxM + 0x30100, data, sizeof(data));
	Rcnt counters[4]; memcpy(counters, rcnts, sizeof(counters)); unsigned hsync = hSyncCount;
	unsigned updates = pcsx_probe_frame_counts.updates;
	assert(!pcsx_pico_cpu_restore(record, RECORD));
	assert(!memcmp(&psxRegs, &saved, sizeof(saved)) && !memcmp(&Config, &config, sizeof(config)) &&
		frame_counter == 100 + profile && pcsx_pico_memory_bound());
	assert(!memcmp(hw, psxRegs.ptrs.psxH, 0x10000) && !memcmp(data, psxRegs.ptrs.psxM + 0x30100, sizeof(data)));
	assert(!memcmp(counters, rcnts, sizeof(counters)) && hsync == hSyncCount && updates == pcsx_probe_frame_counts.updates);
	assert(psxMemRead32(&psxRegs, LOOP) == (Config.icache_emulation ? 0x26100009u : 0x26100001u));
	u8 *mapped = NULL;
	assert(!!psxm_(&mapped, &psxRegs, 0x80030104, 1) == !isolated);
	capture_cache(cache); assert(!memcmp(cache, record + CPU_BYTES, sizeof(cache)));
	assert(!pcsx_pico_timing_snapshot_restore(timer, sizeof(timer)));
	trace(); capture(replay); timer_capture(timer_replay);
	assert(!memcmp(replay, golden, RECORD) && !memcmp(timer_replay, timer_after, sizeof(timer_after)));
	assert(!memcmp(hw_after, psxRegs.ptrs.psxH, 0x10000) && !memcmp(data_after, psxRegs.ptrs.psxM + 0x30100, sizeof(data_after)));
	assert(guarded[0] == 0xcc && guarded[sizeof(guarded) - 1] == 0xcc);
	printf("PCSX native CPU/cache/isolation/event/exception MIPS continuation passed: profile=%u isolated=%u wrap=%u\n", profile, isolated, wrap);
	free(hw); free(hw_after);
}
void pcsx_probe_cpu_restore_test(void)
{
	/* This is a separate cold CPU fixture. The preceding cache-only fixture
	 * intentionally restores CPU fields without restoring its timer device. */
	assert(!pcsx_pico_timing_reset(0, 0));
	psxRegisters cpu = psxRegs; PcsxConfig cfg = Config;
	u32 frame = frame_counter;
	uint8_t cache[PCSX_CACHE_BYTES], timer[sizeof(PcsxNativeTimerState)], ram[0x300], vector[0x80];
	uint8_t *hw = malloc(0x10000); assert(hw);
	assert(pcsx_pico_memory_bound()); capture_cache(cache); timer_capture(timer);
	memcpy(ram, psxRegs.ptrs.psxM + 0x30000, sizeof(ram)); memcpy(vector, psxRegs.ptrs.psxM + 0x80, sizeof(vector));
	memcpy(hw, psxRegs.ptrs.psxH, 0x10000);
	for (unsigned p = 0; p < 8; p++) for (unsigned i = 0; i < 2; i++) for (unsigned w = 0; w < 2; w++) case_test(p, i, w);
	Config = cfg; psxRegs = cpu; intApplyConfig(); psxMemOnIsolate((cpu.CP0.n.SR >> 16) & 1);
	memcpy(&psxRegs, &cpu, PREFIX); frame_counter = frame;
	assert(!pcsx_pico_cache_restore(cache, sizeof(cache)) && !pcsx_pico_timing_snapshot_restore(timer, sizeof(timer)));
	memcpy(psxRegs.ptrs.psxM + 0x30000, ram, sizeof(ram)); memcpy(psxRegs.ptrs.psxM + 0x80, vector, sizeof(vector));
	memcpy(psxRegs.ptrs.psxH, hw, 0x10000); free(hw);
	assert(!memcmp(&cpu, &psxRegs, sizeof(cpu)) && !memcmp(&cfg, &Config, sizeof(cfg)));
}
