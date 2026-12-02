/* Exercise production scanning and launch preflight on synthetic FAT cards. */
#include "../../emu/gba/sd_fat.h"
#include "../../emu/gba/fat_wr.h"
#include "../../emu/gba/rom_archive.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static FILE *image_file;
static unsigned archive_calls;
static unsigned read_sectors(void *ctx,uint32_t lba,uint32_t count,void *buffer)
{
    (void)ctx;
    assert(!fseek(image_file,(long)lba*512,SEEK_SET));
    return (unsigned)fread(buffer,512,count,image_file);
}
static unsigned write_sectors(void *ctx,uint32_t lba,uint32_t count,const void *buffer)
{
    (void)ctx;
    assert(!fseek(image_file,(long)lba*512,SEEK_SET));
    return (unsigned)fwrite(buffer,512,count,image_file);
}
/* No archive in this fixture is eligible for any system. */
int rom_archive_list(int kind,fat_file *file,const char *exts,
                     void (*each)(void *,const char *),void *context)
{ (void)kind;(void)file;(void)exts;(void)each;(void)context;++archive_calls;return 0; }
int rom_archive_probe(int kind,fat_file *file,const char *exts,unsigned member,uint32_t *size)
{ (void)kind;(void)file;(void)exts;(void)member;(void)size;++archive_calls;return RA_ERR_DAMAGED; }
void gba_sd_legacy_begin(void) {}
void gba_sd_legacy_add(const char *name) { (void)name; }

static void put(fat_vol *volume,const char *directory,const char *name,unsigned bytes)
{
    void *data=calloc(1,bytes);
    int rc=fat_wr_mkpath(volume,directory);
    if(rc) fprintf(stderr,"mkdir %s: %d (FAT32=%d)\n",directory,rc,volume->is_fat32);
    assert(data && !rc);
    assert(!fat_wr_put(volume,directory,name,data,bytes));
    free(data);
}
int main(int argc,char **argv)
{
    assert(argc==2);
    image_file=fopen(argv[1],"r+b");assert(image_file);
    fat_vol volume;
    assert(!fat_mount(&volume,read_sectors,0));
    fat_set_writer(&volume,write_sectors);
    put(&volume,"/roms/neo","VALID.NEO",4096);
    put(&volume,"/roms/neo","LARGE.NEO",9u*1024u*1024u);
    put(&volume,"/roms/neo","TINY.NEO",32);
    put(&volume,"/roms/neo","ARCHIVE.ZIP",4096);
    put(&volume,"/roms/neo","ARCHIVE.7Z",4096);
    put(&volume,"/roms/neo","WRONG.BIN",4096);
    put(&volume,"/neo","IGNORED.NEO",4096);
    put(&volume,"/games/neo","IGNORED.NEO",4096);
    put(&volume,"/roms/gba","GBA.GBA",4096);
    put(&volume,"/roms/lynx","LYNX.LNX",4096);
    put(&volume,"/roms/pce","PCE.PCE",4096);
    put(&volume,"/roms/pcecd","CD.CUE",4096);
    gba_rom_entry entries[32];int total=0;
    int count=gba_sd_list_roms(&volume,entries,32,&total);
    assert(count==total && !archive_calls);
    unsigned seen=0,neo_count=0;
    for(int i=0;i<count;++i) {
        gba_rom_entry *entry=&entries[i];
        seen|=1u<<entry->type;
        if(entry->type!=GBA_CONSOLE_NEO) continue;
        ++neo_count;
        assert(!entry->arc && fat_name_eq(gba_sd_rom_dir(entry),"/roms/neo"));
        if(!strcmp(entry->name,"TINY")) assert(gba_rom_check(&volume,entry)==RA_ERR_DAMAGED);
        else assert(gba_rom_check(&volume,entry)==RA_OK);
        entry->arc=RA_ZIP;assert(gba_rom_check(&volume,entry)==RA_ERR_DAMAGED);
    }
#ifdef KONKR_KPA
    assert(neo_count==3 && (seen&(1u<<GBA_CONSOLE_NEO)));
#else
    assert(!neo_count && !(seen&(1u<<GBA_CONSOLE_NEO)));
#endif
    assert((seen&((1u<<GBA_CONSOLE_GBA)|(1u<<GBA_CONSOLE_LYNX)|(1u<<GBA_CONSOLE_PCE)|(1u<<GBA_CONSOLE_PCECD)))==
                 ((1u<<GBA_CONSOLE_GBA)|(1u<<GBA_CONSOLE_LYNX)|(1u<<GBA_CONSOLE_PCE)|(1u<<GBA_CONSOLE_PCECD)));
    assert(!archive_calls);
    puts("Neo Geo canonical FAT scan/preflight and existing core roster passed");
    fclose(image_file);
    return 0;
}
