/* SPDX-License-Identifier: GPL-2.0-or-later
 * Probe-only frame observer and GPU-load fault injection. Every actual machine
 * device and lifecycle entry uses production code. */
#include "pcsx_runtime.h"
#include "pcsx_gpu.h"
#include "probe_services.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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
/* Test link only: native production objects contain no fault injection hook. */
static int fail_gpu_restore;
void pcsx_probe_gpu_restore_fail_once(void) { fail_gpu_restore = 1; }
int __real_pcsx_pico_gpu_snapshot_restore(const void *, size_t);
int __wrap_pcsx_pico_gpu_snapshot_restore(const void *buffer, size_t bytes)
{
 if (fail_gpu_restore) { fail_gpu_restore = 0; return PCSX_GPU_ENGINE; }
 return __real_pcsx_pico_gpu_snapshot_restore(buffer, bytes);
}
