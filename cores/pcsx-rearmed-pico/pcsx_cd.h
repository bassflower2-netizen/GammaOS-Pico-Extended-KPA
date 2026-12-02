/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_PCSX_CD_H
#define PICO_PCSX_CD_H
#include "../../emu/ps1/ps1_disc.h"
#include "../../emu/ps1/ps1_iso.h"
enum { PCSX_CD_OK = 0, PCSX_CD_ARGUMENT = -1, PCSX_CD_BUSY = -2, PCSX_CD_MEDIA = -3 };
/* Owned parked interpreter with open GPU/SPU required. Open validates sector 0
 * and binds one synchronous, read-only FAT data track; no CD/host I/O thread.
 * Close CD before sound/video or cold CPU/clock/HLE reset. */
int pcsx_pico_cd_open(const fat_file *file);
int pcsx_pico_cd_live(void);
int pcsx_pico_cd_close(void);
/* CheckCdrom (declared by the pinned misc.h) publishes checked ISO label/serial
 * and region for the actual controller GetID path. Probe the FAT file before
 * HLE prepare to select PAL/NTSC when auto-region is enabled; CheckCdrom never
 * retimes an open machine. Close/reopen clears identity. Unknown stays empty. */
/* Parked HLE-ready interpreter with CD/GPU/SPU open. Load SYSTEM.CNF's EXE
 * through the bounded primary ISO tree, then publish PC/GP/SP and real HLE
 * default CNF state. Returns PS1_ISO_*; failure does not publish registers.
 * A body failure destroys the load range: discard, do not resume old RAM. */
int pcsx_pico_cd_load_boot(void);
/* Bounded preparation for the pinned HLE A0 Load/LoadHeader services. Both
 * guest path and complete EXEC output must fit the first 2 MiB RAM window.
 * Copies a canonical, bounded path; no SD I/O or guest mutation here. */
int pcsx_pico_cd_guest_path(unsigned address, unsigned exec_address, unsigned exec_bytes,
	const char *directory, unsigned directory_bytes, char *out, unsigned capacity);
#endif
