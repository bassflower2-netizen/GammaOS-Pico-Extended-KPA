/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_SATURN_BIOS_H
#define PICO_SATURN_BIOS_H
#include <stddef.h>
#include "../../emu/gba/fat_ro.h"
#define SATURN_BIOS_BYTES 0x80000u
#define SATURN_BIOS_TOKEN "GammaOS-owned-Saturn-BIOS"
enum { SATURN_BIOS_OK=0,SATURN_BIOS_ARGUMENT=-1,SATURN_BIOS_FORMAT=-2,SATURN_BIOS_IO=-3 };
struct saturn_bios {fat_file file;};
/* Canonical absolute FAT16/32 selection, exactly 512 KiB. No signature/CRC
 * guessing, OS filenames, allocation or writes. Open publishes only on success.
 * Read copies raw image bytes into disjoint caller storage, clearing the whole
 * valid output on short I/O. Argument rejection leaves output unchanged. */
int saturn_bios_open(fat_vol *,const char *,struct saturn_bios *);
int saturn_bios_read(const struct saturn_bios *,void *,size_t);
/* Internal native engine lifecycle, not overlay ABI. Bind copies metadata and
 * borrows its volume/context only during begin. Load is one-shot into the
 * admitted arena and converts to the pinned T2 bus layout in place. Successful
 * begin keeps only the owned ROM, not the FAT source or source metadata. */
int saturn_bios_bind(const struct saturn_bios *,void *,size_t);
void saturn_bios_release(void);
int saturn_bios_present(void);
int saturn_bios_fault(void);
int SaturnOwnedBiosLoad(const char *,void *,uint32_t);
#endif
