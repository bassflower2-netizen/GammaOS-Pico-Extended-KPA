/* SPDX-License-Identifier: GPL-2.0-or-later; ARM32 soft-float overlay ABI. */
#ifndef PICO_PS1_BLOB_ABI_H
#define PICO_PS1_BLOB_ABI_H
#include <stdint.h>
#define PS1_BLOB_MAGIC 0x31585350u /* PSX1 */
#define PS1_BLOB_VERSION 8u
#define PS1_BLOB_VMA 0x4f000000u
#define PS1_BLOB_SLOT_BYTES 0x01000000u
#define PS1_BLOB_CARD_BYTES (128u * 1024u)
#define PS1_BLOB_CARD_WORK_BYTES (2u * PS1_BLOB_CARD_BYTES)
enum { PS1_BLOB_OK = 0, PS1_BLOB_ARGUMENT = -1, PS1_BLOB_BUSY = -2, PS1_BLOB_ENGINE = -3,
    PS1_BLOB_DIRTY = -4, PS1_BLOB_IO = -5, PS1_BLOB_CARD_FORMAT = -6,
    PS1_BLOB_CHANGED = -7, PS1_BLOB_COLD = -8 };
struct ps1_blob_host {
    uint32_t size; void *context;
    void (*fatal)(void *, int32_t); /* must not return */
    /* A zero-length fd=1 write is an output-free long-I/O heartbeat. KPA
     * services its watchdog; callbacks remain synchronous and may not reenter. */
    int32_t (*log)(void *, int32_t, const void *, uint32_t);
    int32_t (*put)(void *volume, const char *, const char *, const void *, uint32_t);
    int32_t (*mkpath)(void *volume, const char *);
};
struct ps1_blob_requirements { uint32_t size, cpu, spu, gpu, font, heap_min, card_work, snapshot_min, snapshot_work; };
#define PS1_BLOB_IDENTITY_FORMAT 1u
/* Pointer-free launch metadata, not an external-state authorization token.
 * Media is the complete-content/normalized-TOC digest; build is the actual
 * object/source identity. No FAT/path, live pointer or session generation.
 * card_enabled identifies slots, not their mutable contents/revisions. */
struct ps1_blob_identity {
    uint32_t size, format, cd, region, fractional, card_enabled;
    uint8_t build[32], media[32];
};
struct ps1_blob_memory {
    uint32_t size;
    void *cpu; uint32_t cpu_bytes;
    void *spu; uint32_t spu_bytes;
    void *gpu; uint32_t gpu_bytes;
    void *font; uint32_t font_bytes;
    /* Two-bit slot masks. Enabled existing cards must read successfully before
     * machine mutation. card_create explicitly formats only those enabled slots.
     * All four fields must be zero when disabled. Otherwise retain distinct
     * 16-byte aligned CARD_WORK_BYTES storage until close, including failures. */
    void *card_work; uint32_t card_work_bytes, card_enabled, card_create;
};
struct ps1_blob_frame {
    const void *pixels;
    uint32_t available, stride_bytes, bgr24, x, y, w, h, output_w, output_h;
};
struct ps1_blob_av {
    uint32_t size; void *context;
    void (*video)(void *, const struct ps1_blob_frame *);
    void (*audio)(void *, const int16_t *, uint32_t);
};
/* Version 8 adds checked framed import and same-content reopened binding.
 * Region is explicit (0 NTSC, 1 PAL); no live clock/region switching occurs.
 * Import requires matching build/media/profile, typed record/live checks and
 * clean exact card images. It stages a capture; restore is a separate call.
 * Caller retains distinct aligned arenas, FAT volume and callback contexts.
 * Synchronous views expire on return. Reentry rejects; failed execution parks
 * until close. This is not a hardware driver or a complete KPA frontend. */
