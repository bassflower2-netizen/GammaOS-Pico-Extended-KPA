/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "saturn_kpa_owner.h"
#include "../ayaneo_rewind.h"
#include "../gba/emu_ownership.h"
#include "../gba/core_file.h"
#include <platform/pico_bt.h>
#include <string.h>
static struct {
    unsigned busy,held;
    void *base;
    struct saturn_kpa_memory memory;
    struct saturn_image_fat module;
} owned;
static int span(const void *p,size_t n)
{return p && n<=((uintptr_t)-1)-(uintptr_t)p;}
static int apart(const void *p,size_t n,const void *q,size_t m)
{return (uintptr_t)p>=(uintptr_t)q+m || (uintptr_t)q>=(uintptr_t)p+n;}
int saturn_kpa_partition(void *base,uint32_t bytes,struct saturn_kpa_memory *out)
{
    if(bytes!=SATURN_KPA_POOL || !span(base,bytes) || ((uintptr_t)base&(SATURN_IMAGE_ALIGN-1u)) ||
       !span(out,sizeof *out) || (uintptr_t)out%__alignof__(*out) || !apart(base,bytes,out,sizeof *out) ||
       !apart(base,bytes,(const void *)(uintptr_t)0x40000000u,0x23600000u) ||
       !apart(base,bytes,(const void *)(uintptr_t)BT_EMI_PA,PICO_NET_MEM_END-BT_EMI_PA))return -1;
    unsigned char *p=base;
    *out=(struct saturn_kpa_memory){p,SATURN_KPA_IMAGE,p+SATURN_KPA_IMAGE,SATURN_KPA_STAGING,
        p+SATURN_KPA_IMAGE+SATURN_KPA_STAGING,bytes-SATURN_KPA_IMAGE-SATURN_KPA_STAGING};return 0;
}
static int sync_image(void *context,void *base,size_t bytes)
{
    (void)context;
    if(!owned.busy || !owned.held || base!=owned.memory.image || !bytes || bytes>owned.memory.image_bytes)return -1;
    return core_file_sync_code(base,(uint32_t)bytes);
}
static void release_owner(void)
{
    memset(&owned.module,0,sizeof owned.module);memset(&owned.memory,0,sizeof owned.memory);
    owned.base=0;owned.held=0;emu_core_release(EMU_CORE_SATURN);
}
int saturn_kpa_load(fat_vol *volume,uint32_t identity)
{
    if(owned.busy || owned.held)return -2;
    if(!span(volume,sizeof *volume) || (uintptr_t)volume%__alignof__(*volume))return -1;
    owned.busy=1;
    if(!emu_core_acquire(EMU_CORE_SATURN)){owned.busy=0;return -2;}
    owned.held=1;unsigned capacity=0;void *base=ayaneo_extended_arena_reserve(&capacity);
    int rc=-1;
    if(saturn_kpa_partition(base,capacity,&owned.memory) ||
       !apart(base,capacity,&owned,sizeof owned) || !apart(base,capacity,volume,sizeof *volume) ||
       (volume->ctx && (!span(volume->ctx,1) || !apart(base,capacity,volume->ctx,1))))goto fail;
    owned.base=base;
    struct saturn_image_fat_request request={volume,SATURN_KPA_PATH,
        owned.memory.staging,owned.memory.staging_bytes,owned.memory.image,owned.memory.image_bytes,
        identity,0,sync_image};
    rc=saturn_image_fat_load(&owned.module,&request);
    if(!rc){owned.busy=0;return 0;}
fail:
    release_owner();owned.busy=0;return rc;
}
const struct saturn_lk_api *saturn_kpa_api(void)
{return !owned.busy && owned.held?saturn_image_fat_api(&owned.module):0;}
int saturn_kpa_memory(struct saturn_kpa_memory *out)
{
    if(owned.busy)return -2;
    if(!saturn_kpa_api() || !span(out,sizeof *out) || (uintptr_t)out%__alignof__(*out) ||
       !apart(out,sizeof *out,&owned,sizeof owned) || !apart(out,sizeof *out,owned.base,SATURN_KPA_POOL))return -1;
    *out=owned.memory;return 0;
}
int saturn_kpa_release(void)
{
    if(owned.busy)return -2;
    if(!owned.held)return -1;
    owned.busy=1;int rc=saturn_image_fat_release(&owned.module);
    if(!rc)release_owner();
    owned.busy=0;return rc;
}
