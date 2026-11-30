#ifndef LK_GEO_HOST_H
#define LK_GEO_HOST_H
#include "geo_session.h"
/* Platform-facing entry point. The caller must already own a mapped,
 * exclusive arena and the emulator overlay, with all other cores parked.
 * Run frames/reset/save/load using geo_session_* on the same thread.
 * Call geo_lk_end before releasing either memory range. */
int geo_lk_begin(fat_vol *,const char *,uint32_t,void *,uint32_t);
/* Menu-facing variant: pass the scanner's directory and FAT identity.
 * Same exclusive arena/overlay contract; -6 denotes a stale selection. */
int geo_lk_begin_selected(fat_vol *,const char *,uint32_t,uint32_t,uint8_t,
                          uint32_t,void *,uint32_t);
/* Checked menu entry; caller still owns arena and overlay and parks workers. */
int geo_lk_begin_selected_checked(fat_vol *,const char *,uint32_t,uint32_t,uint8_t,
                          uint32_t,void *,uint32_t,const struct geo_session_range *,uint32_t);
void geo_lk_end(void);
#endif
