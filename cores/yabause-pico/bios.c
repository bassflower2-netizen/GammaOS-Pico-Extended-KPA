/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "bios.h"
#include "memory.h"
#include <string.h>
static struct saturn_bios selected;
static unsigned bound,present,loaded,faulted;
static void *arena;
static size_t arena_bytes;
static int apart(const void *p,size_t n,const void *q,size_t m)
{
    uintptr_t a=(uintptr_t)p,b=(uintptr_t)q;
    return n<=UINTPTR_MAX-a && m<=UINTPTR_MAX-b && (a>=b+m || b>=a+n);
}
static int valid(const struct saturn_bios *bios)
{
    if(!bios || ((uintptr_t)bios%__alignof__(*bios)))return 0;
    fat_vol *v=bios->file.v;
    return v && !((uintptr_t)v%__alignof__(*v)) && v->mounted && v->rd && !v->is_exfat &&
        bios->file.size==SATURN_BIOS_BYTES && bios->file.first_clus>=2 &&
        bios->file.first_clus-2u<v->total_clusters;
}
static int path_ok(const char *p)
{
    if(!p || p[0]!='/')return 0;
    size_t n=0,start=1;while(n<256 && p[n])++n;
    if(n<2 || n==256)return 0;
    for(size_t i=1;i<=n;i++) {
        unsigned c=i==n?'/':(unsigned char)p[i];
        if(c=='/') {
            size_t bytes=i-start;
            if(!bytes || p[start]==' ' || p[i-1]==' ' ||
               (bytes==1 && p[start]=='.') || (bytes==2 && p[start]=='.' && p[start+1]=='.'))return 0;
            start=i+1;
        } else if(c<32 || c==127 || c==':' || c=='\\' || c=='"' ||
                  c=='*' || c=='?' || c=='<' || c=='>' || c=='|')return 0;
    }
    return 1;
}
int saturn_bios_open(fat_vol *v,const char *path,struct saturn_bios *out)
{
    struct saturn_bios next;memset(&next,0,sizeof next);
    if(!v || ((uintptr_t)v%__alignof__(*v)) || !v->mounted || !v->rd ||
       !out || ((uintptr_t)out%__alignof__(*out)) || !apart(out,sizeof(*out),v,sizeof(*v)) ||
       !path_ok(path))return SATURN_BIOS_ARGUMENT;
    if(v->is_exfat)return SATURN_BIOS_FORMAT;
    if(fat_open(v,path,&next.file))return SATURN_BIOS_IO;
    if(!valid(&next))return SATURN_BIOS_FORMAT;
    *out=next;return 0;
}
int saturn_bios_read(const struct saturn_bios *bios,void *out,size_t bytes)
{
    if(!valid(bios) || !out || bytes!=SATURN_BIOS_BYTES ||
       !apart(out,bytes,bios,sizeof(*bios)) || !apart(out,bytes,bios->file.v,sizeof(*bios->file.v)))return SATURN_BIOS_ARGUMENT;
    fat_file file=bios->file;
    if(fat_read(&file,0,out,SATURN_BIOS_BYTES)!=SATURN_BIOS_BYTES) {
        memset(out,0,bytes);return SATURN_BIOS_IO;
    }
    return 0;
}
int saturn_bios_bind(const struct saturn_bios *bios,void *memory,size_t bytes)
{
    if(bound || !memory || bytes<SATURN_BIOS_BYTES || bytes>UINTPTR_MAX-(uintptr_t)memory)return -1;
    if(bios) {
        if(((uintptr_t)bios%__alignof__(*bios)) || !apart(memory,bytes,bios,sizeof(*bios)))return -1;
        fat_vol *v=bios->file.v;
        if(!v || ((uintptr_t)v%__alignof__(*v)) || !apart(memory,bytes,v,sizeof(*v)) ||
           !valid(bios) || (v->ctx && !apart(memory,bytes,v->ctx,1)))return -1;
    }
    memset(&selected,0,sizeof selected);if(bios)selected=*bios;
    bound=1;present=bios!=0;loaded=faulted=0;arena=memory;arena_bytes=bytes;return 0;
}
void saturn_bios_release(void)
{memset(&selected,0,sizeof selected);bound=present=loaded=faulted=0;arena=0;arena_bytes=0;}
int saturn_bios_present(void) {return (int)present;}
int saturn_bios_fault(void) {return (int)faulted;}
int SaturnOwnedBiosLoad(const char *token,void *out,uint32_t bytes)
{
    uintptr_t a=(uintptr_t)out,b=(uintptr_t)arena;
    if(!bound || !present || loaded || faulted || !token || strcmp(token,SATURN_BIOS_TOKEN) ||
       !out || (a&3u) || bytes!=SATURN_BIOS_BYTES || a<b || a-b>arena_bytes || bytes>arena_bytes-(a-b))return -1;
    int rc=saturn_bios_read(&selected,out,bytes);
    /* No FAT pointer may be consulted during ROM execution or retained reset. */
    memset(&selected,0,sizeof selected);
    if(rc){faulted=1;return -1;}
    uint8_t *p=out;
    for(uint32_t i=0;i<bytes;i+=2) {
        uint8_t first=p[i],second=p[i+1];
        T2WriteByte(p,i,first);T2WriteByte(p,i+1,second);
    }
    loaded=1;return 0;
}
