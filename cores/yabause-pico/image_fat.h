/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_SATURN_IMAGE_FAT_H
#define PICO_SATURN_IMAGE_FAT_H
#include "image.h"
#include "lk_api.h"
struct saturn_image_fat {
    unsigned phase; /* zero-initialize; loader owns all fields thereafter */
    struct saturn_image image;
    const struct saturn_lk_api *api;
};
struct saturn_image_fat_request {
    fat_vol *volume;
    const char *path;
    void *staging;size_t staging_bytes;
    void *executable;size_t executable_bytes;
    uint32_t identity;
    void *context;
    int (*sync)(void *,void *,size_t);
};
/* Read-only FAT16/32, exact build identity and disjoint caller storage. All
 * request/path metadata is copied before I/O. Volume/card/context stay valid
 * through return; successful image/API do not retain those FAT borrows.
 * Staging is cleared after any attempted payload read. Before verified copying,
 * executable bytes stay unchanged. A cache/query failure after copying clears
 * the written image and publishes no API. sync must synchronize data and
 * instruction caches before returning zero. The query stays unseeded: caller
 * validates/uses the returned table and seeds once before machine begin.
 * Ready/loading objects refuse reload/reentry. Release refuses retained core
 * sessions; successful release retires metadata, leaving image storage to the
 * caller. It must not be overwritten/freed until that release succeeds.
 * Returns 0, argument -1, busy -2, format/descriptor -3, I/O/cache -5.
 * The caller serializes threads; phase guards callback reentry.
 * No common KPA admission or physical executable-slot allocation is implied. */
int saturn_image_fat_load(struct saturn_image_fat *,const struct saturn_image_fat_request *);
const struct saturn_lk_api *saturn_image_fat_api(const struct saturn_image_fat *);
int saturn_image_fat_release(struct saturn_image_fat *);
#endif
