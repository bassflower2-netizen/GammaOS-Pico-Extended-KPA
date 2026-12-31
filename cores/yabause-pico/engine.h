/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_SATURN_ENGINE_H
#define PICO_SATURN_ENGINE_H
#include <stddef.h>
#include <stdint.h>
#include "arena.h"
#include "fat_cd.h"
#include "bios.h"
#include "rtc.h"
#include "ticks.h"
#include "pad.h"
#include "backup.h"
#include "noise.h"
#include "diagnostic.h"
#include "fault.h"
#define SATURN_ENGINE_ARENA_MIN (64u*1024u*1024u)
enum { SATURN_OK=0,SATURN_ARGUMENT=-1,SATURN_BUSY=-2,SATURN_ENGINE=-3,SATURN_DIRTY=-4,SATURN_IO=-5 };
struct saturn_engine_config {
    uint32_t size,pal,bootstrap;
    const char *disc,*bios;
    void *context;
    void (*video)(void *,const uint16_t *,unsigned,unsigned,size_t);
    size_t (*audio)(void *,const int16_t *,size_t);
    const struct saturn_fat_cd *cd;
    const struct saturn_bios *boot_rom;
    uint64_t rtc_unix_seconds;
    int (*monotonic_us)(void *,uint64_t *);
    uint32_t pad_ports;
    int (*digital_input)(void *,uint16_t [2]);
    const void *backup_ram;
    size_t backup_bytes;
    int (*save_backup)(void *,const uint8_t *,size_t);
    uint32_t cart_ram_mib;
    uint32_t noise_seed;
    void (*diagnostic)(void *,const struct saturn_diagnostic *);
};
/* Seed the module stack guard once with saturn_stack_seed before any entry.
 * Private bring-up adapter behind lk_api.h, not yet a KPA image. Interpreter, software VDP,
 * Musashi/SCSP, no worker threads or JIT. All direct core allocations use the
 * caller's aligned lifetime arena. Context/callbacks remain borrowed through
 * successful end. NULL disc/bios filenames remain required. bootstrap=1 keeps
 * the original CPU/device bring-up; bootstrap=0 requires a checked boot_rom and
 * starts the actual SH-2 ROM reset vectors. Optional cd is a checked read-only
 * FAT data/audio selection, copied at begin; its volume/card stay borrowed through
 * checked close. boot_rom metadata is copied and its volume is borrowed only
 * during begin; complete ROM bytes live in the owned arena thereafter.
 * rtc_unix_seconds seeds the UTC SMPC clock (1970..9999); successful frames
 * advance it at the actual PAL/NTSC rate, independent of OS time and timezone.
 * Optional monotonic_us uses context and is sampled at guarded begin/frame
 * entry; zero return publishes microseconds. NULL selects exact virtual time.
 * Failed/backward samples park frames until close. Pacing belongs to caller.
 * pad_ports bits 0/1 connect standard digital pads. digital_input(context,masks)
 * returns zero and supplies pressed bits once per guarded frame; NULL releases
 * all buttons. Invalid/failed input preserves both ports and parks frames until
 * close. No native input frontend, multitap or analog devices are selected.
 * Optional backup_ram is an exact raw 64 KiB image borrowed only during begin.
 * save_backup uses context, returns zero only after successful publication and
 * borrows the image only during its guarded call. Failed saves retain dirty
 * RAM/admission for retry. Normal end refuses unpersisted data; discard-end is
 * explicit. File publication and atomic replacement belong to the caller.
 * cart_ram_mib accepts 0 (none), 1 or 4 for volatile RAM expansion, allocated
 * inside the same arena. Native filename/flash/backup/modem carts reject.
 * noise_seed initializes owned SCSP modulation noise; zero selects a fixed
 * default. Reopen with the same seed rebuilds identical initialization tables.
 * This is deterministic emulator noise, not cryptographic or physical entropy.
 * Optional diagnostic uses context and borrows one bounded first-error snapshot
 * per guarded publication. It runs with admission busy, after the core call;
 * recursion is ignored. Messages are observational and do not change return codes.
 * NULL disables publication; close releases all borrowed diagnostic state.
 * BIOS compatibility, LK services and the flat production overlay are later stages.
 * Failed initialization cleans up the attempted machine and releases admission.
 * An allocator ownership fault retains its span for explicit recovery; OOM
 * alone never authorizes retaining stale private backend pointers. */
int saturn_engine_begin(void *,size_t,const struct saturn_engine_config *);
int saturn_engine_retained(void);
/* Bootstrap-only, before the first frame; big-endian SH-2 instructions in high
 * WRAM, bounded to one MiB, aligned PC and separate CPU selection. */
int saturn_engine_bootstrap(unsigned,const void *,size_t,uint32_t,uint32_t);
int saturn_engine_read32(uint32_t,uint32_t *);
/* Bootstrap-only before the first frame: one 2048-byte user sector through the
 * actual CS2 controller and owned FAT CD, into disjoint caller storage. Invalid
 * arguments do not write; a failed medium read clears output and parks frames
 * until checked close. No temporary partition block is retained on success. */
int saturn_engine_cd_read(uint32_t,void *,size_t);
/* Bootstrap-only before the first frame: queue one declared AUDIO/gap sector
 * through real CS2/SCSP. Reject data tracks and lead-out before I/O. */
int saturn_engine_cd_audio(uint32_t);
int saturn_engine_frame(void);
/* Owned-BIOS hardware reset: retain allocation, BIOS/CD, backup (including dirty
 * data), RAM-cart selection and clocks. Bootstrap/faulted sessions refuse.
 * Device/CPU work RAM resets through upstream YabauseResetNoLoad; failed reset
 * parks frames while retaining backup/close recovery. No implicit file save. */
int saturn_engine_reset(void);
/* Bounded native component capture for serialization bring-up. Returns bytes
 * or a negative status. No import/full-state guarantee or file publication. */
/* Explicit precondition for replay with media. Borrowed CD contents must
 * remain unchanged until close. Measurement can fail and be retried. */
int saturn_engine_measure_media(void);
/* Internal restore exclusively from trusted immutable same-build captures.
 * Production worker owns staging; never route an uncontrolled file here. */
int saturn_engine_restore_capture(const uint8_t *,size_t);
#ifdef SATURN_ARENA_TESTING
/* Native fault injection is not part of the production ABI. */
int saturn_engine_restore_native(const uint8_t *,size_t);
int saturn_engine_restore_short_read_test(const uint8_t *,size_t);
#endif
int saturn_engine_capture_size(void);
int saturn_engine_capture(void *,size_t);
int saturn_engine_end(void);
int saturn_engine_backup_dirty(void);
int saturn_engine_backup_copy(void *,size_t);
int saturn_engine_backup_flush(void);
int saturn_engine_end_discard_backup(void);
#endif
