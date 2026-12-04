/* SPDX-License-Identifier: GPL-2.0-or-later; ARM32 soft-float overlay ABI. */
#ifndef PICO_PS1_BLOB_ABI_H
#define PICO_PS1_BLOB_ABI_H
#include <stdint.h>
#define PS1_BLOB_MAGIC 0x31585350u /* PSX1 */
#define PS1_BLOB_VERSION 2u
#define PS1_BLOB_VMA 0x4f000000u
#define PS1_BLOB_SLOT_BYTES 0x01000000u
enum { PS1_BLOB_OK = 0, PS1_BLOB_ARGUMENT = -1, PS1_BLOB_BUSY = -2, PS1_BLOB_ENGINE = -3 };
struct ps1_blob_host {
    uint32_t size; void *context;
    void (*fatal)(void *, int32_t); /* must not return */
    int32_t (*log)(void *, int32_t, const void *, uint32_t);
    int32_t (*put)(void *volume, const char *, const char *, const void *, uint32_t);
    int32_t (*mkpath)(void *volume, const char *);
};
struct ps1_blob_requirements { uint32_t size, cpu, spu, gpu, font, heap_min; };
struct ps1_blob_memory {
    uint32_t size;
    void *cpu; uint32_t cpu_bytes;
    void *spu; uint32_t spu_bytes;
    void *gpu; uint32_t gpu_bytes;
    void *font; uint32_t font_bytes;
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
/* Version 2 adds selected .iso/.bin/.cue HLE ROM boot to direct EXE/AV frames.
 * Region is explicit (0 NTSC, 1 PAL); no live clock/region switching occurs.
 * Cards, reset and persistent states are not yet exposed by this boundary.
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
};
typedef const struct ps1_blob_exports *(*ps1_blob_entry_fn)(void);
const struct ps1_blob_exports *ps1_blob_entry(void);
#endif
