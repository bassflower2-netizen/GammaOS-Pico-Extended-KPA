/* SPDX-License-Identifier: GPL-2.0-or-later; production FAT/parser/hash path. */
#include "blob_media.h"
#include "../../emu/gba/fat_wr.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static FILE *disk;
static unsigned ticks,abort_at,fail_reads,writes;
static unsigned rd(void *ctx,uint32_t lba,uint32_t n,void *p)
{(void)ctx;if(fail_reads)return 0;assert(!fseek(disk,(long)lba*512,SEEK_SET));return (unsigned)fread(p,512,n,disk);}
static unsigned wr(void *ctx,uint32_t lba,uint32_t n,const void *p)
{(void)ctx;++writes;assert(!fseek(disk,(long)lba*512,SEEK_SET));return (unsigned)fwrite(p,512,n,disk);}
static int tick(void *ctx) {(void)ctx;++ticks;return abort_at && ticks>=abort_at;}
static void put(fat_vol *v,const char *dir,const char *name,const void *p,uint32_t n)
{assert(!fat_wr_mkpath(v,dir)&&!fat_wr_put(v,dir,name,p,n));}
static void word(uint8_t *p,uint32_t n) {for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(n>>(8*i));}
static void unchanged(const uint8_t *p) {for(unsigned i=0;i<32;i++)assert(p[i]==0xa5);}
static void fingerprint(fat_vol *v,const char *path,unsigned cd,uint8_t out[32])
{unsigned before=writes;ticks=0;assert(!ps1_blob_media_identity(v,path,cd,out,tick,NULL));assert(ticks>1&&before==writes);}
static void hex(const char *label,const uint8_t *p)
{printf("%s=",label);for(unsigned i=0;i<32;i++)printf("%02x",p[i]);putchar('\n');}
int main(int argc,char **argv)
{
    assert(argc==2);disk=fopen(argv[1],"r+b");assert(disk);
    fat_vol v;assert(!fat_mount(&v,rd,NULL));fat_set_writer(&v,wr);
    uint8_t data[6*2048]={0},music[2*2352],exe[2048+16]={0};memset(music,0x3c,sizeof music);
    memcpy(exe,"PS-X EXE",8);word(exe+0x10,0x80010000);word(exe+0x18,0x80010000);word(exe+0x1c,16);
    for(unsigned i=0;i<16;i++)exe[2048+i]=(uint8_t)i;
    put(&v,"/roms/ps1","DATA.ISO",data,sizeof data);put(&v,"/roms/ps1","MUSIC.BIN",music,sizeof music);
    put(&v,"/roms/ps1","TEST.EXE",exe,sizeof exe);
    static const char single[]="FILE \"DATA.ISO\" BINARY\nTRACK 01 MODE1/2048\nINDEX 01 00:00:00\n";
    static const char mixed[]="FILE \"DATA.ISO\" BINARY\nTRACK 01 MODE1/2048\nINDEX 01 00:00:00\nFILE \"MUSIC.BIN\" BINARY\nTRACK 02 AUDIO\nPREGAP 00:00:01\nINDEX 01 00:00:00\n";
    put(&v,"/roms/ps1","SINGLE.CUE",single,sizeof single-1);put(&v,"/roms/ps1","MIXED.CUE",mixed,sizeof mixed-1);
    uint8_t a[32],b[32],c[32];fingerprint(&v,"/roms/ps1/DATA.ISO",1,a);hex("ISO",a);
    fingerprint(&v,"/roms/ps1/SINGLE.CUE",1,b);assert(!memcmp(a,b,32));
    fingerprint(&v,"/roms/ps1/TEST.EXE",0,b);hex("EXE",b);
    exe[sizeof exe-1]^=1;put(&v,"/roms/ps1","TEST.EXE",exe,sizeof exe);
    fingerprint(&v,"/roms/ps1/TEST.EXE",0,c);assert(memcmp(b,c,32));
    fingerprint(&v,"/roms/ps1/MIXED.CUE",1,a);
    put(&v,"/roms/ps1/moved","DATA.ISO",data,sizeof data);put(&v,"/roms/ps1/moved","MUSIC.BIN",music,sizeof music);
    char comments[512];snprintf(comments,sizeof comments,"REM metadata and path are not media bytes\nTITLE \"Different\"\n%s",mixed);
    put(&v,"/roms/ps1/moved","RENAMED.CUE",comments,(uint32_t)strlen(comments));
    fingerprint(&v,"/roms/ps1/moved/RENAMED.CUE",1,b);assert(!memcmp(a,b,32));
    music[sizeof music-1]^=1;put(&v,"/roms/ps1","MUSIC.BIN",music,sizeof music);
    fingerprint(&v,"/roms/ps1/MIXED.CUE",1,b);assert(memcmp(a,b,32));
    music[sizeof music-1]^=1;put(&v,"/roms/ps1","MUSIC.BIN",music,sizeof music);
    strcpy(comments,mixed);char *gap=strstr(comments,"PREGAP 00:00:01");assert(gap);gap[14]='2';
    put(&v,"/roms/ps1","MIXED.CUE",comments,(uint32_t)strlen(comments));
    fingerprint(&v,"/roms/ps1/MIXED.CUE",1,b);assert(memcmp(a,b,32));
    memset(c,0xa5,sizeof c);fail_reads=1;assert(ps1_blob_media_identity(&v,"/roms/ps1/MIXED.CUE",1,c,tick,NULL)==PS1_ISO_IO);fail_reads=0;unchanged(c);
    ticks=0;abort_at=2;assert(ps1_blob_media_identity(&v,"/roms/ps1/DATA.ISO",1,c,tick,NULL)==PS1_ISO_IO);abort_at=0;unchanged(c);
    assert(ps1_blob_media_identity(&v,"/roms/ps1/DATA.ISO",2,c,tick,NULL)==PS1_ISO_ARGUMENT);unchanged(c);
    puts("PS1 media full-byte SHA-256, canonical TOC/relocation, EXE/CDDA/gap changes, read-only heartbeat/failure publication passed");
    assert(!fclose(disk));return 0;
}
