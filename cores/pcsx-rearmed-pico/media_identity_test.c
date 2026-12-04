/* SPDX-License-Identifier: GPL-2.0-or-later; production FAT/parser/hash path. */
#include "blob_media.h"
#include "../../emu/gba/fat_wr.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static FILE *disk;
static unsigned ticks,abort_at,fail_reads,writes,reads;
static unsigned rd(void *ctx,uint32_t lba,uint32_t n,void *p)
{(void)ctx;++reads;if(fail_reads)return 0;assert(!fseek(disk,(long)lba*512,SEEK_SET));return (unsigned)fread(p,512,n,disk);}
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
/* Model external FAT edits only in the synthetic card, never in the hasher. */
static uint32_t link_edit(fat_vol *v,uint32_t cluster,uint32_t next,unsigned replace)
{
    uint8_t sector[512];unsigned width=v->is_fat32?4u:2u;
    uint32_t byte=cluster*width,lba=v->fat_start+byte/512u,off=byte%512u,old=0;
    assert(!v->is_exfat&&!v->fatw_dirty&&rd(NULL,lba,1,sector)==1);
    for(unsigned i=0;i<width;i++){old|=(uint32_t)sector[off+i]<<(8u*i);if(replace)sector[off+i]=(uint8_t)(next>>(8u*i));}
    if(replace){assert(wr(NULL,lba,1,sector)==1);v->fatw_valid=0;}return old;
}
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
    /* A real 8 MiB chain exposes the former per-chunk restart from cluster 2.
     * Bound actual block calls, not elapsed time or a mock implementation. */
    const uint32_t large_bytes=8u*1024u*1024u;
    uint8_t *large=calloc(1,large_bytes);assert(large);
    put(&v,"/roms/ps1","LARGE.ISO",large,large_bytes);free(large);
    unsigned before_reads=reads;
    fingerprint(&v,"/roms/ps1/LARGE.ISO",1,a);hex("LARGE",a);
    unsigned cost=reads-before_reads;
    printf("Large PS1 media block calls: %u for %u bytes\n",cost,large_bytes);fflush(stdout);
    assert(cost<=4u*(large_bytes/4096u)+256u);
    fat_file lf;assert(!fat_open(&v,"/roms/ps1/LARGE.ISO",&lf));uint32_t chain[11];chain[0]=lf.first_clus;
    for(unsigned i=1;i<11;i++){chain[i]=link_edit(&v,chain[i-1],0,0);assert(chain[i]>=2&&chain[i]-2<v.total_clusters);}
    /* Swap nodes 1 and 9 of the real allocated chain across hash windows.
     * All bytes are still zero; geometry/content and the digest stay equal. */
    assert(link_edit(&v,chain[0],chain[9],1)==chain[1]);
    assert(link_edit(&v,chain[9],chain[2],1)==chain[10]);
    assert(link_edit(&v,chain[8],chain[1],1)==chain[9]);
    assert(link_edit(&v,chain[1],chain[10],1)==chain[2]);
    fingerprint(&v,"/roms/ps1/LARGE.ISO",1,b);assert(!memcmp(a,b,32));
    assert(link_edit(&v,chain[0],0,1)==chain[9]);memset(c,0xa5,sizeof c);
    assert(ps1_blob_media_identity(&v,"/roms/ps1/LARGE.ISO",1,c,tick,NULL)==PS1_ISO_IO);unchanged(c);
    assert(link_edit(&v,chain[0],chain[0],1)==0);
    assert(ps1_blob_media_identity(&v,"/roms/ps1/LARGE.ISO",1,c,tick,NULL)==PS1_ISO_IO);unchanged(c);
    puts("PS1 fragmented chain identity and truncated/self-loop failure publication passed");
    puts("PS1 media full-byte SHA-256, canonical TOC/relocation, EXE/CDDA/gap changes, read-only heartbeat/failure publication and linear chain walk passed");
    assert(!fclose(disk));return 0;
}
