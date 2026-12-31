/* SPDX-License-Identifier: GPL-2.0-or-later; original fixtures only. */
#define _GNU_SOURCE
#include "image_fat.h"
#include "flat-identity.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "image_fat_fixture.h"
static struct saturn_image_fat *active;
static unsigned refusals;
static const struct saturn_lk_api *(*query)(uint32_t,uint32_t);
const struct saturn_lk_api *saturn_test_query(uint32_t version,uint32_t bytes)
{
    if(active && active->api->retained()){assert(saturn_image_fat_release(active)==-2);++refusals;}
    return query(version,bytes);
}
int saturn_api_fixture(void);
static int sync_image(void *context,void *base,size_t bytes)
{
    struct disk *d=context;++d->syncs;assert(d->state->phase==1&&!saturn_image_fat_api(d->state));
    assert(saturn_image_fat_load(d->state,(const void *)(uintptr_t)1)==-2&&saturn_image_fat_release(d->state)==-2);
    all(d->stage,d->file_bytes,0);
    if(d->mode==1)return -1;
    __builtin___clear_cache(base,(char *)base+bytes);
    if(d->mode>=2) {
        const struct saturn_lk_api *(*getter)(uint32_t,uint32_t)=(const struct saturn_lk_api *(*)(uint32_t,uint32_t))((uintptr_t)base+d->entry);
        struct saturn_lk_api *api=(void *)getter(SATURN_LK_VERSION,sizeof *api);assert(api);
        api->frame=d->mode==2?0:(int (*)(void))(uintptr_t)1;
    }
    return 0;
}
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
