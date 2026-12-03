/* SPDX-License-Identifier: GPL-2.0-or-later; original checkpoint fixtures only. */
#include "pcsx_cpu.h"
#include "pcsx_cache.h"
#include "pcsx_state.h"
#include "r3000a.h"
#include "psxinterpreter.h"
#include "psxevents.h"
#include "psxcounters.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

#define PREFIX offsetof(psxRegisters, ptrs)
#define BYTES (PREFIX + sizeof(Config) + sizeof(frame_counter))
static unsigned checks;
static void pack(uint8_t *p, const psxRegisters *r, const PcsxConfig *c, uint32_t frame)
{
	memcpy(p, r, PREFIX); memcpy(p + PREFIX, c, sizeof(*c));
	memcpy(p + PREFIX + sizeof(*c), &frame, sizeof(frame));
}
static void inspect(const psxRegisters *r, const PcsxConfig *c, uint32_t frame, int expected)
{
	uint8_t guarded[BYTES + 3], before[BYTES + 3];
	psxRegisters live = psxRegs; PcsxConfig config = Config;
	u32 live_frame = frame_counter;
	memset(guarded, 0xcc, sizeof(guarded)); pack(guarded + 1, r, c, frame);
	memcpy(before, guarded, sizeof(before));
	assert(pcsx_pico_cpu_snapshot_check(guarded + 1, BYTES) == expected);
	assert(!memcmp(before, guarded, sizeof(before)) && !memcmp(&live, &psxRegs, sizeof(live)) &&
		!memcmp(&config, &Config, sizeof(config)) && live_frame == frame_counter);
	checks++;
}
static void native_capture(uint8_t *record, size_t capacity, int expected)
{
	void *token = NULL; size_t used = 123;
	assert(!pcsx_pico_state_begin(record, capacity, PCSX_STATE_WRITE, &token));
	assert(pcsx_pico_cpu_capture(token) == expected);
	if (expected == PCSX_CPU_ENGINE) {
		assert(pcsx_pico_state_finish(token, &used) == PCSX_STATE_BOUNDS && used == 123);
	} else {
		assert(!pcsx_pico_state_finish(token, &used));
		assert(used == (expected == PCSX_CPU_OK ? BYTES : 0));
	}
}
void pcsx_probe_cpu_snapshot_test(const void *prefix, size_t bytes)
{
	psxRegisters base = psxRegs, r;
	PcsxConfig cfg, original = Config;
	u32 frame = frame_counter;
	uint8_t record[BYTES], cache[PCSX_CACHE_BYTES];
	void *token = NULL; size_t used;
	checks = 0;
	assert(bytes == BYTES && pcsx_pico_cpu_snapshot_bytes() == BYTES);
	assert(!pcsx_pico_cpu_snapshot_check(prefix, bytes));
	assert(pcsx_pico_cpu_snapshot_check(NULL, bytes) == PCSX_CPU_ARGUMENT);
	assert(pcsx_pico_cpu_snapshot_check(prefix, bytes - 1) == PCSX_CPU_ARGUMENT);
	assert(pcsx_pico_cpu_snapshot_check(prefix, bytes + 1) == PCSX_CPU_ARGUMENT);
	assert(pcsx_pico_cpu_snapshot_check((void *)(UINTPTR_MAX - 8), bytes) == PCSX_CPU_ARGUMENT);
	native_capture(record, sizeof(record), PCSX_CPU_OK);
	assert(!memcmp(record, prefix, bytes));
	inspect(&base, &original, frame, PCSX_CPU_OK);
#define CPU_BAD(member, value) do { r = base; r.member = (value); \
	inspect(&r, &original, frame, PCSX_CPU_FORMAT); } while (0)
	CPU_BAD(GPR.r[0], 1); CPU_BAD(pc, base.pc | 1u); CPU_BAD(stop, 0x81);
	CPU_BAD(branchSeen, 4); CPU_BAD(branching, 2); CPU_BAD(dloadSel, 2);
	CPU_BAD(dloadReg[0], 31); CPU_BAD(dloadReg[1], 255);
	CPU_BAD(dloadVal[0], 1); CPU_BAD(dloadVal[1], 1);
	CPU_BAD(biosFuncsHooked, 1); CPU_BAD(cpuInRecursion, 1);
	CPU_BAD(unused, 1); CPU_BAD(unused2, 1); CPU_BAD(subCycle, 0x10000);
	CPU_BAD(subCycleStep, base.subCycleStep + 1);
	CPU_BAD(CP0.n.Cause, 1); CPU_BAD(CP0.n.Cause, 3u << 2);
	CPU_BAD(CP0.n.Cause, 13u << 2); CPU_BAD(CP0.n.Cause, 1u << 30);
	CPU_BAD(biosBranchCheck, 0x80010001u); CPU_BAD(biosBranchCheck, 0x80200000u);
	CPU_BAD(biosBranchCheck, 0x40010000u);
	CPU_BAD(interrupt, base.interrupt | (1u << PSXINT_COUNT));
	CPU_BAD(interrupt, base.interrupt & ~(1u << PSXINT_RCNT));
	CPU_BAD(event_cycles[PSXINT_COUNT], 1); CPU_BAD(intCycle[PSXINT_COUNT].cycle, 1);
	CPU_BAD(intCycle[PSXINT_COUNT].sCycle, 1);
	CPU_BAD(intCycle[PSXINT_RCNT].cycle, base.psxNextCounter + 1);
	CPU_BAD(psxNextCounter, 0x80000000u);
