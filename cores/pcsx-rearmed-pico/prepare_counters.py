#!/usr/bin/env python3
"""Bind typed continuation to the pinned real root-counter/raster engine."""
import hashlib
import json
from pathlib import Path
import sys

src, out = map(Path, sys.argv[1:])
text = src.read_text()
manifest = json.loads(Path(__file__).with_name("upstream.json").read_text())
if hashlib.sha256((text.rstrip() + "\n").encode()).hexdigest() != manifest["files"]["libpcsxcore/psxcounters.c"]:
    raise SystemExit("Refusing to adapt unpinned root counters")


def replace(old, new):
    global text
    if text.count(old) != 1:
        raise SystemExit(f"Root-counter adaptation anchor changed: {old[:80]!r}")
    text = text.replace(old, new)


# Parameterize the exact native calculations so pure saved-context inspection
# uses the same raster math without consulting or temporarily changing Config.
replace("""u32 frameCycles(void)
{
    int ff = Config.FractionalFramerate >= 0
        ? Config.FractionalFramerate : Config.hacks.fractional_Framerate;
    if (ff)
    {
        if (Config.PsxType)
            return (u32)(PSXCLK / FPS_FRACTIONAL_PAL);
        else
            return (u32)(PSXCLK / FPS_FRACTIONAL_NTSC);
    }
    return Config.PsxType ? (PSXCLK / 50) : (PSXCLK / 60);
}""", """u32 frameCyclesFor(u32 region, u32 fractional)
{
    if (fractional)
        return region ? (u32)(PSXCLK / FPS_FRACTIONAL_PAL) : (u32)(PSXCLK / FPS_FRACTIONAL_NTSC);
    return region ? (PSXCLK / 50) : (PSXCLK / 60);
}
static inline u32 frameCycles(void)
{
    int ff = Config.FractionalFramerate >= 0
        ? Config.FractionalFramerate : Config.hacks.fractional_Framerate;
    return frameCyclesFor(Config.PsxType, ff);
}""")
replace("""u32 lineCycles(void)
{
    // should be more like above, but our timing is already poor anyway
    if (Config.PsxType)
        return PSXCLK / 50 / HSyncTotal[1];
    else
        return PSXCLK / 60 / HSyncTotal[0];
}""", """u32 lineCyclesFor(u32 region)
{
    return region ? PSXCLK / 50 / HSyncTotal[1] : PSXCLK / 60 / HSyncTotal[0];
}
static inline u32 lineCycles(void) { return lineCyclesFor(Config.PsxType); }""")
# UINT32_MAX is the actual stopped-counter sentinel. Its wrapped period must
# not be treated as a signed overdue event, repeatedly scheduling time zero.
replace("""    {
        countToUpdate = rcnts[i].cycle - (psxRegs.psxNextsCounter - rcnts[i].cycleStart);""",
        """    {
        if (i == 2 && rcnts[i].rate == 0xffffffffu)
            continue;
        countToUpdate = rcnts[i].cycle - (psxRegs.psxNextsCounter - rcnts[i].cycleStart);""")
replace("while( cycle - rcnts[2].cycleStart >= rcnts[2].cycle )",
        "while( rcnts[2].rate != 0xffffffffu && cycle - rcnts[2].cycleStart >= rcnts[2].cycle )")
