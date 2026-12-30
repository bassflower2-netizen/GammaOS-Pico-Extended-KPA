/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "fat_cd.h"
#include "cdbase.h"
#include <string.h>
static struct saturn_fat_cd selected;
static uint64_t ip_fingerprint;
static unsigned bound,present,opened,faulted,drive_status;
static int sector(u32,void *);
static int apart(const void *p,size_t n,const void *q,size_t m)
{
    uintptr_t a=(uintptr_t)p,b=(uintptr_t)q;
    return n<=UINTPTR_MAX-a && m<=UINTPTR_MAX-b && (a>=b+m || b>=a+n);
}
static int valid(const struct saturn_fat_cd *cd)
{
    if(!cd)return 0;
    const struct ps1_media *m=&cd->media;
    fat_vol *vol=m->data.file.v;
    if(!vol || !vol->mounted || !vol->rd || vol->is_exfat ||
       !m->track_count || m->track_count>PS1_MEDIA_MAX_TRACKS ||
       !m->file_count || m->file_count>m->track_count || !m->sectors ||
       m->sectors>PS1_DISC_MAX_SECTORS || m->data.mode!=PS1_DISC_MODE1 ||
       m->data.source_bytes!=m->source[0].source_bytes ||
       m->data.file.first_clus!=m->source[0].file.first_clus ||
       m->data.file.size!=m->source[0].file.size ||
       m->data.file.ex_nofat!=m->source[0].file.ex_nofat)return 0;
    for(unsigned i=0;i<m->file_count;i++) {
        unsigned width=m->source[i].source_bytes;
        if((width!=PS1_DISC_DATA_BYTES && width!=PS1_DISC_SECTOR_BYTES) ||
           m->source[i].file.v!=vol || !m->source[i].file.size || m->source[i].file.size%width)return 0;
    }
    uint32_t position=0,previous_end=0;unsigned previous_file=0;
    for(unsigned i=0;i<m->track_count;i++) {
        unsigned file=m->track[i].file_index;
        if(file>=m->file_count)return 0;
        uint32_t width=m->source[file].source_bytes,total=m->source[file].file.size/width;
        uint32_t first=m->track[i].first_sector,start=m->track[i].start;
        uint32_t gap=m->track[i].pregap,stored=m->track[i].stored_pregap;
        if(start<position || start>m->sectors || start-position!=gap || stored>gap || stored>first ||
           !m->track[i].sectors || m->track[i].sectors>m->sectors-start || first>=total ||
           m->track[i].sectors>total-first)return 0;
        if(!i) {
            if(file || gap || stored || start || first!=m->data.first_sector ||
               m->track[i].sectors!=m->data.sectors || m->track[i].mode!=PS1_DISC_MODE1)return 0;
        } else if(m->track[i].mode!=PS1_MEDIA_AUDIO || width!=PS1_DISC_SECTOR_BYTES ||
                  (file==previous_file?first-stored!=previous_end:
                   file!=previous_file+1u || previous_end!=m->source[previous_file].file.size/m->source[previous_file].source_bytes))return 0;
        position=start+m->track[i].sectors;previous_end=first+m->track[i].sectors;previous_file=file;
    }
    return position==m->sectors && previous_file+1u==m->file_count &&
        previous_end==m->source[previous_file].file.size/m->source[previous_file].source_bytes;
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
    char ext[5];
    for(unsigned i=0;i<4;i++){unsigned c=(unsigned char)path[n-4+i];ext[i]=(char)(c>='a'&&c<='z'?c-32:c);}
    ext[4]=0;
    return !strcmp(ext,".ISO") || !strcmp(ext,".CUE") || !strcmp(ext,".BIN");
}
int saturn_fat_cd_open(fat_vol *vol,const char *path,struct saturn_fat_cd *out)
{
    fat_file file;struct saturn_fat_cd next;uint8_t raw[PS1_DISC_SECTOR_BYTES];
    if(!vol || !vol->mounted || !vol->rd || !out ||
       ((uintptr_t)out%__alignof__(*out)) || !apart(out,sizeof(*out),vol,sizeof(*vol)) ||
       !path_ok(path))return PS1_DISC_ARGUMENT;
    if(vol->is_exfat)return PS1_DISC_FORMAT;
    memset(&next,0,sizeof next);
    size_t n=strlen(path);int rc;
    if(path[n-3]=='b' || path[n-3]=='B') {
        if(fat_open(vol,path,&file))return PS1_DISC_IO;
        rc=ps1_disc_open_track(&file,0,file.size/PS1_DISC_SECTOR_BYTES,PS1_DISC_MODE1,&next.media.data);
        if(rc)return rc;
        next.media.track_count=next.media.file_count=1;
        next.media.sectors=next.media.track[0].sectors=next.media.data.sectors;
        next.media.track[0].mode=PS1_DISC_MODE1;
        next.media.source[0].file=file;next.media.source[0].source_bytes=PS1_DISC_SECTOR_BYTES;
    } else {
        rc=ps1_media_open_toc(vol,path,&next.media);
        if(rc)return rc==PS1_ISO_IO?PS1_DISC_IO:rc==PS1_ISO_ARGUMENT?PS1_DISC_ARGUMENT:PS1_DISC_FORMAT;
    }
    if(!valid(&next))return PS1_DISC_FORMAT;
    rc=ps1_disc_read(&next.media.data,0,raw,sizeof raw);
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
    ip_fingerprint=0;bound=1;present=cd!=0;opened=faulted=drive_status=0;return 0;
}
void saturn_fat_cd_release(void)
{memset(&selected,0,sizeof selected);ip_fingerprint=0;bound=present=opened=faulted=drive_status=0;}
int saturn_fat_cd_present(void) {return (int)present;}
static uint64_t id_feed_u32(uint64_t h,uint32_t v)
{for(unsigned i=0;i<4u;i++){h^=(uint8_t)(v>>(8u*i));h*=1099511628211ull;}return h;}
static uint64_t id_feed_u8(uint64_t h,uint8_t v){h^=v;h*=1099511628211ull;return h;}
int saturn_fat_cd_identity(uint64_t *out)
{
    if(!out || !bound || !present || !opened || !valid(&selected))return -1;
    const struct ps1_media *m=&selected.media;
    uint64_t h=ip_fingerprint;
    h=id_feed_u32(h,m->track_count);h=id_feed_u32(h,m->sectors);h=id_feed_u32(h,m->file_count);
    h=id_feed_u32(h,m->data.sectors);h=id_feed_u32(h,m->data.first_sector);
    h=id_feed_u32(h,m->data.mode);h=id_feed_u32(h,m->data.source_bytes);
    h=id_feed_u32(h,m->data.file.size);h=id_feed_u32(h,m->data.file.first_clus);
    h=id_feed_u8(h,m->data.file.ex_nofat);
    for(unsigned i=0;i<m->file_count;i++){
        h=id_feed_u32(h,m->source[i].source_bytes);
        h=id_feed_u32(h,m->source[i].file.size);
        h=id_feed_u32(h,m->source[i].file.first_clus);
        h=id_feed_u8(h,m->source[i].file.ex_nofat);
    }
    for(unsigned i=0;i<m->track_count;i++){
        h=id_feed_u32(h,m->track[i].start);h=id_feed_u32(h,m->track[i].sectors);
        h=id_feed_u32(h,m->track[i].mode);h=id_feed_u32(h,m->track[i].file_index);
        h=id_feed_u32(h,m->track[i].first_sector);h=id_feed_u32(h,m->track[i].pregap);
        h=id_feed_u32(h,m->track[i].stored_pregap);
    }
    *out=h;return 0;
}
int saturn_fat_cd_fault(void) {return (int)faulted;}
int saturn_fat_cd_lba(uint32_t lba)
{return present && lba<selected.media.data.sectors;}
int saturn_fat_cd_audio_lba(uint32_t lba)
{return present && lba>=selected.media.data.sectors && lba<selected.media.sectors;}
int SaturnFatCDIsAudio(u32 fad)
{return fad>=150 && saturn_fat_cd_audio_lba(fad-150);}
int saturn_fat_cd_disjoint(const void *p,size_t n)
{
    return apart(p,n,&selected,sizeof selected) && (!present ||
        apart(p,n,selected.media.data.file.v,sizeof(*selected.media.data.file.v)));
}
static int init(const char *path)
{
    if(!bound || !present || path || !valid(&selected))return -1;
    opened=1;drive_status=0;
    uint8_t raw[SATURN_CD_FRAME_BYTES];
    if(!sector(150,raw)){opened=0;return -1;}
    /* The already admitted first Mode-1 sector carries the product and
     * version fields. Bind its entire payload without any capture-time
     * media I/O. Ignore container-specific headers and ECC. */
    ip_fingerprint=UINT64_C(14695981039346656037);
    for(unsigned i=0;i<SATURN_CD_DATA_BYTES;i++)
        ip_fingerprint=id_feed_u8(ip_fingerprint,raw[16+i]);
    return 0;
}
static void deinit(void) {opened=0;}
static int status(void) {return opened && !faulted?(int)drive_status:CDCORE_NODISC;}
static void set_status(int value) {if(value>=0 && value<=CDCORE_OPEN)drive_status=(unsigned)value;}
static s32 toc(u32 *out)
{
    if(!out || ((uintptr_t)out&3u) || status()>=CDCORE_NODISC)return 0;
    for(unsigned i=0;i<102;i++)out[i]=0xffffffffu;
    const struct ps1_media *m=&selected.media;
    for(unsigned i=0;i<m->track_count;i++)out[i]=(m->track[i].mode==PS1_MEDIA_AUDIO?0x01000000u:0x41000000u)|(m->track[i].start+150u);
    unsigned last=m->track_count-1u;
    out[99]=(out[0]&0xff000000u)|0x010000u;
    out[100]=(out[last]&0xff000000u)|(m->track_count<<16);
    out[101]=(out[last]&0xff000000u)|(m->sectors+150u);return 102*4;
}
static s32 toc10(CDInterfaceToc10 *out)
{
    if(!out || status()>=CDCORE_NODISC)return 0;
    memset(out,0,102*sizeof(*out));
    const struct ps1_media *m=&selected.media;
    for(unsigned i=0;i<m->track_count+3u;i++)out[i].sec=2;
    for(unsigned i=0;i<m->track_count;i++) {
        uint32_t fad=m->track[i].start+150u;
        out[i+3].ctrladr=m->track[i].mode==PS1_MEDIA_AUDIO?0x01:0x41;
        out[i+3].point=i+1u;out[i+3].pmin=fad/4500u;out[i+3].psec=fad/75u%60u;out[i+3].pframe=fad%75u;
    }
    out[0].ctrladr=out[3].ctrladr;out[1].ctrladr=out[2].ctrladr=out[m->track_count+2u].ctrladr;
    out[0].point=0xa0;out[1].point=0xa1;out[2].point=0xa2;
    out[0].pmin=1;out[1].pmin=m->track_count;
    uint32_t fad=m->sectors+150u;
    out[2].pmin=fad/4500u;out[2].psec=fad/75u%60u;out[2].pframe=fad%75u;
    return m->track_count+3u;
}
static int sector(u32 fad,void *out)
{
    if(!out || !saturn_fat_cd_disjoint(out,SATURN_CD_FRAME_BYTES))return 0;
    /* The pinned CD controller supplies 2448 bytes, including 96 subchannel
     * bytes. The reused codec writes exactly 2352; synthesized subchannels zero. */
    memset(out,0,SATURN_CD_FRAME_BYTES);
    if(status()>=CDCORE_NODISC || fad<150 || fad-150>=selected.media.sectors)return 0;
    uint32_t lba=fad-150u;
    int rc=saturn_fat_cd_lba(lba)?ps1_disc_read(&selected.media.data,lba,out,PS1_DISC_SECTOR_BYTES):
        ps1_media_read_cdda(&selected.media,lba,out,PS1_DISC_SECTOR_BYTES);
    if(rc || (fad==150 && memcmp((uint8_t *)out+16,"SEGA SEGASATURN",15))) {
        memset(out,0,SATURN_CD_FRAME_BYTES);faulted=1;return 0;
    }
    return 1;
}
static void ahead(u32 fad) {(void)fad;}
CDInterface SaturnFatCD={SATURN_CDCORE_FAT,"Owned read-only FAT CUE/CDDA",
    init,deinit,status,toc,toc10,sector,ahead,set_status};
