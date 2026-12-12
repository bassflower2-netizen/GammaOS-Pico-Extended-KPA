/* SPDX-License-Identifier: GPL-2.0-or-later; original fixtures only. */
#define _GNU_SOURCE
#include "image_fat.h"
#include "flat-identity.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
static struct saturn_image_fat *active;
static unsigned refusals;
static const struct saturn_lk_api *(*query)(uint32_t,uint32_t);
const struct saturn_lk_api *saturn_test_query(uint32_t version,uint32_t bytes)
{
    if(active && active->api->retained()){assert(saturn_image_fat_release(active)==-2);++refusals;}
    return query(version,bytes);
}
int saturn_api_fixture(void);
static uint32_t word(const uint8_t *p)
{return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
static void put16(uint8_t *p,uint32_t n) {p[0]=n;p[1]=n>>8;}
static void put32(uint8_t *p,uint32_t n) {put16(p,n);put16(p+2,n>>16);}
static void all(const void *p,size_t n,unsigned value)
{const uint8_t *b=p;for(size_t i=0;i<n;i++)assert(b[i]==value);}
struct disk {
    uint8_t *bytes;uint32_t sectors,fat,data,directory,end,fail_lba;
    unsigned fat32,reads,syncs,mode,withdraw;
    struct saturn_image_fat *state;
    struct saturn_image_fat_request *request;
    char *path;uint32_t entry;
    void *stage;size_t file_bytes;
};
static unsigned bread(void *context,uint32_t lba,uint32_t n,void *out)
{
    struct disk *d=context;++d->reads;
    if(d->state) {
        assert(d->state->phase==1&&!saturn_image_fat_api(d->state));
        assert(saturn_image_fat_load(d->state,(const void *)(uintptr_t)1)==-2);
        assert(saturn_image_fat_release(d->state)==-2);
    }
    if(d->withdraw){d->withdraw=0;memset(d->request,0,sizeof *d->request);d->path[0]='!';}
    if((d->fail_lba&&lba<=d->fail_lba&&n>d->fail_lba-lba)||lba>=d->sectors||n>d->sectors-lba)return 0;
    memcpy(out,d->bytes+(size_t)lba*512u,(size_t)n*512u);return n;
}
static uint32_t lba(const struct disk *d,uint32_t cluster) {return d->data+cluster-2u;}
static void link_cluster(struct disk *d,uint32_t c,uint32_t next)
{uint8_t *p=d->bytes+(size_t)d->fat*512u+c*(d->fat32?4u:2u);if(d->fat32)put32(p,next);else put16(p,next);}
static void entry(uint8_t *p,const char *name,unsigned dir,uint32_t c,uint32_t bytes)
{memcpy(p,name,11);p[11]=dir?0x10:0x20;put16(p+20,c>>16);put16(p+26,c);put32(p+28,bytes);}
static void make_disk(struct disk *d,unsigned fat32,const uint8_t *image,size_t bytes)
{
    memset(d,0,sizeof *d);d->fat32=fat32;d->file_bytes=bytes;d->entry=word(image+32);
    uint32_t clusters=fat32?65536u:8192u,reserved=fat32?32u:1u;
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
static int sync_image(void *context,void *base,size_t bytes)
{
    struct disk *d=context;++d->syncs;assert(d->state->phase==1&&!saturn_image_fat_api(d->state));
    assert(saturn_image_fat_load(d->state,(const void *)(uintptr_t)1)==-2&&saturn_image_fat_release(d->state)==-2);
    all(d->stage,d->file_bytes,0);
    if(d->mode==1)return -1;
    __builtin___clear_cache(base,(char *)base+bytes);
    if(d->mode>=2) {
        const struct saturn_lk_api *(*getter)(uint32_t,uint32_t)=(const struct saturn_lk_api *(*)(uint32_t,uint32_t))((uintptr_t)base+d->entry);
        struct saturn_lk_api *api=(void *)getter(1,sizeof *api);assert(api);
        api->frame=d->mode==2?0:(int (*)(void))(uintptr_t)1;
    }
    return 0;
}
static uint32_t hash(const struct disk *d)
{uint32_t h=2166136261u;for(size_t i=0;i<(size_t)d->sectors*512;i++)h=(h^d->bytes[i])*16777619u;return h;}
int main(int argc,char **argv)
{
    assert(argc==2);FILE *f=fopen(argv[1],"rb");assert(f&&!fseek(f,0,SEEK_END));long n=ftell(f);assert(n>=64&&!fseek(f,0,SEEK_SET));
    size_t bytes=(size_t)n;uint8_t *image=malloc(bytes),*stage=malloc(bytes+64);assert(image&&stage&&fread(image,1,bytes,f)==bytes&&!fclose(f));
    uint32_t extent=word(image+24);size_t capacity=extent+4096;
    uint8_t *exec=mmap(0,capacity,PROT_READ|PROT_WRITE|PROT_EXEC,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);assert(exec!=MAP_FAILED);
    for(unsigned fat32=0;fat32<2;fat32++) {
        struct disk d;make_disk(&d,fat32,image,bytes);uint32_t before=hash(&d);
        fat_vol volume;assert(!fat_mount(&volume,bread,&d)&&volume.is_fat32==fat32&&!volume.wr);
        struct saturn_image_fat state={0};char path[32]="/cores/saturn.img";
        struct saturn_image_fat_request original={&volume,path,stage,bytes+64,exec,capacity,SATURN_TEST_IMAGE_CRC,&d,sync_image},q;
        d.state=&state;d.stage=stage;d.path=path;d.request=&q;
        memset(exec,0xa5,capacity);memset(stage,0xa5,bytes+64);
        q=original;q.sync=0;unsigned reads=d.reads;assert(saturn_image_fat_load(&state,&q)==-1&&d.reads==reads);
        q=original;q.path="/cores/../saturn.img";assert(saturn_image_fat_load(&state,&q)==-1&&d.reads==reads);
        q=original;q.staging=exec;assert(saturn_image_fat_load(&state,&q)==-1&&d.reads==reads);
        q=original;q.volume=(void *)exec;assert(saturn_image_fat_load(&state,&q)==-1&&d.reads==reads);
        q=original;volume.is_exfat=1;assert(saturn_image_fat_load(&state,&q)==-3&&d.reads==reads);volume.is_exfat=0;
        all(exec,capacity,0xa5);all(stage,bytes+64,0xa5);
        d.fail_lba=lba(&d,9);assert(saturn_image_fat_load(&state,&q)==-5);d.fail_lba=0;
        all(exec,capacity,0xa5);all(stage,bytes,0);all(stage+bytes,64,0xa5);assert(!state.phase&&!d.syncs);
        q=original;q.identity^=1;assert(saturn_image_fat_load(&state,&q)==-1&&!d.syncs);all(exec,capacity,0xa5);all(stage,bytes,0);
        put32(d.bytes+(size_t)d.directory*512+28,(uint32_t)bytes+65);q=original;memset(stage,0xa5,bytes+64);
        assert(saturn_image_fat_load(&state,&q)==-3&&!d.syncs);all(stage,bytes+64,0xa5);
        put32(d.bytes+(size_t)d.directory*512+28,(uint32_t)bytes);
        for(unsigned mode=1;mode<=3;mode++) {
            q=original;d.mode=mode;d.syncs=0;
            assert(saturn_image_fat_load(&state,&q)==(mode==1?-5:-3));
            assert(!state.phase&&!saturn_image_fat_api(&state)&&d.syncs==1);all(exec,extent,0);all(exec+extent,4096,0xa5);all(stage,bytes,0);
        }
        q=original;d.mode=0;d.syncs=0;d.withdraw=1;
        assert(!saturn_image_fat_load(&state,&q)&&d.syncs==1&&state.phase==2&&saturn_image_fat_api(&state));
        assert(!q.volume&&path[0]=='!');all(stage,bytes,0);all(stage+bytes,64,0xa5);
        assert(saturn_image_fat_load(&state,(const void *)(uintptr_t)1)==-2);
        query=(const struct saturn_lk_api *(*)(uint32_t,uint32_t))state.image.query;active=&state;
        d.state=0;reads=d.reads;memset(&volume,0,sizeof volume);memset(stage,0,bytes); /* FAT source withdrawn */
        unsigned previous_refusals=refusals;
        assert(!saturn_api_fixture()&&d.reads==reads&&refusals>previous_refusals);active=0;
        assert(!saturn_image_fat_release(&state)&&!state.phase&&!saturn_image_fat_api(&state));
        assert(saturn_image_fat_release(&state)==-1);all(exec+extent,4096,0xa5);assert(hash(&d)==before);
        free(d.bytes);
    }
    assert(!munmap(exec,capacity));free(image);free(stage);
    puts("Saturn real fragmented FAT16/FAT32 flat loading: request/source withdrawal, short-read/identity/alias/path/cache/descriptor rejection, staging cleanup, sync-before-query, live-session release refusal and original SH-2 API execution passed");return 0;
}