codec = r"""
#include "timer_state_layout.h"

static u32 native_timer_rate(unsigned index, u32 mode, u32 region)
{
    if (index == 0) return mode & Rc0PixelClock ? 5 : 1;
    if (index == 1) return mode & Rc1HSyncClock ? lineCyclesFor(region) : 1;
    if ((mode & 7) == 1 || (mode & 7) == 7) return 0xffffffffu;
    return mode & Rc2OneEighthClock ? 8 : 1;
}
size_t pcsx_backend_timer_state_bytes(void) { return sizeof(PcsxNativeTimerState); }
int pcsx_backend_timer_state_check(const void *buffer, size_t bytes,
    const struct pcsx_pico_timing_context *expected)
{
    PcsxNativeTimerState s;
    const struct pcsx_pico_timing_context *c = &s.context;
    u32 minimum = 0x7fffffffu, total, base_cycle;
    unsigned i;
    if (!buffer || !expected || bytes != sizeof(s)) return -1;
    memcpy(&s, buffer, sizeof(s));
    if (s.tag != PCSX_NATIVE_TIMER_TAG || s.reserved || memcmp(c, expected, sizeof(*c)) ||
        c->region > 1 || c->fractional > 1 || c->root_pending != 1 || c->next_counter > 0x7fffffffu ||
        c->root_event != c->next_counter_start + c->next_counter ||
        c->cycle - c->next_counter_start > PSXCLK / 4u) return -1;
    total = HSyncTotal[c->region];
    if (s.hsync != 0 && s.hsync != VBlankStart) return -1;
    if (s.steps != (s.hsync ? total - VBlankStart : VBlankStart)) return -1;
    base_cycle = s.hsync ? frameCyclesFor(c->region, c->fractional) :
        s.steps * (c->region ? 8836089u : 8791293u) >> 12;
    for (i = 0; i < 4; i++) {
        const Rcnt *r = &s.counters[i];
        u32 elapsed = c->cycle - r->cycleStart;
        if (i == 3) {
            if (r->mode || r->target || r->rate != 1 || r->irq ||
                r->counterState || r->irqState || r->cycle != base_cycle) return -1;
        } else {
            if (r->rate != native_timer_rate(i, r->mode, c->region) || r->irq != (0x10u << i) ||
                r->counterState > 1 || r->irqState > 1 || !r->cycle ||
                r->cycle != (r->counterState ? (u32)r->target : 0x10000u) * r->rate) return -1;
            if (i == 2 && r->rate == 0xffffffffu) continue;
        }
        /* Permit already due native work and clock wrap, but not an
         * unbounded artificial catch-up loop from a corrupt old epoch. */
        if (elapsed >= r->cycle && elapsed - r->cycle > PSXCLK / 4u) return -1;
        s32 diff = (s32)(r->cycle - (c->next_counter_start - r->cycleStart));
        if (diff < 0) minimum = 0;
        else if ((u32)diff < minimum) minimum = (u32)diff;
    }
    /* A sync-mode Rcount0 query may move its private cycleStart forward
     * without rescheduling. The old CPU deadline can be conservative, never
     * later than the earliest counter now represented by this record. */
    return c->next_counter <= minimum ? 0 : -1;
}
int pcsx_backend_timer_capture(void *token, const struct pcsx_pico_timing_context *context)
{
    PcsxNativeTimerState s;
    memset(&s, 0, sizeof(s)); s.tag = PCSX_NATIVE_TIMER_TAG; s.context = *context;
    s.hsync = hSyncCount; s.steps = hsync_steps; memcpy(s.counters, rcnts, sizeof(s.counters));
    if (pcsx_backend_timer_state_check(&s, sizeof(s), context)) return -1;
    return SaveFuncs.write(token, &s, sizeof(s)) == sizeof(s) ? 0 : -1;
}
int pcsx_backend_timer_state_restore(const void *buffer, size_t bytes,
    const struct pcsx_pico_timing_context *context)
{
    PcsxNativeTimerState s;
    if (pcsx_backend_timer_state_check(buffer, bytes, context)) return -1;
    memcpy(&s, buffer, sizeof(s)); memcpy(rcnts, s.counters, sizeof(s.counters));
    hSyncCount = s.hsync; hsync_steps = s.steps;
    return 0; /* CPU/frame/Config/HW/events and output remain untouched. */
}
int pcsx_backend_timer_overlaps(const void *ptr, size_t bytes)
{
    uintptr_t x = (uintptr_t)ptr;
#define TIMER_OVERLAP(v) do { uintptr_t y = (uintptr_t)&(v); \
    if (bytes && (x <= y ? y - x < bytes : x - y < sizeof(v))) return 1; } while (0)
    TIMER_OVERLAP(rcnts); TIMER_OVERLAP(hSyncCount); TIMER_OVERLAP(hsync_steps); TIMER_OVERLAP(frame_counter);
#undef TIMER_OVERLAP
    return 0;
}
"""
out.write_text("/* Native root-counter adaptation; see prepare_counters.py and upstream.json. */\n" + text + codec)
print("Pinned root counters/raster retained; typed continuation and stopped-counter scheduling exposed")
