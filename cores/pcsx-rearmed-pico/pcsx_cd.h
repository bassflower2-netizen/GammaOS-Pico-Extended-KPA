/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_PCSX_CD_H
#define PICO_PCSX_CD_H
#include "../../emu/ps1/ps1_disc.h"
#include "../../emu/ps1/ps1_iso.h"
#include "../../emu/ps1/ps1_media.h"
enum { PCSX_CD_OK = 0, PCSX_CD_ARGUMENT = -1, PCSX_CD_BUSY = -2, PCSX_CD_MEDIA = -3,
	PCSX_CD_FORMAT = -4, PCSX_CD_ENGINE = -5 };
enum { PCSX_CD_BOOT_IDLE = 0, PCSX_CD_BOOT_ARMED, PCSX_CD_BOOT_LOADING,
	PCSX_CD_BOOT_COMPLETE, PCSX_CD_BOOT_FAILED };
#define PCSX_CD_BOOT_PC 0xbfc00000u
#define PCSX_CD_BOOT_STOP 0xf1u
/* Owned parked interpreter with open GPU/SPU required. Open validates sector 0
 * and binds a synchronous read-only FAT medium; no CD/host I/O thread.
 * Close CD before sound/video or cold CPU/clock/HLE reset. */
int pcsx_pico_cd_open(const fat_file *file);
/* Selected .cue/.bin/.iso path on the same owned machine. Resolves the bounded
 * normalized MODE1/2048, raw MODE1/2352 or MODE2/2352 data track and optional
 * BINARY audio files/tracks with stored or virtual pregaps. File-local spans and the logical TOC, CDDA and
 * data slice bind to real CD/ISO
 * and ROM-bootstrap paths. No media/UI selection is performed in core code. */
int pcsx_pico_cd_open_path(fat_vol *vol, const char *path);
int pcsx_pico_cd_live(void);
int pcsx_pico_cd_busy(void);
/* Parked owned CPU and production write token: tagged adapter/cache plus the
 * actual controller, including partial FIFO/command/drive continuation. */
int pcsx_pico_cd_capture(void *token);
size_t pcsx_pico_cd_snapshot_bytes(void);
/* Pure, unaligned-safe typed inspection. No files or live state consulted. */
int pcsx_pico_cd_snapshot_check(const void *buffer, size_t bytes);
/* Pure typed inspection plus saved-CPU event context. Pending command/busy
 * state needs a CDR event unless its result IRQ blocks it until guest ACK.
 * Pending DMA3 completion delays must match the pinned word-clock geometry;
 * inactive timestamps and guest-cancelled CHCR phases remain accepted. */
int pcsx_pico_cd_snapshot_context_check(const void *buffer, size_t bytes,
	uint32_t pending, uint32_t dma_cycles);
/* Read-only live selection/geometry admission for the machine coordinator. */
int pcsx_pico_cd_snapshot_compatible(const void *buffer, size_t bytes);
struct pcsx_pico_cd_binding { uint64_t selection; uint32_t toc_crc; };
/* Caller has verified complete content/normalized-TOC identity. Inspect the
 * saved/live numeric geometry and disc ID/label, allowing only selection/FAT
 * CRC rebinding. Publish a disjoint binding plan, never mutate live CD/cache. */
int pcsx_pico_cd_snapshot_reopen_check(const void *, size_t, struct pcsx_pico_cd_binding *);
/* Same-build component only, with CPU/HW/events/SPU already restored by caller.
 * Requires the same still-open read-only medium selection and geometry/TOC.
 * No SD access, reset, callbacks, volume update or CPU/HW/event writes.
 * Reopened media and cross-session/external-file loading require the future
 * whole-machine identity/rebind coordinator; this API cannot authorize them. */
int pcsx_pico_cd_snapshot_restore(const void *buffer, size_t bytes);
int pcsx_pico_cd_overlaps(const void *ptr, size_t bytes);
int pcsx_pico_cd_close(void);
/* Checked gap before a one-based track's INDEX 01, in logical frames.
 * Zero for closed media, invalid tracks or the initial data track. The pinned
 * controller uses this for track lookup, sub-Q countdown and AutoPause. */
int pcsx_pico_cd_pregap(int track);
/* CheckCdrom (declared by the pinned misc.h) publishes checked ISO label/serial
 * and region for the actual controller GetID path. Probe the FAT file before
 * HLE prepare to select PAL/NTSC when auto-region is enabled; CheckCdrom never
 * retimes an open machine. Close/reopen clears identity. Unknown stays empty. */
/* Parked HLE-ready interpreter with CD/GPU/SPU open. Load SYSTEM.CNF's EXE
 * through the bounded primary ISO tree, then publish PC/GP/SP and real HLE
 * default CNF state. Returns PS1_ISO_*; failure does not publish registers.
 * A body failure destroys the load range: discard, do not resume old RAM. */
int pcsx_pico_cd_load_boot(void);
/* Arm the actual HLE reset-vector bootstrap on an owned HLE-ready machine.
 * Execute the interpreter, then inspect status/error before entering frames.
 * State/error reset on CD close/open; CPU stop only resets on cold prepare.
 * A failed trap parks at the immutable ROM bootstrap, even if a caller ignores
 * stop and invokes ExecuteBlock again. No retry of a partial boot is allowed. */
int pcsx_pico_cd_boot_begin(void);
int pcsx_pico_cd_boot_status(void);
int pcsx_pico_cd_boot_error(void); /* detailed PS1_ISO_* result */
void pcsx_pico_cd_boot_failed(void); /* pinned HLE trap failure hook */
/* Bounded preparation for the pinned HLE A0 Load/LoadHeader services. Both
 * guest path and complete EXEC output must fit the first 2 MiB RAM window.
 * Copies a canonical, bounded path; no SD I/O or guest mutation here. */
int pcsx_pico_cd_guest_path(unsigned address, unsigned exec_address, unsigned exec_bytes,
	const char *directory, unsigned directory_bytes, char *out, unsigned capacity);
#endif
