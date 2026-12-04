/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ps1_cart_path.h"
#include <string.h>
static int kind(const char *s)
{
    const char *dot=strrchr(s,'.');
    if(!dot) return -1;
    if(fat_name_eq(dot,".exe")) return 0;
    if(fat_name_eq(dot,".iso") || fat_name_eq(dot,".cue")) return 1;
    return -1;
}
int ps1_cart_path(fat_vol *v,const char *dir,uint32_t first_clus,
                  uint32_t size,uint8_t ex_nofat,char *out,uint32_t cap,uint32_t *cd)
{
    static const char base[]="/roms/ps1";
    fat_dir d; fat_dirent entry; char candidate[256];
    int matches=0,selected=-1;
    if(!v || !v->mounted || !dir || !out || !cd || !cap || !size ||
       size>1024u*1024u*1024u || first_clus<2u || ex_nofat>1u ||
       !fat_name_eq(dir,base) || fat_opendir(v,base,&d)) return -1;
    while(fat_readdir(&d,&entry)) {
        int k;
        if(entry.is_dir || entry.first_clus!=first_clus || entry.size!=size ||
           entry.ex_nofat!=ex_nofat || (k=kind(entry.name))<0) continue;
        size_t n=strlen(entry.name);
        if(n>240u || n+sizeof base+1u>sizeof candidate || n+sizeof base+1u>cap ||
           (fat_name_eq(strrchr(entry.name,'.'),".cue") && size>512u*1024u)) return -2;
        if(++matches!=1) return -3;
        memcpy(candidate,base,sizeof base-1);
        candidate[sizeof base-1]='/';
        memcpy(candidate+sizeof base,entry.name,n+1);
        selected=k;
    }
    if(matches!=1) return -4;
    fat_file f;
    if(fat_open(v,candidate,&f) || f.size!=size || f.first_clus!=first_clus ||
       f.ex_nofat!=ex_nofat) return -5;
    strcpy(out,candidate); *cd=(uint32_t)selected;
    return 0;
}
