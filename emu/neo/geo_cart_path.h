#ifndef LK_GEO_CART_PATH_H
#define LK_GEO_CART_PATH_H
#include "../gba/fat_ro.h"
/* Recover the original full filename of a plain .neo cartridge, not the
 * truncated display/save key. The scanner's cluster identity is authoritative.
 * The native device currently supports only direct /roms/neo children; reject
 * other directory paths until the native pathname policy changes. */
int geo_cart_path(fat_vol *v,const char *dir,
                  uint32_t first_clus,uint32_t size,uint8_t ex_nofat,
                  char *out,uint32_t cap);
#endif
