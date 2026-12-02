#ifndef GEO_KPA_OWNER_H
#define GEO_KPA_OWNER_H
#include "geo_lk_host.h"

/* Runs on the Neo Geo worker. Admission excludes every other core until
 * geo_lk_end restores output and releases the lease. */
int geo_kpa_begin_selected(fat_vol *volume, const char *directory,
                          uint32_t cluster, uint32_t size,
                          uint8_t allocation_flags, uint32_t mode);
#endif
