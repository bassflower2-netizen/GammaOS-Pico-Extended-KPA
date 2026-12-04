/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ps1_state_file.h"
#include "../../cores/pcsx-rearmed-pico/blob_hash.h"
#include <string.h>
static int range(const void *p,uint32_t n)
{return p && n && n<=(uintptr_t)-1-(uintptr_t)p;}
static int apart(const void *p,uint32_t n,const void *q,uint32_t m)
{uintptr_t a=(uintptr_t)p,b=(uintptr_t)q;return range(p,n)&&range(q,m)&&(a+n<=b||b+m<=a);}
static void put(uint8_t *p,uint32_t n)
{for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(n>>(8u*i));}
static uint32_t word(const uint8_t *p)
{return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
static int identity(const struct ps1_blob_identity *id)
{
    if(!range(id,sizeof(*id)) || ((uintptr_t)id&3u) || id->size!=sizeof(*id) ||
       id->format!=PS1_BLOB_IDENTITY_FORMAT || id->cd>1 || id->region>1 ||
       id->fractional>1 || id->card_enabled>3)return 0;
    unsigned build=0,media=0;
    for(unsigned i=0;i<32;i++){build|=id->build[i];media|=id->media[i];}
    return build&&media;
}
static void digest(const void *p,uint32_t n,uint8_t out[32])
{Ps1BlobHash h;ps1_blob_hash_init(&h);ps1_blob_hash_update(&h,p,n);memcpy(out,ps1_blob_hash_final(&h),32);}
int ps1_state_file_pack(void *destination,uint32_t capacity,const struct ps1_blob_identity *id,
                        const void *record,uint32_t bytes,uint32_t *used)
{
    if(!identity(id)||!bytes||bytes>PS1_STATE_FILE_MAX_RECORD||
       capacity<PS1_STATE_FILE_HEADER||bytes>capacity-PS1_STATE_FILE_HEADER||
       !range(destination,capacity)||!range(record,bytes)||!range(used,sizeof(*used))||
       ((uintptr_t)used&3u)||!apart(destination,capacity,record,bytes)||
       !apart(destination,capacity,id,sizeof(*id))||!apart(destination,capacity,used,sizeof(*used))||
       !apart(used,sizeof(*used),record,bytes)||!apart(used,sizeof(*used),id,sizeof(*id)))return PS1_BLOB_ARGUMENT;
    uint8_t body[32],header[PS1_STATE_FILE_HEADER]={0};digest(record,bytes,body);
    memcpy(header,"PS1STATE",8);put(header+8,1);put(header+12,PS1_STATE_FILE_HEADER);
    put(header+16,PS1_STATE_FILE_HEADER+bytes);put(header+20,bytes);put(header+24,PS1_BLOB_VERSION);
    put(header+28,id->cd);put(header+32,id->region);put(header+36,id->fractional);
    put(header+40,id->card_enabled);put(header+44,id->format);
    memcpy(header+48,id->build,32);memcpy(header+80,id->media,32);memcpy(header+112,body,32);
    digest(header,sizeof(header),body);memcpy(header+144,body,32);
    memcpy(destination,header,sizeof(header));memcpy((uint8_t *)destination+sizeof(header),record,bytes);
    *used=PS1_STATE_FILE_HEADER+bytes;return 0;
}
int ps1_state_file_check(const void *image,uint32_t bytes,const struct ps1_blob_identity *id,uint32_t record_bytes)
{
    if(!identity(id)||!range(image,bytes)||!record_bytes||record_bytes>PS1_STATE_FILE_MAX_RECORD||
       bytes!=PS1_STATE_FILE_HEADER+record_bytes||!apart(image,bytes,id,sizeof(*id)))return PS1_BLOB_ARGUMENT;
    const uint8_t *p=image;uint8_t header[PS1_STATE_FILE_HEADER],hash[32];
    if(memcmp(p,"PS1STATE",8)||word(p+8)!=1||word(p+12)!=PS1_STATE_FILE_HEADER||
       word(p+16)!=bytes||word(p+20)!=record_bytes||word(p+24)!=PS1_BLOB_VERSION||
       word(p+28)!=id->cd||word(p+32)!=id->region||word(p+36)!=id->fractional||
       word(p+40)!=id->card_enabled||word(p+44)!=id->format||
       memcmp(p+48,id->build,32)||memcmp(p+80,id->media,32))return PS1_BLOB_CHANGED;
    for(unsigned i=176;i<PS1_STATE_FILE_HEADER;i++)if(p[i])return PS1_BLOB_CHANGED;
    memcpy(header,p,sizeof(header));memset(header+144,0,32);digest(header,sizeof(header),hash);
    if(memcmp(hash,p+144,32))return PS1_BLOB_CHANGED;
    digest(p+PS1_STATE_FILE_HEADER,record_bytes,hash);
    return memcmp(hash,p+112,32)?PS1_BLOB_CHANGED:0;
}
