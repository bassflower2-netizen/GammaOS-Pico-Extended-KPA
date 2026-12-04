/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Admit the packager's actual basename through the production FAT loader.
 * Header fixture only: never map or execute it on the host. Native CI runs
 * the actual packaged overlay separately through the same admission path. */
#include "../../emu/ps1/ps1_core_loader.h"
#include "../../emu/gba/fat_wr.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned read_sectors(void *ctx,uint32_t lba,uint32_t n,void *buffer)
{
    FILE *f=ctx;assert(!fseek(f,(long)lba*512,SEEK_SET));
    return (unsigned)fread(buffer,512,n,f);
}
static unsigned write_sectors(void *ctx,uint32_t lba,uint32_t n,const void *buffer)
{
    FILE *f=ctx;assert(!fseek(f,(long)lba*512,SEEK_SET));
    return (unsigned)fwrite(buffer,512,n,f);
}
int main(int argc,char **argv)
{
    assert(argc==3);
    const char *leaf=strrchr(argv[2],'/');leaf=leaf?leaf+1:argv[2];
    assert(*leaf && strlen(leaf)<=240 && strcmp(leaf,"pcsx-pico.blob"));
    FILE *core=fopen(argv[2],"rb");assert(core);
    assert(!fseek(core,0,SEEK_END));long end=ftell(core);assert(end>=20 && end<=0x1000000);
    rewind(core);uint8_t *bytes=malloc((size_t)end);assert(bytes);
    assert(fread(bytes,1,(size_t)end,core)==(size_t)end && !fclose(core));
    FILE *disk=fopen(argv[1],"r+b");assert(disk);
    fat_vol v;assert(!fat_mount(&v,read_sectors,disk));fat_set_writer(&v,write_sectors);
    assert(ps1_core_check(&v)==CORE_FILE_MISSING);
    assert(!fat_wr_mkpath(&v,"/cores"));
    uint8_t version[4];memcpy(version,bytes+4,4);
    bytes[4]=4;bytes[5]=bytes[6]=bytes[7]=0;
    assert(!fat_wr_put(&v,"/cores","pcsx-pico.blob",bytes,(uint32_t)end));
    int rc=ps1_core_check(&v);
    if(rc!=CORE_FILE_MISSING) fprintf(stderr,"PS1 loader searched legacy alias instead of the packaged file: result=%d\n",rc);
    assert(rc==CORE_FILE_MISSING);
    assert(!fat_wr_put(&v,"/cores",leaf,bytes,(uint32_t)end));
    assert(ps1_core_check(&v)==CORE_FILE_HEADER);
    for(unsigned old=5;old<=6;old++) {
        bytes[4]=(uint8_t)old;
        assert(!fat_wr_put(&v,"/cores",leaf,bytes,(uint32_t)end));
        assert(ps1_core_check(&v)==CORE_FILE_HEADER);
    }
    memcpy(bytes+4,version,4);
    assert(!fat_wr_put(&v,"/cores",leaf,bytes,(uint32_t)end));
    assert(ps1_core_check(&v)==CORE_FILE_OK);
    free(bytes);assert(!fclose(disk));
    puts("PS1 generated SD package admitted by production FAT loader; legacy decoy ignored; old ABI rejected");
    return 0;
}
