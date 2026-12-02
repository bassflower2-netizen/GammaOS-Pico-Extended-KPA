/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_PCSX_EXE_H
#define PICO_PCSX_EXE_H
#include "../../emu/ps1/ps1_exe.h"

/* A reset/initialized, parked interpreter with its own RAM is required.
 * Does not initialize peripherals or start a frame loop. */
int pcsx_pico_load_exe(fat_file *file);
#endif
