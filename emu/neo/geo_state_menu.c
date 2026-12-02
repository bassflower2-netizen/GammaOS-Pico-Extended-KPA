#include "geo_state_menu.h"
#include "geo_cart_path.h"
#include "../../cores/geolith-pico/sd_save.h"
#include "../gba/pico_state_shot.h"
#include <string.h>
static int valid_extension(const char *s)
{
    return s&&(!strcmp(s,"sus")||(s[0]=='s'&&s[1]=='t'&&s[2]>='0'&&s[2]<='9'&&!s[3]));
}
static int hex_digit(char c) { return (c>='0'&&c<='9')||(c>='A'&&c<='F'); }
static int valid_location(const struct geo_state_location *p)
{
    if(!p||!p->state_size||p->state_size>4u*1024u*1024u||p->directory[24]||p->base[8]||
       (memcmp(p->directory,"/states/neo/MVS/",16)&&memcmp(p->directory,"/states/neo/AES/",16)))return 0;
    for(unsigned i=0;i<8;i++)if(!hex_digit(p->directory[16+i])||!hex_digit(p->base[i]))return 0;
    return 1;
}
int geo_state_menu_resolve(fat_vol *v,const gba_rom_entry *rom,unsigned aes,struct geo_state_location *out)
{
    char path[256],name[13];struct geo_sd_index index;struct geo_state_location result;
    if(!rom||!out||rom->type!=GBA_CONSOLE_NEO||rom->arc||aes>1u||
       geo_cart_path(v,gba_sd_rom_dir(rom),rom->first_clus,rom->size,rom->ex_nofat,path,sizeof path)||
       geo_sd_index_get(v,path,aes,&index))return -1;
    if(geo_sd_save_paths(index.key,aes,0,result.directory,name))return -1;
    memcpy(result.base,name,8);result.base[8]=0;result.state_size=index.state_size;
    *out=result;return 0;
}
int geo_state_menu_probe(fat_vol *v,const struct geo_state_location *where,const char *extension)
{
    char path[48];fat_file file;
    if(!v||!v->mounted||!valid_location(where)||!valid_extension(extension))return 0;
    strcpy(path,where->directory);strcat(path,"/");strcat(path,where->base);
    strcat(path,".");strcat(path,extension);
    return !fat_open(v,path,&file)&&file.size==where->state_size;
}
int geo_state_menu_shot(fat_vol *v,const gba_rom_entry *rom,unsigned aes,const char *extension)
{
    struct geo_state_location where;
    if(!valid_extension(extension)||geo_state_menu_resolve(v,rom,aes,&where)||
       !geo_state_menu_probe(v,&where,extension))return -1;
    return pico_shot_save(v,where.directory,where.base,extension,0);
}
