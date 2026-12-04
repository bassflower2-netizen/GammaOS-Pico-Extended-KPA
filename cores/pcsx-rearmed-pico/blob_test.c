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
static unsigned fail_body,body_faults;
static const uint8_t *boot_ram;
static const char body_marker[]="Original overlay CD second text block";
static unsigned rd(void *ctx,uint32_t lba,uint32_t n,void *p)
{
    ++reads;
    if(api) {
        assert(api->close(1)==PS1_BLOB_BUSY);
        assert(api->open_cd(NULL,NULL,NULL,NULL,0,0)==PS1_BLOB_BUSY);
    }
    FILE *f=ctx;
    unsigned done=fseek(f,(long)lba*512,SEEK_SET)?0:(unsigned)fread(p,512,n,f);
    if(fail_body && done==n) for(unsigned i=0;i+sizeof(body_marker)<=n*512u;i++)
        if(!memcmp((const uint8_t *)p+i,body_marker,sizeof(body_marker))) {
            /* The first text block has already reached owned guest RAM. */
            assert(boot_ram && boot_ram[0]==0x80 && boot_ram[1]==0x1f && boot_ram[2]==0x08 && boot_ram[3]==0x3c);
            ++body_faults;return 0;
        }
    return done;
}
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
static void dual(uint8_t *p,uint32_t v,unsigned n)
{ for(unsigned i=0;i<n;i++) {p[i]=(uint8_t)(v>>(8u*i));p[n+i]=(uint8_t)(v>>(8u*(n-1-i)));} }
static unsigned entry(uint8_t *p,const char *name,unsigned len,unsigned lba,unsigned bytes,int dir)
{
    unsigned n=33u+len+!(len&1u);memset(p,0,n);p[0]=n;
    dual(p+2,lba,4);dual(p+10,bytes,4);p[25]=dir?2:0;dual(p+28,1,2);p[32]=len;memcpy(p+33,name,len);return n;
}
static void cd_fixture(fat_vol *v,const uint8_t *exe,unsigned bytes)
{
    /* Original minimal primary ISO tree, CNF and generated MIPS/ADPCM EXE. */
    enum {SECTORS=32,ROOT=20,CNF=21,EXE=22};
    static const char config[]="TCB=4\nEVENT=10\nSTACK=801F0000\nBOOT=cdrom:\\FLAT.EXE;1\n";
    uint8_t *iso=calloc(SECTORS,2048),*raw=calloc(SECTORS,2352);assert(iso&&raw&&bytes==6144);
    uint8_t *p=iso+16*2048;p[0]=1;memcpy(p+1,"CD001",5);p[6]=1;
    dual(p+80,SECTORS,4);dual(p+120,1,2);dual(p+124,1,2);dual(p+128,2048,2);p[881]=1;
    entry(p+156,"\0",1,ROOT,2048,1);
    p=iso+17*2048;p[0]=255;memcpy(p+1,"CD001",5);p[6]=1;
    p=iso+ROOT*2048;unsigned n=entry(p,"\0",1,ROOT,2048,1);
    n+=entry(p+n,"\1",1,ROOT,2048,1);n+=entry(p+n,"SYSTEM.CNF;1",12,CNF,sizeof(config)-1,0);
    entry(p+n,"FLAT.EXE;1",10,EXE,bytes,0);
    memcpy(iso+CNF*2048,config,sizeof(config)-1);memcpy(iso+EXE*2048,exe,bytes);
    assert(!fat_wr_put(v,"/roms/ps1","BOOT.ISO",iso,SECTORS*2048));
    static const char cooked_cue[]="FILE \"BOOT.ISO\" BINARY\n TRACK 01 MODE1/2048\n INDEX 01 00:00:00\n";
    assert(!fat_wr_put(v,"/roms/ps1","BOOT.CUE",cooked_cue,sizeof(cooked_cue)-1));
    for(unsigned mode=1;mode<=2;mode++) {
        memset(raw,0,SECTORS*2352);
        for(unsigned i=0;i<SECTORS;i++) {
            p=raw+i*2352;memset(p+1,255,10);p[13]=2;p[14]=(i/10u)*16u+i%10u;p[15]=mode;
            if(mode==2)p[18]=p[22]=8;
            memcpy(p+(mode==1?16:24),iso+i*2048,2048);
        }
        assert(!fat_wr_put(v,"/roms/ps1",mode==1?"MODE1.BIN":"MODE2.BIN",raw,SECTORS*2352));
        static const char mode1_cue[]="FILE \"MODE1.BIN\" BINARY\n TRACK 01 MODE1/2352\n INDEX 01 00:00:00\n";
        if(mode==1)assert(!fat_wr_put(v,"/roms/ps1","MODE1.CUE",mode1_cue,sizeof(mode1_cue)-1));
    }
    iso[16*2048+1]='X';assert(!fat_wr_put(v,"/roms/ps1","BAD.ISO",iso,SECTORS*2048));
    static const char missing_cue[]="FILE \"MISSING.BIN\" BINARY\n TRACK 01 MODE2/2352\n INDEX 01 00:00:00\n";
    assert(!fat_wr_put(v,"/roms/ps1","MISSING.CUE",missing_cue,sizeof(missing_cue)-1));
    free(iso);free(raw);
}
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
    memcpy(data+4096,body_marker,sizeof(body_marker));cd_fixture(v,data,sizeof(data));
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
    assert(!fat_wr_mkpath(&v,"/cores"));
    /* Old ABI images cannot be admitted with a missing CD function slot. */
    put32((uint8_t *)blob+4,1);
    assert(!fat_wr_put(&v,"/cores","pcsx-pico.blob",blob,(uint32_t)bytes));
    assert(ps1_core_check(&v)==CORE_FILE_HEADER);
    put32((uint8_t *)blob+4,PS1_BLOB_VERSION);
    assert(!fat_wr_put(&v,"/cores","pcsx-pico.blob",blob,(uint32_t)bytes));free(blob);
    assert(ps1_core_check(NULL)==CORE_FILE_NO_CARD);
    void *slot=mmap((void *)(uintptr_t)PS1_BLOB_VMA,PS1_BLOB_SLOT_BYTES,PROT_READ|PROT_WRITE|PROT_EXEC,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    assert(slot==(void *)(uintptr_t)PS1_BLOB_VMA);int error=-1;
    api=ps1_core_load(&v,&error);assert(api&&error==0);
#endif
    assert(api->magic==PS1_BLOB_MAGIC&&api->version==PS1_BLOB_VERSION&&api->size==sizeof(*api)&&api->open_cd);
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
    assert(api->open_cd(&v,"/roms/ps1/BOOT.ISO",&bad,&av,0,0)==PS1_BLOB_ARGUMENT);
    assert(api->open_cd(&v,"/roms/ps1/BOOT.ISO",&m,&av,2,0)==PS1_BLOB_ARGUMENT);
    assert(api->open_cd(&v,"/roms/ps1/missing.iso",&m,&av,0,0)==PS1_BLOB_ARGUMENT);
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
    const char *selected[]={"BOOT.ISO","BOOT.CUE","MODE1.CUE","MODE2.BIN"};
    for(unsigned pal=0;pal<2;pal++) {
        assert(api->open_cd(&v,"/roms/ps1/BAD.ISO",&m,&av,pal,pal)==PS1_BLOB_ENGINE);
        assert(api->open_cd(&v,"/roms/ps1/MISSING.CUE",&m,&av,pal,pal)==PS1_BLOB_ENGINE);
        fail_body=1;boot_ram=(const uint8_t *)m.cpu+0x10000;
        assert(api->open_cd(&v,"/roms/ps1/BOOT.ISO",&m,&av,pal,pal)==PS1_BLOB_ENGINE);
        fail_body=0;boot_ram=NULL;
        assert(body_faults==pal+1 && api->frame(0,0)==PS1_BLOB_ARGUMENT && !api->close(0));
        for(unsigned i=0;i<r.cpu;i++)assert(!((uint8_t *)m.cpu)[i]);
        for(unsigned s=0;s<sizeof(selected)/sizeof(selected[0]);s++) {
            char path[64];assert(snprintf(path,sizeof(path),"/roms/ps1/%s",selected[s])>0);
            unsigned before_v=videos,before_s=samples,before_n=nonzero,before_g=green;
            assert(!api->open_cd(&v,path,&m,&av,pal,pal));
            assert(api->open_cd(&v,path,&m,&av,pal,pal)==PS1_BLOB_BUSY);
            assert(api->open_exe(&v,"/roms/ps1/FLAT.EXE",&m,&av,pal,pal)==PS1_BLOB_BUSY);
            for(unsigned i=0;i<3;i++)assert(!api->frame(0x4018,0x2020));
            assert(videos>before_v && samples>before_s && nonzero>before_n && green>before_g);
            assert(!api->close(0)&&!api->close(0)&&api->frame(0,0)==PS1_BLOB_ARGUMENT);
            for(unsigned i=0;i<r.cpu;i++)assert(!((uint8_t *)m.cpu)[i]);
        }
    }
    assert(writes==frozen_writes);
    printf("PS1 overlay selected ISO/cooked-CUE/raw1-CUE/raw2 PAL/NTSC ROM boot/frame/PCM/partial-read cold cleanup passed: boots=8 faults=%u video=%u samples=%u nonzero=%u green=%u reads=%u\n",body_faults,videos,samples,nonzero,green,reads);
    for(unsigned i=0;i<4;i++) { free(raw[i]); }
    free(heap_raw);assert(!fclose(disk));
    return 0;
}
