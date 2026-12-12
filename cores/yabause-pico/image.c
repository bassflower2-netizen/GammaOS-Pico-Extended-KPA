/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "image.h"
#include <string.h>
static uint32_t word(const unsigned char *p)
{return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
static int span(const void *p,size_t n)
{return p && n<=UINTPTR_MAX-(uintptr_t)p;}
static int overlap(const void *p,size_t n,const void *q,size_t m)
{return (uintptr_t)p<(uintptr_t)q+m && (uintptr_t)q<(uintptr_t)p+n;}
static uint32_t checksum(const unsigned char *p,size_t n)
{
    uint32_t crc=UINT32_MAX;
    for(size_t i=0;i<n;i++) {
        crc^=(i>=48&&i<52)?0:p[i];
        for(unsigned j=0;j<8;j++)crc=(crc>>1)^(UINT32_C(0xedb88320)&(0u-(crc&1u)));
    }
    return ~crc;
}
int saturn_image_load(void *memory,size_t capacity,const void *source,size_t bytes,uint32_t expected,struct saturn_image *out)
{
    if(!span(memory,capacity) || ((uintptr_t)memory&(SATURN_IMAGE_ALIGN-1u)) ||
       !span(source,bytes) || bytes<64 || bytes>SATURN_IMAGE_MAX+64u+65536u*8u ||
       !span(out,sizeof *out) || (uintptr_t)out%__alignof__(*out) ||
       overlap(memory,capacity,source,bytes) || overlap(memory,capacity,out,sizeof *out) ||
       overlap(source,bytes,out,sizeof *out))return -1;
    const unsigned char *p=source;
    if(memcmp(p,"SATFLAT1",8) || word(p+8)!=1 || word(p+12)!=64 ||
       word(p+16)!=SATURN_IMAGE_MACHINE || word(p+20)!=sizeof(uintptr_t)*8u ||
       word(p+48)!=expected || word(p+52)!=1 || word(p+56) || word(p+60))return -1;
    uint32_t image=word(p+24),data=word(p+28),entry=word(p+32),count=word(p+36),records=word(p+40),payload=word(p+44);
    if(!image || image>SATURN_IMAGE_MAX || (image&31u) || image>capacity ||
       !data || data>image || !entry || entry>=data || !count || count>65536 ||
       records!=64 || payload!=64u+count*8u || payload>bytes || data!=bytes-payload ||
       checksum(p,bytes)!=expected)return -1;
    size_t width=sizeof(uintptr_t);uint32_t previous=0;
    for(uint32_t i=0;i<count;i++) {
        uint32_t target=word(p+records+i*8u),addend=word(p+records+i*8u+4u);
        if(target%width || target>data || width>data-target || addend>=image ||
           (i && (target<previous || target-previous<width)))return -1;
        previous=target;
    }
    unsigned char *dest=memory;
    memset(dest,0,image);memcpy(dest,p+payload,data);
    for(uint32_t i=0;i<count;i++) {
        uint32_t target=word(p+records+i*8u),addend=word(p+records+i*8u+4u);
        uintptr_t value=(uintptr_t)memory+addend;
        memcpy(dest+target,&value,width);
    }
    *out=(struct saturn_image){memory,image,(uintptr_t)memory+entry,expected};return 0;
}
