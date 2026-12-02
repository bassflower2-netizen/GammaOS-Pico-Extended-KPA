#ifndef GEO_SD_SAVE_H
#define GEO_SD_SAVE_H
#include "../../emu/gba/fat_ro.h"
#include "geo_blob_abi.h"
struct geo_sd_index { uint64_t key; uint32_t state_size; };
/* Small, mode-specific display index. The engine still hashes the cartridge
 * independently at launch; this index is never authority for state restore. */
int geo_sd_index_put(fat_vol *,const char *cart,unsigned aes,uint64_t key,uint32_t state_size);
int geo_sd_index_get(fat_vol *,const char *cart,unsigned aes,struct geo_sd_index *);
/* Exact native directory and 8.3 file name; output unchanged on invalid slot. */
int geo_sd_save_paths(uint64_t,unsigned aes,int slot,char dir[32],char name[13]);
/* Caller supplies a stable cartridge identity, not a ROM filename.
 * slot -1 = persistent RAM, 0..9 = separate state slots,
 * GEO_SAVE_SUSPEND = automatic suspend (.SUS), isolated from both.
 * Return 0 on success, -1 invalid argument/no volume, -2 unavailable
 * or wrong size, -3 storage I/O failure. Discard read buffer on failure. */
int geo_sd_save_put(fat_vol *v,uint64_t key,unsigned aes,int slot,const void *buf,uint32_t len);
int geo_sd_save_get(fat_vol *v,uint64_t key,unsigned aes,int slot,void *buf,uint32_t len);
#endif
