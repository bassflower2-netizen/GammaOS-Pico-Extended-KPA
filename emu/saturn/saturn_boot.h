/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SATURN_BOOT_H
#define SATURN_BOOT_H
#include "../gba/fat_ro.h"
/* Frontend boot thread only, before rewind's first map. A bounded structural
 * ARM header check requests shared memory plus Saturn's permanent stack even
 * on a Saturn-only card. It does not load, execute or authenticate the image;
 * launch still requires exact build identity/full CRC and the owned loader. */
int saturn_boot_prepare(fat_vol *);
#endif
