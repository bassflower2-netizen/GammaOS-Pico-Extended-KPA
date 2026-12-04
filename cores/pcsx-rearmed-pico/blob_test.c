/* SPDX-License-Identifier: GPL-2.0-or-later; Linux host of the exact native image.
 * Only the linked-host variant directly links the production machine. */
#define _GNU_SOURCE
#include "ps1_blob_abi.h"
#include "../../emu/gba/fat_wr.h"
#ifndef PS1_BLOB_LINKED
#include "../../emu/ps1/ps1_core_loader.h"
#include <sys/mman.h>
#endif
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static const struct ps1_blob_exports *api;
static unsigned reads,writes,videos,samples,nonzero,green;
static unsigned rd(void *ctx,uint32_t lba,uint32_t n,void *p)
{ ++reads; if(api)assert(api->close(1)==PS1_BLOB_BUSY); FILE *f=ctx; return fseek(f,(long)lba*512,SEEK_SET)?0:(unsigned)fread(p,512,n,f); }
static unsigned wr(void *ctx,uint32_t lba,uint32_t n,const void *p)
{ ++writes; FILE *f=ctx; return fseek(f,(long)lba*512,SEEK_SET)?0:(unsigned)fwrite(p,512,n,f); }
static void fatal(void *ctx,int32_t status) { (void)ctx; fprintf(stderr,"PS1 overlay fatal %d\n",(int)status); exit(99); }
static int32_t log_out(void *ctx,int32_t fd,const void *p,uint32_t n)
{ (void)ctx; return fd==1||fd==2?(int32_t)fwrite(p,1,n,stderr):-1; }
static void video(void *ctx,const struct ps1_blob_frame *f)
{
    (void)ctx; assert(api->close(1)==PS1_BLOB_BUSY); ++videos;
    if(f->pixels && !f->bgr24) for(unsigned y=0;y<f->h;y++) for(unsigned x=0;x<f->w;x++) {
        assert((f->h-1)*f->stride_bytes+f->w*2<=f->available);
        const uint16_t *row=(const uint16_t *)((const uint8_t *)f->pixels+y*f->stride_bytes);
        green+=(row[x]&0x7fff)==0x03e0;
    }
}
static void audio(void *ctx,const int16_t *p,uint32_t n)
{ (void)ctx; assert(api->close(1)==PS1_BLOB_BUSY); samples+=n; for(unsigned i=0;i<n*2;i++)nonzero+=p[i]!=0; }
static void put32(uint8_t *p,uint32_t v) { for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(v>>(i*8)); }
static void fixture(fat_vol *v)
{
    uint8_t data[2048+4096]={0}; unsigned n=0;
    memcpy(data,"PS-X EXE",8); put32(data+0x10,0x80010000); put32(data+0x18,0x80010000); put32(data+0x1c,4096);
#define EMIT(op) do { assert(n<1024); put32(data+2048+4*n++,(op)); } while(0)
#define WRITE(reg,val,op) do { uint32_t z=(val); EMIT(0x3c090000u|(z>>16));EMIT(0x35290000u|(z&65535));EMIT((op)|(reg)); } while(0)
    EMIT(0x3c081f80u);
    WRITE(0x1814,0x03000000u,0xad090000u); /* display enabled */
    WRITE(0x1810,0x0200ff00u,0xad090000u); WRITE(0x1810,0,0xad090000u); WRITE(0x1810,0x00f00100u,0xad090000u);
    WRITE(0x1da6,0x200,0xa5090000u); WRITE(0x1da8,0x0700,0xa5090000u);
    for(unsigned i=0;i<7;i++) WRITE(0x1da8,0x7777,0xa5090000u);
    WRITE(0x1d80,0x3fff,0xa5090000u);WRITE(0x1d82,0x3fff,0xa5090000u);
    WRITE(0x1c00,0x3fff,0xa5090000u);WRITE(0x1c02,0x1fff,0xa5090000u);
    WRITE(0x1c04,0x1000,0xa5090000u);WRITE(0x1c06,0x200,0xa5090000u);
    WRITE(0x1c08,0x000f,0xa5090000u);WRITE(0x1c0a,0x1fc0,0xa5090000u);WRITE(0x1c0e,0x200,0xa5090000u);
    WRITE(0x1daa,0xc000,0xa5090000u);WRITE(0x1d88,1,0xa5090000u);
    EMIT(0x3411beefu);EMIT(0x1000ffffu);EMIT(0);
#undef EMIT
#undef WRITE
    assert(!fat_wr_mkpath(v,"/roms/ps1")); assert(!fat_wr_put(v,"/roms/ps1","FLAT.EXE",data,sizeof(data)));
    assert(!fat_wr_put(v,"/roms/ps1","BAD.EXE",data,16));
}
static void *arena(unsigned bytes,void **allocation)
{ *allocation=malloc(bytes+128);assert(*allocation);return (void *)(((uintptr_t)*allocation+127u)&~(uintptr_t)63u); }
int main(int argc,char **argv)
{
#ifdef PS1_BLOB_LINKED
    assert(argc==2);
#else
    assert(argc==3);
#endif
    FILE *disk=fopen(argv[1],"r+b");assert(disk);fat_vol v;assert(!fat_mount(&v,rd,disk));fat_set_writer(&v,wr);
    fixture(&v);
#ifdef PS1_BLOB_LINKED
    api=ps1_blob_entry();
#else
    FILE *f=fopen(argv[2],"rb");assert(f);assert(!fseek(f,0,SEEK_END));long bytes=ftell(f);assert(bytes>20);rewind(f);
    void *blob=malloc((size_t)bytes);assert(blob&&fread(blob,1,(size_t)bytes,f)==(size_t)bytes);assert(!fclose(f));
    assert(!fat_wr_mkpath(&v,"/cores")&&!fat_wr_put(&v,"/cores","pcsx-pico.blob",blob,(uint32_t)bytes));free(blob);
    assert(ps1_core_check(NULL)==CORE_FILE_NO_CARD);
    void *slot=mmap((void *)(uintptr_t)PS1_BLOB_VMA,PS1_BLOB_SLOT_BYTES,PROT_READ|PROT_WRITE|PROT_EXEC,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    assert(slot==(void *)(uintptr_t)PS1_BLOB_VMA);int error=-1;
    api=ps1_core_load(&v,&error);assert(api&&error==0);
#endif
    assert(api->magic==PS1_BLOB_MAGIC&&api->version==1&&api->size==sizeof(*api));
    struct ps1_blob_requirements r={.size=sizeof(r)};assert(!api->requirements(&r));
    void *heap_raw,*raw[4];void *heap=arena(2*1024*1024,&heap_raw);
    const struct ps1_blob_host host={sizeof(host),NULL,fatal,log_out,NULL,NULL};
    assert(api->init((uint8_t *)heap+1,2*1024*1024,&host)==PS1_BLOB_ARGUMENT);
    assert(!api->init(heap,2*1024*1024,&host)&&api->init(heap,2*1024*1024,&host)==PS1_BLOB_BUSY);
    assert(api->requirements(heap)==PS1_BLOB_ARGUMENT);
    struct ps1_blob_memory m={.size=sizeof(m),.cpu_bytes=r.cpu,.spu_bytes=r.spu,.gpu_bytes=r.gpu,.font_bytes=r.font};
    m.cpu=arena(r.cpu,&raw[0]);m.spu=arena(r.spu,&raw[1]);m.gpu=arena(r.gpu,&raw[2]);m.font=arena(r.font,&raw[3]);
    const struct ps1_blob_av av={sizeof(av),NULL,video,audio};
    assert(api->frame(0,0)==PS1_BLOB_ARGUMENT);
    struct ps1_blob_memory bad=m;bad.gpu=m.cpu;
    assert(api->open_exe(&v,"/roms/ps1/FLAT.EXE",&bad,&av,0,0)==PS1_BLOB_ARGUMENT);
    assert(api->open_exe(&v,"/roms/ps1/missing.exe",&m,&av,0,0)==PS1_BLOB_ARGUMENT);
    assert(api->open_exe(&v,"/roms/ps1/BAD.EXE",&m,&av,0,0)==PS1_BLOB_ENGINE);
    unsigned frozen_writes=writes;
    for(unsigned pal=0;pal<2;pal++) {
        assert(!api->open_exe(&v,"/roms/ps1/FLAT.EXE",&m,&av,pal,pal));
        assert(api->open_exe(&v,"/roms/ps1/FLAT.EXE",&m,&av,pal,pal)==PS1_BLOB_BUSY);
        for(unsigned i=0;i<3;i++)assert(!api->frame(0x4018,0x2020));
        assert(!api->close(0)&&!api->close(0)&&api->frame(0,0)==PS1_BLOB_ARGUMENT);
        for(unsigned i=0;i<r.cpu;i++)assert(!((uint8_t *)m.cpu)[i]);
    }
    assert(videos>=6&&samples&&nonzero&&green&&writes==frozen_writes);
    printf("PS1 overlay HLE/EXE PAL/NTSC pixel/PCM/reentry/close/reopen passed: video=%u samples=%u nonzero=%u green=%u reads=%u\n",videos,samples,nonzero,green,reads);
    for(unsigned i=0;i<4;i++) { free(raw[i]); }
    free(heap_raw);assert(!fclose(disk));
    return 0;
}
