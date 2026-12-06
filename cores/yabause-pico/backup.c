/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "backup.h"
#include <string.h>
static const void *source;
static void *arena;
static size_t arena_bytes;
static unsigned bound,present,loaded,faulted;
int saturn_backup_bind(const void *seed,size_t bytes,void *memory,size_t span)
{
    uintptr_t a=(uintptr_t)seed,b=(uintptr_t)memory;
    if(bound || !memory || span<SATURN_BACKUP_BYTES || span>UINTPTR_MAX-b ||
       ((!seed)!=(!bytes)) || (seed && (bytes!=SATURN_BACKUP_BYTES || bytes>UINTPTR_MAX-a ||
       (a<b+span && b<a+bytes))))return -1;
    source=seed;arena=memory;arena_bytes=span;bound=1;present=seed!=0;loaded=faulted=0;return 0;
}
void saturn_backup_release(void)
{source=arena=0;arena_bytes=0;bound=present=loaded=faulted=0;}
int saturn_backup_present(void) {return (int)present;}
int saturn_backup_fault(void) {return (int)faulted;}
int SaturnOwnedBackupLoad(const char *token,void *out,uint32_t bytes)
{
    if(!present)return -1; /* Original formatter handles the absent image. */
    uintptr_t a=(uintptr_t)out,b=(uintptr_t)arena;
    if(!bound || loaded || faulted || !source || !token || strcmp(token,SATURN_BACKUP_TOKEN) ||
       !out || bytes!=SATURN_BACKUP_BYTES || a<b || a-b>arena_bytes || bytes>arena_bytes-(a-b)) {
        faulted=1;return -1;
    }
    memcpy(out,source,bytes);source=0;loaded=1;return 0;
}
