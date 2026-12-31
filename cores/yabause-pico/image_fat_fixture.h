/* SPDX-License-Identifier: GPL-2.0-or-later; shared original FAT fixture. */
#ifndef SATURN_IMAGE_FAT_FIXTURE_H
#define SATURN_IMAGE_FAT_FIXTURE_H
#include "image_fat.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>
static inline uint32_t word(const uint8_t *p)
{return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
static inline void put16(uint8_t *p,uint32_t n) {p[0]=n;p[1]=n>>8;}
static inline void put32(uint8_t *p,uint32_t n) {put16(p,n);put16(p+2,n>>16);}
static inline void all(const void *p,size_t n,unsigned value)
{const uint8_t *b=p;for(size_t i=0;i<n;i++)assert(b[i]==value);}
struct disk {
    uint8_t *bytes;uint32_t sectors,fat,data,directory,end,fail_lba;
    unsigned fat32,reads,syncs,mode,withdraw;
    struct saturn_image_fat *state;
    struct saturn_image_fat_request *request;
    char *path;uint32_t entry;
    void *stage;size_t file_bytes;
    void (*on_read)(void *);void *read_context;
};
static inline unsigned bread(void *context,uint32_t lba,uint32_t n,void *out)
{
    struct disk *d=context;++d->reads;
    if(d->on_read)d->on_read(d->read_context);
    if(d->state) {
        assert(d->state->phase==1&&!saturn_image_fat_api(d->state));
        assert(saturn_image_fat_load(d->state,(const void *)(uintptr_t)1)==-2);
        assert(saturn_image_fat_release(d->state)==-2);
    }
    if(d->withdraw){d->withdraw=0;memset(d->request,0,sizeof *d->request);d->path[0]='!';}
    if((d->fail_lba&&lba<=d->fail_lba&&n>d->fail_lba-lba)||lba>=d->sectors||n>d->sectors-lba)return 0;
    memcpy(out,d->bytes+(size_t)lba*512u,(size_t)n*512u);return n;
}
static inline uint32_t lba(const struct disk *d,uint32_t cluster) {return d->data+cluster-2u;}
static inline void link_cluster(struct disk *d,uint32_t c,uint32_t next)
{uint8_t *p=d->bytes+(size_t)d->fat*512u+c*(d->fat32?4u:2u);if(d->fat32)put32(p,next);else put16(p,next);}
static inline void entry(uint8_t *p,const char *name,unsigned dir,uint32_t c,uint32_t bytes)
{memcpy(p,name,11);p[11]=dir?0x10:0x20;put16(p+20,c>>16);put16(p+26,c);put32(p+28,bytes);}
static inline void make_disk_capacity(struct disk *d,unsigned fat32,const uint8_t *image,size_t bytes,uint32_t fat16_clusters)
{
    memset(d,0,sizeof *d);d->fat32=fat32;d->file_bytes=bytes;d->entry=word(image+32);
    uint32_t clusters=fat32?65536u:fat16_clusters,reserved=fat32?32u:1u;
    uint32_t fat_sectors=((clusters+2u)*(fat32?4u:2u)+511u)/512u;
    d->fat=reserved;d->data=reserved+fat_sectors+(fat32?0u:2u);d->sectors=d->data+clusters;
    d->bytes=calloc(d->sectors,512u);assert(d->bytes);uint8_t *b=d->bytes;
    b[0]=0xeb;b[2]=0x90;put16(b+11,512);b[13]=1;put16(b+14,reserved);b[16]=1;b[21]=0xf8;put16(b+510,0xaa55);
    if(fat32){put32(b+32,d->sectors);put32(b+36,fat_sectors);put32(b+44,2);}
    else{put16(b+17,32);put16(b+19,d->sectors);put16(b+22,fat_sectors);}
    d->end=fat32?0x0fffffffu:0xffffu;link_cluster(d,0,d->end);link_cluster(d,1,d->end);
    if(fat32)link_cluster(d,2,d->end);
    uint32_t cores=fat32?3u:2u;
    link_cluster(d,cores,d->end);entry(d->bytes+(size_t)(fat32?lba(d,2):reserved+fat_sectors)*512u,"CORES      ",1,cores,0);
    d->directory=lba(d,cores);entry(d->bytes+(size_t)d->directory*512u,"SATURN  IMG",0,5,(uint32_t)bytes);
    unsigned blocks=(unsigned)((bytes+511)/512);assert(5+blocks*2<clusters);
    for(unsigned i=0;i<blocks;i++) {
        uint32_t c=5+2*i;link_cluster(d,c,i+1==blocks?d->end:c+2);
        size_t n=bytes-(size_t)i*512;if(n>512)n=512;
        memcpy(d->bytes+(size_t)lba(d,c)*512,image+(size_t)i*512,n);
    }
}
static inline void make_disk(struct disk *d,unsigned fat32,const uint8_t *image,size_t bytes)
{make_disk_capacity(d,fat32,image,bytes,8192u);}
static inline uint32_t hash(const struct disk *d)
{uint32_t h=2166136261u;for(size_t i=0;i<(size_t)d->sectors*512;i++)h=(h^d->bytes[i])*16777619u;return h;}
#endif
