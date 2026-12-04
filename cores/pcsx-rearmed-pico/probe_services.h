/* SPDX-License-Identifier: GPL-2.0-or-later; test providers only. */
#ifndef PICO_PCSX_PROBE_SERVICES_H
#define PICO_PCSX_PROBE_SERVICES_H
struct pcsx_probe_frames {
	unsigned updates;
};
extern struct pcsx_probe_frames pcsx_probe_frame_counts;
void pcsx_probe_allow_frames(int allow);
void pcsx_probe_gpu_restore_fail_once(void);
#endif
