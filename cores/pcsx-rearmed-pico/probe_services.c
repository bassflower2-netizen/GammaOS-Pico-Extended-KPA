/* SPDX-License-Identifier: GPL-2.0-or-later
 * Probe-only forbidden real-BIOS bypass/desktop cleanup providers. Every actual
 * machine device uses production code; frame counts observe the runtime API. */
#include "pcsx_runtime.h"
#include "probe_services.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void unavailable(void)
{
 fputs("Unbound PS1 real-BIOS bypass/desktop cleanup reached in probe\n", stderr);
 abort();
}
int BiosBootBypass(void) { unavailable(); return 0; }
void MiscShutdown(void) { unavailable(); }
struct pcsx_probe_frames pcsx_probe_frame_counts;
static void frame_notice(void *ctx, unsigned frame, unsigned cycle)
{
 (void)ctx; (void)frame; (void)cycle;
 pcsx_probe_frame_counts.updates++;
}
void pcsx_probe_allow_frames(int allow)
{
 memset(&pcsx_probe_frame_counts, 0, sizeof(pcsx_probe_frame_counts));
 assert(!pcsx_pico_runtime_close());
 if (allow) assert(!pcsx_pico_runtime_open(frame_notice, NULL, NULL));
}
