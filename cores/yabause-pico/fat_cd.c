/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "fat_cd.h"
#include "cdbase.h"
#include <string.h>
static struct saturn_fat_cd selected;
static unsigned bound,present,opened,faulted,drive_status;
static int sector(u32,void *);
static int apart(const void *p,size_t n,const void *q,size_t m)
{
    uintptr_t a=(uintptr_t)p,b=(uintptr_t)q;
    return n<=UINTPTR_MAX-a && m<=UINTPTR_MAX-b && (a>=b+m || b>=a+n);
}
static int valid(const struct saturn_fat_cd *cd)
{
    return cd && cd->data.file.v && cd->data.file.v->mounted && cd->data.file.v->rd &&
        !cd->data.file.v->is_exfat && cd->data.mode==PS1_DISC_MODE1 &&
        cd->data.source_bytes==PS1_DISC_DATA_BYTES && !cd->data.first_sector &&
        cd->data.sectors && cd->data.sectors<=PS1_DISC_MAX_SECTORS &&
        cd->data.file.size%PS1_DISC_DATA_BYTES==0 &&
        cd->data.sectors==cd->data.file.size/PS1_DISC_DATA_BYTES;
}
static int path_ok(const char *path)
{
    if(!path || path[0]!='/')return 0;
    size_t n=0,start=1;
    while(n<256 && path[n])++n;
    if(n<5 || n==256)return 0;
    for(size_t i=1;i<=n;++i) {
        unsigned c=i==n?'/':(unsigned char)path[i];
        if(c=='/') {
            size_t bytes=i-start;
            if(!bytes || path[start]==' ' || path[i-1]==' ' ||
               (bytes==1 && path[start]=='.') ||
               (bytes==2 && path[start]=='.' && path[start+1]=='.'))return 0;
            start=i+1;
        } else if(c<32 || c==127 || c==':' || c=='\\' || c=='"' ||
                  c=='*' || c=='?' || c=='<' || c=='>' || c=='|')return 0;
    }
    return path[n-4]=='.' && (path[n-3]=='i'||path[n-3]=='I') &&
        (path[n-2]=='s'||path[n-2]=='S') && (path[n-1]=='o'||path[n-1]=='O');
}
int saturn_fat_cd_open(fat_vol *vol,const char *path,struct saturn_fat_cd *out)
{
    fat_file file;struct saturn_fat_cd next;uint8_t raw[PS1_DISC_SECTOR_BYTES];
    if(!vol || !vol->mounted || !vol->rd || !out ||
       ((uintptr_t)out%__alignof__(*out)) || !apart(out,sizeof(*out),vol,sizeof(*vol)) ||
       !path_ok(path))return PS1_DISC_ARGUMENT;
    if(vol->is_exfat)return PS1_DISC_FORMAT;
    if(fat_open(vol,path,&file))return PS1_DISC_IO;
    memset(&next,0,sizeof next);
    int rc=ps1_disc_open_cooked(&file,0,file.size/PS1_DISC_DATA_BYTES,&next.data);
    if(rc)return rc;
    rc=ps1_disc_read(&next.data,0,raw,sizeof raw);
    if(rc)return rc;
    if(memcmp(raw+16,"SEGA SEGASATURN",15))return PS1_DISC_FORMAT;
    *out=next;return 0;
}
int saturn_fat_cd_bind(const struct saturn_fat_cd *cd)
{
    if(bound)return -1;
    if(cd && !valid(cd))return -1;
    memset(&selected,0,sizeof selected);
    if(cd)selected=*cd;
    bound=1;present=cd!=0;opened=faulted=drive_status=0;return 0;
}
void saturn_fat_cd_release(void)
{memset(&selected,0,sizeof selected);bound=present=opened=faulted=drive_status=0;}
int saturn_fat_cd_present(void) {return (int)present;}
int saturn_fat_cd_fault(void) {return (int)faulted;}
int saturn_fat_cd_lba(uint32_t lba)
{return present && lba<selected.data.sectors;}
int saturn_fat_cd_disjoint(const void *p,size_t n)
{
    return apart(p,n,&selected,sizeof selected) && (!present ||
        apart(p,n,selected.data.file.v,sizeof(*selected.data.file.v)));
}
static int init(const char *path)
{
    if(!bound || !present || path || !valid(&selected))return -1;
    opened=1;drive_status=0;
    uint8_t raw[SATURN_CD_FRAME_BYTES];
    if(!sector(150,raw)){opened=0;return -1;}
    return 0;
}
static void deinit(void) {opened=0;}
static int status(void) {return opened && !faulted?(int)drive_status:CDCORE_NODISC;}
static void set_status(int value) {if(value>=0 && value<=CDCORE_OPEN)drive_status=(unsigned)value;}
static s32 toc(u32 *out)
{
    if(!out || ((uintptr_t)out&3u) || status()>=CDCORE_NODISC)return 0;
    for(unsigned i=0;i<102;i++)out[i]=0xffffffffu;
    out[0]=0x41000000u|150u;out[99]=out[100]=0x41010000u;
    out[101]=0x41000000u|(selected.data.sectors+150u);return 102*4;
}
static s32 toc10(CDInterfaceToc10 *out)
{
    if(!out || status()>=CDCORE_NODISC)return 0;
    memset(out,0,102*sizeof(*out));
    for(unsigned i=0;i<4;i++){out[i].ctrladr=0x41;out[i].sec=2;}
    out[0].point=0xa0;out[1].point=0xa1;out[2].point=0xa2;out[3].point=1;
    out[0].pmin=out[1].pmin=1;out[3].psec=2;
    uint32_t fad=selected.data.sectors+150u;
    out[2].pmin=fad/4500u;out[2].psec=fad/75u%60u;out[2].pframe=fad%75u;
    return 4;
}
static int sector(u32 fad,void *out)
{
    if(!out || !saturn_fat_cd_disjoint(out,SATURN_CD_FRAME_BYTES))return 0;
    /* The pinned CD controller supplies 2448 bytes, including 96 subchannel
     * bytes. The reused codec writes exactly 2352; synthesized subchannels zero. */
    memset(out,0,SATURN_CD_FRAME_BYTES);
    if(status()>=CDCORE_NODISC || fad<150 || !saturn_fat_cd_lba(fad-150))return 0;
    int rc=ps1_disc_read(&selected.data,fad-150,out,PS1_DISC_SECTOR_BYTES);
    if(rc || (fad==150 && memcmp((uint8_t *)out+16,"SEGA SEGASATURN",15))) {
        memset(out,0,SATURN_CD_FRAME_BYTES);faulted=1;return 0;
    }
    return 1;
}
static void ahead(u32 fad) {(void)fad;}
CDInterface SaturnFatCD={SATURN_CDCORE_FAT,"Owned read-only FAT Mode-1 CD",
    init,deinit,status,toc,toc10,sector,ahead,set_status};