#undef CPU_BAD
	/* All ordinary boolean options reject 2, including dormant hack choices. */
	const size_t flags[] = {
#define FLAG(member) offsetof(PcsxConfig, member)
		FLAG(Xa), FLAG(Mdec), FLAG(PsxAuto), FLAG(Cdda), FLAG(CHD_Precache), FLAG(HLE),
		FLAG(PsxStdOut), FLAG(PsxStdIn), FLAG(icache_emulation), FLAG(DisableStalls),
		FLAG(PreciseExceptions), FLAG(TurboCD), FLAG(hacks.cdr_read_timing),
		FLAG(hacks.gpu_slow_list_walking), FLAG(hacks.gpu_centering), FLAG(hacks.dualshock_init_analog),
		FLAG(hacks.fractional_Framerate), FLAG(hacks.f1), FLAG(hacks.alt_flip),
		FLAG(hacks.drc_no_thread), FLAG(hacks.needs_interlace)
#undef FLAG
	};
	for (unsigned i = 0; i < sizeof(flags) / sizeof(flags[0]); i++) {
		cfg = original; ((uint8_t *)&cfg)[flags[i]] = 2;
		inspect(&base, &cfg, frame, PCSX_CPU_FORMAT);
		if (flags[i] != offsetof(PcsxConfig, HLE) && flags[i] != offsetof(PcsxConfig, CHD_Precache) &&
			flags[i] != offsetof(PcsxConfig, PsxStdOut) && flags[i] != offsetof(PcsxConfig, PsxStdIn)) {
			((uint8_t *)&cfg)[flags[i]] = 1;
			inspect(&base, &cfg, frame, PCSX_CPU_OK);
		}
	}
#define CFG_BAD(member, value) do { cfg = original; cfg.member = (value); \
	inspect(&base, &cfg, frame, PCSX_CPU_FORMAT); } while (0)
	CFG_BAD(Cpu, CPU_DYNAREC); CFG_BAD(HLE, 0); CFG_BAD(PsxStdOut, 1); CFG_BAD(PsxStdIn, 1);
	CFG_BAD(CHD_Precache, 1); CFG_BAD(SlowBoot, 3); CFG_BAD(PsxType, 2); CFG_BAD(PsxRegion, 3);
	CFG_BAD(GpuListWalking, -2); CFG_BAD(GpuListWalking, 2);
	CFG_BAD(FractionalFramerate, -2); CFG_BAD(FractionalFramerate, 2);
	CFG_BAD(AlternativeFlip, -2); CFG_BAD(AlternativeFlip, 2);
	CFG_BAD(cycle_multiplier, 0); CFG_BAD(cycle_multiplier, 99); CFG_BAD(cycle_multiplier, INT_MAX);
	CFG_BAD(cycle_multiplier_override, -1); CFG_BAD(cycle_multiplier_override, 99);
	CFG_BAD(cycle_multiplier_override, INT_MAX);
	CFG_BAD(gpu_timing_override, -1); CFG_BAD(gpu_timing_override, PSXCLK * 2 + 1);
