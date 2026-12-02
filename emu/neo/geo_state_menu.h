#ifndef GEO_STATE_MENU_H
#define GEO_STATE_MENU_H
#include "../gba/sd_fat.h"
struct geo_state_location { char directory[32],base[9]; uint32_t state_size; };
/* Resolve a display index using the scanner's current FAT identity. No core
 * loading or whole-ROM hashing. Actual restores remain native/identity-bound. */
int geo_state_menu_resolve(fat_vol *,const gba_rom_entry *,unsigned aes,struct geo_state_location *);
int geo_state_menu_probe(fat_vol *,const struct geo_state_location *,const char *extension);
int geo_state_menu_shot(fat_vol *,const gba_rom_entry *,unsigned aes,const char *extension);
#endif
