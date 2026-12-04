/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_PS1_CORE_LOADER_H
#define PICO_PS1_CORE_LOADER_H
#include "../gba/core_file.h"
#include "../../cores/pcsx-rearmed-pico/ps1_blob_abi.h"
int ps1_core_check(fat_vol *);
const struct ps1_blob_exports *ps1_core_load(fat_vol *, int *error);
#endif