#undef CFG_BAD
	const struct { size_t at, bytes; } text[] = {
#define TEXT(member) {offsetof(PcsxConfig, member), sizeof(cfg.member)}
		TEXT(Gpu), TEXT(Spu), TEXT(Sio1), TEXT(Mcd1), TEXT(Mcd2), TEXT(Bios[0]),
		TEXT(Bios[1]), TEXT(Bios[2]), TEXT(BiosDir), TEXT(PluginsDir), TEXT(PatchesDir)
#undef TEXT
	};
	for (unsigned i = 0; i < sizeof(text) / sizeof(text[0]); i++) {
		cfg = original; memset((uint8_t *)&cfg + text[i].at, 'X', text[i].bytes);
		inspect(&base, &cfg, frame, PCSX_CPU_FORMAT);
		((uint8_t *)&cfg)[text[i].at + text[i].bytes - 1] = 0;
		inspect(&base, &cfg, frame, PCSX_CPU_OK);
	}
	/* Writable guest CP0/GTE/general registers and an arbitrary last opcode
	 * are not host selectors. Address-error EPC/BadVAddr may be unaligned. */
	for (unsigned exception = 0; exception <= R3000E_Ov; exception++) {
		if (exception && exception < R3000E_AdEL) continue;
		r = base; r.CP0.n.Cause = 0xf0000700u | (exception << 2);
		r.CP0.n.SR = UINT32_MAX; r.CP0.n.EPC = r.CP0.n.BadVAddr = 0x80010001u;
		r.CP0.n.PRid = r.CP2D.r[31] = r.CP2C.r[31] = r.GPR.n.hi = UINT32_MAX;
		r.code = UINT32_MAX; r.dloadSel = 1; r.subCycle = 0xffff;
		r.biosBranchCheck = 0xa0010000u;
		inspect(&r, &original, frame, PCSX_CPU_OK);
	}
	for (unsigned m = 0; m < 3; m++) {
		cfg = original; r = base;
		cfg.cycle_multiplier = m == 0 ? 100 : m == 1 ? CYCLE_MULT_DEFAULT : INT_MAX / 0x10000;
		cfg.cycle_multiplier_override = m == 1 ? 200 : 0;
		r.subCycleStep = 0x10000 * (m == 1 ? 200 : cfg.cycle_multiplier) / 100;
		cfg.PsxType = m & 1; cfg.PsxRegion = m; cfg.FractionalFramerate = (int)m - 1;
		cfg.GpuListWalking = cfg.AlternativeFlip = (int)m - 1; cfg.SlowBoot = m;
		inspect(&r, &cfg, frame, PCSX_CPU_OK);
	}
	const u32 clocks[] = {0, 0xfffffff8u, 0x80000010u};
	for (unsigned i = 0; i < 3; i++) {
		r = base; r.cycle = clocks[i]; r.interrupt = 1u << PSXINT_RCNT;
		memset(r.intCycle, 0, sizeof(r.intCycle)); memset(r.event_cycles, 0, sizeof(r.event_cycles));
		r.psxNextCounter = 100; r.psxNextsCounter = r.cycle - 10;
		r.intCycle[PSXINT_RCNT].sCycle = r.psxNextsCounter;
		r.intCycle[PSXINT_RCNT].cycle = 100;
		r.event_cycles[PSXINT_RCNT] = r.psxNextsCounter + 100;
		r.next_interupt = r.cycle + 20; /* native conservative earlier deadline */
		r.gteBusyCycle = r.muldivBusyCycle = r.gpuIdleAfter = r.cycle - 0x80000100u;
		r.event_cycles[PSXINT_SIO] = 0x12345678; /* inactive stale slot is inert */
		inspect(&r, &original, frame, PCSX_CPU_OK);
		r.next_interupt = r.cycle + 91;
		inspect(&r, &original, frame, PCSX_CPU_FORMAT);
		r.next_interupt = r.cycle + 20; r.intCycle[PSXINT_RCNT].sCycle++;
		inspect(&r, &original, frame, PCSX_CPU_FORMAT);
		r.intCycle[PSXINT_RCNT].sCycle--;
		r.interrupt |= 1u << PSXINT_CDRLID;
		r.intCycle[PSXINT_CDRLID].sCycle = r.cycle;
		r.intCycle[PSXINT_CDRLID].cycle = PSXCLK * 2;
		r.event_cycles[PSXINT_CDRLID] = r.cycle + PSXCLK * 2;
		inspect(&r, &original, frame, PCSX_CPU_OK); /* real two-second lid delay */
		r.intCycle[PSXINT_CDRLID].cycle = 0x80000000u;
		r.event_cycles[PSXINT_CDRLID] = r.cycle + 0x80000000u;
		inspect(&r, &original, frame, PCSX_CPU_FORMAT);
		r.interrupt &= ~(1u << PSXINT_CDRLID);
		r.psxNextsCounter = r.cycle - 110;
		r.intCycle[PSXINT_RCNT].sCycle = r.psxNextsCounter;
		r.event_cycles[PSXINT_RCNT] = r.psxNextsCounter + 100;
		r.next_interupt = r.cycle;
		inspect(&r, &original, frame, PCSX_CPU_OK); /* pending overdue IRQ */
		r.next_interupt = r.cycle - PSXCLK / 4u - 1;
		inspect(&r, &original, frame, PCSX_CPU_FORMAT);
		r.next_interupt = r.cycle + PSXCLK + 1;
		inspect(&r, &original, frame, PCSX_CPU_FORMAT);
		r.next_interupt = r.cycle; r.psxNextsCounter = r.cycle - PSXCLK / 4u - 101;
		r.intCycle[PSXINT_RCNT].sCycle = r.psxNextsCounter;
		r.event_cycles[PSXINT_RCNT] = r.psxNextsCounter + 100;
		inspect(&r, &original, frame, PCSX_CPU_FORMAT);
	}
	/* A legitimate Config with stale private fetch/execute/stall/COP dispatch
	 * must not be captured. Pure inspection still reads the saved bytes only. */
	for (unsigned i = 0; i < 4; i++) {
		if (i == 0) Config.icache_emulation ^= 1;
		if (i == 1) Config.PreciseExceptions ^= 1;
		if (i == 2) Config.DisableStalls ^= 1;
		if (i == 3) psxRegs.CP0.n.SR ^= 1u << 30;
		memset(record, 0xcc, sizeof(record));
		native_capture(record, sizeof(record), PCSX_CPU_ARGUMENT);
		assert(record[0] == 0xcc && record[sizeof(record) - 1] == 0xcc);
		assert(!pcsx_pico_cpu_snapshot_check(prefix, bytes));
		Config = original; psxRegs = base;
	}
	psxRegs.cpuInRecursion = 1; assert(pcsx_pico_cpu_capture(NULL) == PCSX_CPU_BUSY); psxRegs = base;
	assert(!pcsx_pico_state_begin(cache, sizeof(cache), PCSX_STATE_WRITE, &token));
	assert(!pcsx_pico_cache_capture(token) && !pcsx_pico_state_finish(token, &used));
	for (unsigned i = 0; i < 8; i++) {
		Config.icache_emulation = i & 1; Config.PreciseExceptions = (i >> 1) & 1;
		Config.DisableStalls = (i >> 2) & 1; intApplyConfig();
		native_capture(record, sizeof(record), PCSX_CPU_OK);
		assert(!pcsx_pico_cpu_snapshot_check(record, sizeof(record)));
	}
	Config = original; psxRegs = base; intApplyConfig();
	assert(!pcsx_pico_cache_restore(cache, sizeof(cache))); psxRegs = base;
	assert(!pcsx_pico_state_begin(record, sizeof(record), PCSX_STATE_READ, &token));
	assert(pcsx_pico_cpu_capture(token) == PCSX_CPU_ENGINE);
	assert(pcsx_pico_state_finish(token, &used) == PCSX_STATE_ARGUMENT);
	native_capture(record, PREFIX - 1, PCSX_CPU_ENGINE);
	native_capture(record, PREFIX, PCSX_CPU_ENGINE);
	native_capture(record, PREFIX + sizeof(Config), PCSX_CPU_ENGINE);
	assert(!pcsx_pico_state_live() && !memcmp(&base, &psxRegs, sizeof(base)) &&
		!memcmp(&original, &Config, sizeof(original)) && frame_counter == frame);
	printf("PCSX typed CPU/Config pure rejection, wrap/overdue/two-second events and native dispatch passed: %u checks, 8 applied profiles\n", checks);
}
