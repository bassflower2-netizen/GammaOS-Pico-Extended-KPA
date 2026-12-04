/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Production scanner, real FAT16/32 reader/writer and selected-path resolver. */
#include "../../emu/gba/sd_fat.h"
#include "../../emu/gba/fat_wr.h"
#include "../../emu/gba/rom_archive.h"
#include "../../emu/ps1/ps1_cart_path.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static FILE *image;
static unsigned archives;
static unsigned rd(void *ctx,uint32_t lba,uint32_t n,void *b)
{ (void)ctx;assert(!fseek(image,(long)lba*512,SEEK_SET));return (unsigned)fread(b,512,n,image); }
static unsigned wr(void *ctx,uint32_t lba,uint32_t n,const void *b)
{ (void)ctx;assert(!fseek(image,(long)lba*512,SEEK_SET));return (unsigned)fwrite(b,512,n,image); }
int rom_archive_list(int k,fat_file *f,const char *ext,void (*each)(void *,const char *),void *c)
{ (void)k;(void)f;(void)ext;(void)each;(void)c;++archives;return 0; }
int rom_archive_probe(int k,fat_file *f,const char *ext,unsigned m,uint32_t *sz)
{ (void)k;(void)f;(void)ext;(void)m;(void)sz;++archives;return RA_ERR_DAMAGED; }
void gba_sd_legacy_begin(void) {}
void gba_sd_legacy_add(const char *n) { (void)n; }
static void put(fat_vol *v,const char *dir,const char *name,unsigned bytes)
{
    void *p=calloc(1,bytes);assert(p);
    assert(!fat_wr_mkpath(v,dir));assert(!fat_wr_put(v,dir,name,p,bytes));free(p);
}
int main(int argc,char **argv)
{
    assert(argc==2);image=fopen(argv[1],"r+b");assert(image);
    fat_vol v;assert(!fat_mount(&v,rd,0));fat_set_writer(&v,wr);
    char long_name[204];memset(long_name,'a',199);strcpy(long_name+199,".CUE");
    put(&v,"/roms/ps1",long_name,64);
    put(&v,"/roms/ps1","Boot.EXE",4096);put(&v,"/roms/ps1","Disc.ISO",9u*1024u*1024u);
    put(&v,"/roms/ps1","Track.BIN",4096);put(&v,"/roms/ps1","Archive.ZIP",4096);
    put(&v,"/roms/ps1","Archive.7Z",4096);put(&v,"/roms/ps1","Large.CUE",512u*1024u+1u);
    put(&v,"/roms/ps1/sub","Ignored.ISO",4096);put(&v,"/ps1","Ignored.EXE",4096);
    put(&v,"/games/ps1","Ignored.ISO",4096);
    put(&v,"/roms/gba","GBA.GBA",4096);put(&v,"/roms/neo","NEO.NEO",4096);
    put(&v,"/roms/pce","PCE.PCE",4096);put(&v,"/roms/pcecd","CD.CUE",64);
    put(&v,"/roms/lynx","LYNX.LNX",4096);
    gba_rom_entry entries[32];int total=0,n=gba_sd_list_roms(&v,entries,32,&total);
    assert(n==total&&!archives);
    unsigned seen=0,count=0;
    for(int i=0;i<n;i++) {
        gba_rom_entry *r=&entries[i];seen|=1u<<r->type;
        if(r->type!=GBA_CONSOLE_PS1) continue;
        ++count;assert(!r->arc&&!gba_rom_check(&v,r));
        char path[256]="untouched";uint32_t cd=99;
        const char *dir=gba_sd_rom_dir(r);
        assert(!ps1_cart_path(&v,dir,r->first_clus,r->size,r->ex_nofat,path,sizeof path,&cd));
        if(r->size==64) {
            assert(strlen(r->name)<199 && !strcmp(path+10,long_name) && cd==1);
        } else assert(cd==(uint32_t)fat_name_eq(r->name,"Disc"));
        strcpy(path,"untouched");cd=99;
        assert(ps1_cart_path(&v,dir,r->first_clus,r->size+1,r->ex_nofat,path,sizeof path,&cd));
        assert(!strcmp(path,"untouched")&&cd==99);
        assert(ps1_cart_path(&v,dir,r->first_clus,r->size,r->ex_nofat,path,8,&cd));
        assert(!strcmp(path,"untouched")&&cd==99);
        assert(ps1_cart_path(&v,"/games/ps1",r->first_clus,r->size,r->ex_nofat,path,sizeof path,&cd));
        r->arc=RA_ZIP;assert(gba_rom_check(&v,r)==RA_ERR_DAMAGED);r->arc=0;
    }
#ifdef KONKR_KPA
    assert(count==3 && (seen&(1u<<GBA_CONSOLE_NEO)));
#else
    assert(!count && !(seen&(1u<<GBA_CONSOLE_NEO)));
#endif
    unsigned old=(1u<<GBA_CONSOLE_GBA)|(1u<<GBA_CONSOLE_PCE)|(1u<<GBA_CONSOLE_PCECD)|(1u<<GBA_CONSOLE_LYNX);
    assert((seen&old)==old&&!archives);
    fclose(image);puts("PS1 real FAT scanner/path identity, long names, bounds and old cores passed");return 0;
}
