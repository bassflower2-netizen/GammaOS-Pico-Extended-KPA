#ifndef GEO_SD_RUN_H
#define GEO_SD_RUN_H
#include "../gba/sd_fat.h"
/* Synchronous frontend entry. mode 0 is MVS, mode 1 is AES. */
void geo_sd_session(fat_vol *,const gba_rom_entry *,unsigned);
#endif
