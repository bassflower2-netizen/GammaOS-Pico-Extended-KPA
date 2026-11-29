#include "geo_cart_path.h"
#include <string.h>
static int extension(const char *s)
{
    const char *dot=strrchr(s,'.');
    return dot&&fat_name_eq(dot,".neo");
}
int geo_cart_path(fat_vol *v,const char *dir,
                  uint32_t first_clus,uint32_t size,uint8_t ex_nofat,
                  char *out,uint32_t cap)
{
    static const char base[]="/roms/neo";
    fat_dir d;fat_dirent entry;
    if(!v||!v->mounted||!dir||!out||!cap||size<4096u||first_clus<2u||
       ex_nofat>1u||!fat_name_eq(dir,base)||fat_opendir(v,base,&d))return -1;
    char candidate[256];
    int matches=0;
    while(fat_readdir(&d,&entry)){
        if(entry.is_dir||entry.first_clus!=first_clus||entry.size!=size||
           entry.ex_nofat!=ex_nofat||!extension(entry.name))continue;
        size_t n=strlen(entry.name);
        /* Native file open accepts 240-byte components. */
        if(n<5u||n>240u||n+sizeof base+1u>sizeof candidate||n+sizeof base+1u>cap)return -2;
        if(++matches!=1)return -3; /* ambiguous directory identity */
        memcpy(candidate,base,sizeof base-1);
        candidate[sizeof base-1]='/';
        memcpy(candidate+sizeof base,entry.name,n+1);
    }
    if(matches!=1)return -4;
    fat_file f;
    if(fat_open(v,candidate,&f)||f.size!=size||f.first_clus!=first_clus||
       f.ex_nofat!=ex_nofat)return -5;
    strcpy(out,candidate);
    return 0;
}
