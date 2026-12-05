/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Actual profile service and FAT16/32 writer, including failed publication. */
#include "../../emu/ps1/ps1_resume_profile.c"
#include <assert.h>
#include <stdio.h>
static FILE *image;
static unsigned fail_writes,short_reads;
static unsigned rd(void *ctx,uint32_t lba,uint32_t n,void *b)
{ (void)ctx;if(short_reads)return 0;assert(!fseek(image,(long)lba*512,SEEK_SET));return (unsigned)fread(b,512,n,image); }
static unsigned wr(void *ctx,uint32_t lba,uint32_t n,const void *b)
{ (void)ctx;if(fail_writes)return 0;assert(!fseek(image,(long)lba*512,SEEK_SET));return (unsigned)fwrite(b,512,n,image); }
static const char selected[]="/roms/ps1/Original game.CUE";
static void check(fat_vol *v,const char *path,int expected)
{
    struct ps1_resume_profile out={17,18,19};
    assert(ps1_resume_profile_read(v,path,&out)==expected);
    if(expected)assert(out.region==17&&out.fractional==18&&out.card_enabled==19);
}
int main(int argc,char **argv)
{
    assert(argc==2);image=fopen(argv[1],"r+b");assert(image);
    fat_vol v;assert(!fat_mount(&v,rd,0));fat_set_writer(&v,wr);
    check(&v,selected,PS1_BLOB_IO);
    for(unsigned flags=0;flags<16;flags++) {
        struct ps1_resume_profile in={flags&1u,(flags>>1)&1u,flags>>2},out={0};
        assert(!ps1_resume_profile_write(&v,selected,&in));
        assert(!ps1_resume_profile_read(&v,selected,&out)&&!memcmp(&in,&out,sizeof in));
    }
    /* A different selection cannot inherit launch options even on the same
     * shared cards. Long direct-child paths remain bounded and supported. */
    check(&v,"/roms/ps1/Other.CUE",PS1_BLOB_IO);
    char longest[256];memcpy(longest,"/roms/ps1/",10);memset(longest+10,'X',241);memcpy(longest+251,".cue",5);
    struct ps1_resume_profile p={1,1,3},out;
    assert(!ps1_resume_profile_write(&v,longest,&p));assert(!ps1_resume_profile_read(&v,longest,&out));
    const char *invalid[]={"","/games/ps1/Game.cue","/roms/ps1/","/roms/ps1/..","/roms/ps1/../Game.cue","/roms/ps1/sub/Game.cue","/roms/ps1/sub\\Game.cue"};
    for(unsigned i=0;i<sizeof invalid/sizeof invalid[0];i++) {
        check(&v,invalid[i],PS1_BLOB_ARGUMENT);
        assert(ps1_resume_profile_write(&v,invalid[i],&p)==PS1_BLOB_ARGUMENT);
    }
    char overlong[257];memset(overlong,'X',sizeof overlong);memcpy(overlong,"/roms/ps1/",10);overlong[256]=0;
    check(&v,overlong,PS1_BLOB_ARGUMENT);
    fail_writes=1;p=(struct ps1_resume_profile){0,0,0};
    assert(ps1_resume_profile_write(&v,selected,&p)==PS1_BLOB_IO);
    assert(ps1_resume_profile_clear(&v,selected)==PS1_BLOB_IO);
    fail_writes=0;assert(!ps1_resume_profile_read(&v,selected,&out)&&out.region==1&&out.fractional==1&&out.card_enabled==3);
    p.card_enabled=4;assert(ps1_resume_profile_write(&v,selected,&p)==PS1_BLOB_ARGUMENT);
    p.card_enabled=3;p.region=2;assert(ps1_resume_profile_write(&v,selected,&p)==PS1_BLOB_ARGUMENT);
    p.region=1;p.fractional=2;assert(ps1_resume_profile_write(&v,selected,&p)==PS1_BLOB_ARGUMENT);
    p.fractional=1;short_reads=1;check(&v,selected,PS1_BLOB_IO);short_reads=0;
    char directory[96],path[112];uint8_t hash[32],record[PROFILE_BYTES],good[PROFILE_BYTES];
    assert(!target(&v,selected,directory,hash));snprintf(path,sizeof path,"%s/PROFILE.DAT",directory);
    fat_file file;assert(!fat_open(&v,path,&file));assert(fat_read(&file,0,good,sizeof good)==sizeof good);
    for(unsigned damage=0;damage<9;damage++) {
        memcpy(record,good,sizeof record);
        if(damage==0)record[0]^=1;
        if(damage==1)put(record+8,95);
        if(damage==2)put(record+12,PS1_BLOB_VERSION-1);
        if(damage==3)put(record+16,2);
        if(damage==4)put(record+20,2);
        if(damage==5)put(record+24,4);
        if(damage==6)put(record+28,1);
        if(damage==7)record[32]^=1;
        /* Repaired public hashes cannot authorize invalid options/key/ABI. */
        memset(record+64,0,32);digest(record,sizeof record,hash);memcpy(record+64,hash,32);
        if(damage==8)record[64]^=1;
        assert(!fat_wr_put(&v,directory,"PROFILE.DAT",record,sizeof record));check(&v,selected,PS1_BLOB_CHANGED);
    }
    assert(!fat_wr_put(&v,directory,"PROFILE.DAT",good,sizeof good-1));check(&v,selected,PS1_BLOB_CHANGED);
    assert(!ps1_resume_profile_write(&v,selected,&p));assert(!ps1_resume_profile_clear(&v,selected));
    check(&v,selected,PS1_BLOB_CHANGED); /* tombstone cannot be resumed */
    assert(!ps1_resume_profile_read(&v,longest,&out));
    /* No state, card or manual slot payload was created by this service. */
    assert(fat_open(&v,"/saves/ps1/CARD1.MCD",&file));assert(fat_open(&v,"/saves/ps1/EXPORT.PS1",&file));
    fclose(image);puts("PS1 actual FAT profile bounds, all options, selection/hash binding, failed-write preservation and discard tombstone passed");return 0;
}
