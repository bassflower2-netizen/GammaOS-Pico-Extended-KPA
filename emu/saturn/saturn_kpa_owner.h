/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SATURN_KPA_OWNER_H
#define SATURN_KPA_OWNER_H
#include "../../cores/yabause-pico/image_fat.h"
#define SATURN_KPA_PATH "/cores/saturn.img"
#define SATURN_KPA_POOL (256u*1024u*1024u)
#define SATURN_KPA_IMAGE (16u*1024u*1024u)
#define SATURN_KPA_STAGING (20u*1024u*1024u)
struct saturn_kpa_memory {
    void *image;uint32_t image_bytes;
    void *staging;uint32_t staging_bytes;
    void *machine;uint32_t machine_bytes;
};
/* No writes to the reserved pool and no I/O. Output is unchanged on failure.
 * Only the boot-reserved 256 MiB span is accepted, outside all fixed LK/menu/
 * stack/archive/rewind allocations and radio/RA DMA. No fallback allocation. */
int saturn_kpa_partition(void *,uint32_t,struct saturn_kpa_memory *);
/* Common admission precedes allocator/FAT/cache access. Matching image CRC
 * comes from this build's manifest. Returned API is unseeded; the worker must
 * seed once, then begin only on memory.machine. All calls on the serialized
 * owner thread; callbacks may query but must not reenter transitions.
 * Holding the image also holds admission, including before begin and after
 * dirty/failed close. Release succeeds only after no retained core session.
 * This is KPA image ownership, not a menu/worker/game-launch API yet. */
int saturn_kpa_load(fat_vol *,uint32_t);
const struct saturn_lk_api *saturn_kpa_api(void);
int saturn_kpa_memory(struct saturn_kpa_memory *);
int saturn_kpa_release(void);
#endif
