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
        p+SATURN_KPA_IMAGE+SATURN_KPA_STAGING,bytes-SATURN_KPA_IMAGE-SATURN_KPA_STAGING,0};return 0;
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
/* The package descriptor is deliberately a closed, bounded JSON profile.
 * CRC binds matching bytes; these metadata/hashes do not authenticate code. */
static uint32_t word(const unsigned char *p)
{return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
static void space(const unsigned char **p,const unsigned char *end)
{while(*p<end&&(**p==' '||**p=='\n'||**p=='\r'||**p=='\t'))++*p;}
static int string(const unsigned char **p,const unsigned char *end,const unsigned char **start,size_t *bytes)
{
    if(*p==end||*(*p)++!='"')return -1;
    *start=*p;
    while(*p<end&&**p!='"') {if(**p<32||**p>126||**p=='\\')return -1;++*p;}
    if(*p==end)return -1;
    *bytes=(size_t)(*p-*start);++*p;return 0;
}
static int hex(const unsigned char *p,size_t n,uint32_t *value)
{
    uint32_t v=0;
    for(size_t i=0;i<n;i++) {
        unsigned c=p[i],d=c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10u:16u;
        if(d>15)return -1;
        if(n==8)v=v*16u+d;
    }
    if(value)*value=v;
    return 0;
}
static int descriptor(const unsigned char *p,size_t n,const unsigned char *h,uint32_t bytes,uint32_t *identity)
{
    static const char *keys[]={"version","machine","pointer_bits","image_bytes","data_bytes","entry_offset","relocations",
        "identity_crc32","image_sha256","elf_sha256","api_version","path","source_sha256","upstream_commit"};
    const unsigned char *end=p+n,*s;size_t len;uint32_t seen=0,values[7]={0},crc=0;
    space(&p,end);if(p==end||*p++!='{')return -3;
    for(;;) {
        space(&p,end);if(string(&p,end,&s,&len))return -3;
        unsigned key=0;while(key<14&&(strlen(keys[key])!=len||memcmp(keys[key],s,len)))++key;
        if(key==14||(seen&(1u<<key)))return -3;
        seen|=1u<<key;space(&p,end);if(p==end||*p++!=':')return -3;space(&p,end);
        if(key<7||key==10) {
            if(p==end||*p<'0'||*p>'9')return -3;
            unsigned zero=*p=='0';uint32_t v=0;size_t digits=0;
            while(p<end&&*p>='0'&&*p<='9') {
                unsigned d=*p++-'0';if(v>(0xffffffffu-d)/10u)return -3;
                v=v*10u+d;++digits;
            }
            if(zero&&digits!=1)return -3;
            if(key<7)values[key]=v;else if(v!=SATURN_LK_VERSION)return -3;
        } else {
            if(string(&p,end,&s,&len))return -3;
            if(key==11) {if(len!=strlen(SATURN_KPA_PATH)||memcmp(s,SATURN_KPA_PATH,len))return -3;}
            else {
                size_t want=key==7?8u:key==13?40u:64u;
                if(len!=want||hex(s,len,key==7?&crc:0))return -3;
            }
        }
        space(&p,end);if(p==end)return -3;
        unsigned separator=*p++;if(separator=='}')break;if(separator!=',')return -3;
    }
    space(&p,end);
    if(p!=end||seen!=0x3fffu||memcmp(h,"SATFLAT1",8)||word(h+8)!=1||word(h+12)!=64||
       values[0]!=1||values[1]!=SATURN_IMAGE_MACHINE||values[2]!=sizeof(void *)*8u||
       values[1]!=word(h+16)||values[2]!=word(h+20)||values[3]!=word(h+24)||values[4]!=word(h+28)||
       values[5]!=word(h+32)||values[6]!=word(h+36)||crc!=word(h+48)||word(h+52)!=1||word(h+56)||word(h+60)||
       !values[3]||values[3]>SATURN_IMAGE_MAX||(values[3]&31u)||!values[4]||values[4]>values[3]||
       !values[5]||values[5]>=values[4]||!values[6]||values[6]>65536u||word(h+40)!=64||
       word(h+44)!=64u+values[6]*8u||word(h+44)>bytes||values[4]!=bytes-word(h+44))return -3;
    *identity=crc;return 0;
}
static int card_identity(fat_vol *volume,uint32_t *identity)
{
    fat_file profile,image;unsigned char header[64];unsigned char *text=owned.memory.staging;
    if(!volume->mounted||!volume->rd||volume->is_exfat)return -1;
    int rc=-5;
    if(fat_open(volume,"/cores/saturn.json",&profile))return rc;
    if(!profile.size||profile.size>1536u||profile.first_clus<2||profile.first_clus-2u>=volume->total_clusters)return -3;
    if(fat_read(&profile,0,text,profile.size)!=profile.size)goto done;
    if(fat_open(volume,SATURN_KPA_PATH,&image))goto done;
    if(image.size<64||image.size>SATURN_IMAGE_MAX+64u+65536u*8u||image.first_clus<2||image.first_clus-2u>=volume->total_clusters) {rc=-3;goto done;}
    if(fat_read(&image,0,header,sizeof header)!=sizeof header)goto done;
    rc=descriptor(text,profile.size,header,image.size,identity);
done:
    memset(text,0,1536u);return rc;
}
static int load(fat_vol *volume,uint32_t identity,unsigned from_card,const struct saturn_kpa_range *live,uint32_t count,
    int (*prepare)(void *),void *context)
{
    if(owned.busy || owned.held)return -2;
    if(!span(volume,sizeof *volume) || (uintptr_t)volume%__alignof__(*volume) || count>SATURN_KPA_LIVE_MAX ||
       (count && (!span(live,count*sizeof *live) || (uintptr_t)live%__alignof__(*live))))return -1;
    owned.busy=1;
    if(!emu_core_acquire(EMU_CORE_SATURN)){owned.busy=0;return -2;}
    owned.held=1;unsigned capacity=0;void *base=ayaneo_extended_arena_reserve(&capacity);
    int rc=-1;
    if(saturn_kpa_partition(base,capacity,&owned.memory) ||
       !apart(base,capacity,&owned,sizeof owned) || !apart(base,capacity,volume,sizeof *volume) ||
       (volume->ctx && (!span(volume->ctx,1) || !apart(base,capacity,volume->ctx,1))) ||
       (volume->rd && !apart(base,capacity,(const void *)(uintptr_t)volume->rd,1)) ||
       (volume->wr && !apart(base,capacity,(const void *)(uintptr_t)volume->wr,1)))goto fail;
    if(count && !apart(base,capacity,live,count*sizeof *live))goto fail;
    for(uint32_t i=0;i<count;i++)
        if(!live[i].bytes || !span(live[i].base,live[i].bytes) || !apart(base,capacity,live[i].base,live[i].bytes))goto fail;
    if((prepare && (!span((const void *)(uintptr_t)prepare,1) || !apart(base,capacity,(const void *)(uintptr_t)prepare,1))) ||
       (context && (!span(context,1) || !apart(base,capacity,context,1))))goto fail;
    owned.base=base;
    if(prepare && prepare(context)){rc=-5;goto fail;}
    if(from_card){rc=card_identity(volume,&identity);if(rc)goto fail;}
    struct saturn_image_fat_request request={volume,SATURN_KPA_PATH,
        owned.memory.staging,owned.memory.staging_bytes,owned.memory.image,owned.memory.image_bytes,
        identity,0,sync_image};
    rc=saturn_image_fat_load(&owned.module,&request);
    if(!rc){owned.memory.image_identity=owned.module.image.identity;owned.busy=0;return 0;}
fail:
    release_owner();owned.busy=0;return rc;
}
int saturn_kpa_load_checked(fat_vol *volume,uint32_t identity,const struct saturn_kpa_range *live,uint32_t count,
    int (*prepare)(void *),void *context)
{return load(volume,identity,0,live,count,prepare,context);}
int saturn_kpa_load_card_checked(fat_vol *volume,const struct saturn_kpa_range *live,uint32_t count,
    int (*prepare)(void *),void *context)
{return load(volume,0,1,live,count,prepare,context);}
int saturn_kpa_load(fat_vol *volume,uint32_t identity)
{return saturn_kpa_load_checked(volume,identity,0,0,0,0);}
int saturn_kpa_call(int (*operation)(void *,const struct saturn_lk_api *,const struct saturn_kpa_memory *),void *context)
{
    if(owned.busy)return -2;
    const struct saturn_lk_api *api=saturn_kpa_api();
    if(!api || !operation || !span((const void *)(uintptr_t)operation,1) ||
       !apart(owned.base,SATURN_KPA_POOL,(const void *)(uintptr_t)operation,1) ||
       (context && (!span(context,1) || !apart(owned.base,SATURN_KPA_POOL,context,1))))return -1;
    owned.busy=1;int rc=operation(context,api,&owned.memory);owned.busy=0;return rc;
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
