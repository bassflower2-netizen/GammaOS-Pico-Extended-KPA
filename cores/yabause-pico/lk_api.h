/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_SATURN_LK_API_H
#define PICO_SATURN_LK_API_H
#include <stddef.h>
#include <stdint.h>
#include "fat_cd.h"
#include "bios.h"
#include "diagnostic.h"
#define SATURN_LK_MAGIC 0x53415431u
#define SATURN_LK_VERSION 2u
#define SATURN_LK_PAL 1u
#define SATURN_LK_BOOTSTRAP 2u
#define SATURN_LK_CAP_BIOS (1u<<0)
#define SATURN_LK_CAP_CD (1u<<1)
#define SATURN_LK_CAP_PADS (1u<<2)
#define SATURN_LK_CAP_BACKUP (1u<<3)
#define SATURN_LK_CAP_RTC (1u<<4)
#define SATURN_LK_CAP_TICKS (1u<<5)
#define SATURN_LK_CAP_RAM_CART (1u<<6)
#define SATURN_LK_CAP_DIAGNOSTIC (1u<<7)
#define SATURN_LK_CAP_BOOTSTRAP (1u<<8)
#define SATURN_LK_CAP_RESET (1u<<9)
#define SATURN_LK_CAP_CAPTURE (1u<<10)
#define SATURN_LK_CAPTURE_MAX (16u*1024u*1024u)
#define SATURN_LK_CAP_TRUSTED_RESTORE (1u<<11)
#define SATURN_LK_CAPABILITIES 0xfffu
/* Capabilities: owned BIOS, FAT CD/CDDA, digital pads, backup RAM, UTC RTC,
 * monotonic time, RAM cartridge, diagnostics and original-code bring-up.
 * Retained owned-BIOS reset and internal trusted capture restore are supported.
 * No external save file is admitted by this ABI revision.
 * Query the exact table size/capabilities; older table variants refuse. */
struct saturn_lk_config {
    uint32_t size,version,pointer_bits,flags;
    uint32_t reserved[4];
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
    uint32_t cart_ram_mib,noise_seed;
    void (*diagnostic)(void *,const struct saturn_diagnostic *);
};
struct saturn_lk_api {
    uint32_t magic,version,size,pointer_bits,config_bytes,capabilities;
    uint32_t arena_min,arena_max,arena_alignment,backup_bytes;
    uint32_t fat_volume_bytes,cd_selection_bytes,bios_selection_bytes;
    int (*seed)(uint32_t);
    int (*begin)(void *,size_t,const struct saturn_lk_config *);
    int (*frame)(void);
    int (*end)(void);
    int (*retained)(void);
    int (*backup_dirty)(void);
    int (*backup_copy)(void *,size_t);
    int (*backup_flush)(void);
    int (*end_discard_backup)(void);
    int (*cd_open)(fat_vol *,const char *,struct saturn_fat_cd *);
    int (*bios_open)(fat_vol *,const char *,struct saturn_bios *);
    int (*bootstrap)(unsigned,const void *,size_t,uint32_t,uint32_t);
    int (*read32)(uint32_t,uint32_t *);
    int (*cd_read)(uint32_t,void *,size_t);
    int (*cd_audio)(uint32_t);
    int (*reset)(void);
    /* Capture and internal same-build trusted restore. */
    int (*capture_size)(void);
    int (*capture)(void *,size_t);
    /* Measure all attached media before a restorable capture or after reopen.
     * With no attached CD this succeeds immediately. A failed scan is retryable.
     * The owner must guard and retain all callbacks through return. */
    int (*measure_media)(void);
    /* Trusted stable bytes only, disjoint from machine and live metadata.
     * 0 success, -1 early reject (no mutation), -3 late/parked failure.
     * Not an arbitrary file parser; no guest frame or persistence callback. */
    int (*restore_capture)(const uint8_t *,size_t);
};
/* Bootstrap query only reads scalars/static data. Query exact version/table
 * size, verify descriptor and shared type sizes, then seed once before entry.
 * Config metadata is copied at begin; callback context and selected volumes
 * retain the documented SDK lifetimes. Do not unload while retained is true.
 * Native result codes are preserved (0, argument -1, busy -2, engine -3,
 * dirty -4, I/O -5). This C ABI still needs the flat production loader. */
const struct saturn_lk_api *saturn_lk_get_api(uint32_t,uint32_t);
#endif
