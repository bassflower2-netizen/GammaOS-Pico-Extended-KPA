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
    uint32_t image_identity;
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
struct saturn_kpa_range {const void *base;size_t bytes;};
#define SATURN_KPA_LIVE_MAX 27u
/* Additional still-live caller spans and optional writer preparation are
 * checked under admission before any FAT/cache/image access. Preparation
 * returns zero on success; failure releases admission and returns I/O. */
int saturn_kpa_load_checked(fat_vol *,uint32_t,const struct saturn_kpa_range *,uint32_t,
    int (*prepare)(void *),void *);
/* Select the exact CRC from bounded /cores/saturn.json under the same lease,
 * after preparation; bind all layout fields to the image header before loading.
 * Malformed metadata returns -3, missing/short I/O -5. No implicit fallback. */
int saturn_kpa_load_card_checked(fat_vol *,const struct saturn_kpa_range *,uint32_t,
    int (*prepare)(void *),void *);
int saturn_kpa_load(fat_vol *,uint32_t);
/* Guard a complete synchronous module operation, including media selection
 * before core admission. Callbacks cannot release/reload the image or obtain
 * a new API while the operation runs. The callback and context exclude the
 * reserved pool and must not retain the borrowed memory view. */
int saturn_kpa_call(int (*)(void *,const struct saturn_lk_api *,const struct saturn_kpa_memory *),void *);
const struct saturn_lk_api *saturn_kpa_api(void);
int saturn_kpa_memory(struct saturn_kpa_memory *);
int saturn_kpa_release(void);
#endif