struct ps1_blob_exports {
    uint32_t magic, version, size;
    int32_t (*requirements)(struct ps1_blob_requirements *);
    int32_t (*init)(void *, uint32_t, const struct ps1_blob_host *);
    int32_t (*open_exe)(void *volume, const char *, const struct ps1_blob_memory *,
                        const struct ps1_blob_av *, uint32_t region, uint32_t fractional);
    int32_t (*frame)(uint16_t, uint16_t);
    int32_t (*close)(uint32_t discard);
    int32_t (*open_cd)(void *volume, const char *, const struct ps1_blob_memory *,
                       const struct ps1_blob_av *, uint32_t region, uint32_t fractional);
    int32_t (*card_dirty)(void); /* 0..3 mask or negative error; no disk access */
    /* Saves only a dirty enabled zero-based slot to /saves/ps1/CARD[12].MCD.
     * Copies the parked card, persists via the synchronized host writer and
     * acknowledges that revision only on success. Failure retains dirty data.
     * close(0) returns DIRTY until saved; close(1) explicitly discards changes. */
    int32_t (*card_save)(uint32_t slot);
    /* Capture leases record capacity and required work span until drop/close. Work is 64-byte
     * aligned. Only used bytes are published on success. Capture can flush AV.
     * A second capture returns BUSY: drop first. No caller-supplied identity.
     * Restore accepts only this captured record, checks its private SHA-256
     * guard and the real coordinator's preflight, and makes cards dirty.
     * No disk access, callbacks or guest execution during restore. Changed
     * bytes return CHANGED without mutation; COLD means backend failure was
     * cold-closed. ENGINE after mutation retains a failed lease: never resume.
     * Not an external-file, reopened-media or cross-build save-state loader. */
    int32_t (*snapshot_capture)(void *, uint32_t, void *, uint32_t, uint32_t *used);
    int32_t (*snapshot_restore)(void);
    int32_t (*snapshot_drop)(void);
    /* Healthy parked session only. DIRTY rejects before any mutation or I/O,
     * retaining snapshots. Otherwise cold-close and reopen the saved selection
     * under one busy interval. Read existing cards; never reuse create bits.
     * Successful close invalidates snapshots even if reopening later fails.
     * Reopen hashes all EXE/CD source bytes and normalized TOC again. A changed
     * identity returns CHANGED before new CPU/card preparation; the old session
     * is already closed and cannot resume.
     * Read/boot failure leaves the machine closed after successful cleanup;
     * incomplete cleanup retains a failed lease requiring close, never frames.
     * Does not save/discard dirty cards, run game frames or reinitialize heap. */
    int32_t (*reset)(void);
    /* Healthy parked session, disjoint caller output with size initialized.
     * No I/O, allocation, callbacks, guest execution or media rehash. Output
     * publishes only on success. Old snapshot generation fences stay private;
     * this query does not enable reopened/external record restoration. */
    int32_t (*identity)(struct ps1_blob_identity *);
    /* Copy the still-leased capture into disjoint caller storage, framed with
     * actual build/media/options and header/body SHA-256. Verify the private
     * guard and typed record before any output write. No guest/AV/disk access.
     * Failure leaves destination and *used unchanged; capture remains leased.
     * An exported record is not authority for external/reopened-media restore. */
    int32_t (*snapshot_export)(void *,uint32_t,uint32_t *used);
    /* No existing capture. Validate an exact framed file against the actual
     * open build/media/options, all typed sections and live ROM/timing/cards.
     * Dirty or exhausted card revisions refuse; enabled raw images must match.
     * Rebind private identity/CD selection/FAT CRC and live card counters into disjoint caller record
     * storage, then lease record/work and publish used only on success. No
     * guest/device/card mutation, disk access, AV, allocation or restore here.
     * Input stays unchanged. A rejected file never becomes a trusted capture;
     * destination staging may change only after all initial checks pass. */
    int32_t (*snapshot_import)(const void *,uint32_t,void *,uint32_t,void *,uint32_t,uint32_t *used);
};
typedef const struct ps1_blob_exports *(*ps1_blob_entry_fn)(void);
const struct ps1_blob_exports *ps1_blob_entry(void);
#endif
