/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "saturn_state_file.h"
#include "../../cores/yabause-pico/state_envelope.h"
#include "../../cores/yabause-pico/state_crc.h"
#include "../gba/fat_wr.h"
#include <string.h>

static uint32_t get32(const uint8_t *p)
{return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
static uint64_t get64(const uint8_t *p)
{return (uint64_t)get32(p)|(uint64_t)get32(p+4)<<32;}
static void put32(uint8_t *p,uint32_t n)
{for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(n>>(8u*i));}
static void put64(uint8_t *p,uint64_t n)
{put32(p,(uint32_t)n);put32(p+4,(uint32_t)(n>>32));}
static int span(const void *p,size_t n)
{return p && n<=((uintptr_t)-1)-(uintptr_t)p;}
static int apart(const void *p,size_t n,const void *q,size_t m)
{return (uintptr_t)p+n<=(uintptr_t)q || (uintptr_t)q+m<=(uintptr_t)p;}
uint64_t saturn_slot_game_key(const char *p)
{
    if(!p)return 0;
    uint64_t h=14695981039346656037ULL;
    size_t i;
    for(i=0;i<256u && p[i];i++) {
        unsigned c=(uint8_t)p[i];
        if(c>='A'&&c<='Z')c+='a'-'A';
        h=(h^c)*1099511628211ULL;
    }
    return i && i<256u?(h?h:1u):0;
}
static void filename(char name[25],uint64_t game,unsigned slot,unsigned bank)
{
    static const char hex[]="0123456789abcdef";
    for(unsigned i=0;i<16;i++)name[i]=hex[(game>>(60u-4u*i))&15u];
    name[16]='-';name[17]=slot==SATURN_SLOT_SUSPEND?'s':(char)('0'+slot);
    name[18]=(char)('a'+bank);memcpy(name+19,".sts",5);
}
static void filepath(char path[48],const char *name)
{memcpy(path,SATURN_SLOT_DIR "/",sizeof SATURN_SLOT_DIR);strcpy(path+sizeof SATURN_SLOT_DIR,name);}
/* Keep two bits per slot. After a power loss between publishing the new
 * directory entry and retiring its predecessor, duplicate names must
 * not authorize freeing an unverified chain. Reads remain available. */
static int scan_slots(fat_vol *v,uint64_t game,unsigned *ambiguous)
{
    fat_dir dir;fat_dirent e;char name[25];unsigned seen=0;
    *ambiguous=0;
    if(!v||!v->mounted||v->is_exfat||!v->rd||!game)return -1;
    int rc=fat_opendir(v,SATURN_SLOT_DIR,&dir);
    if(rc)return rc==-2?0:-5;
    filename(name,game,0,0);
    while(fat_readdir(&dir,&e)) {
        if(strlen(e.name)!=23u)continue;
        unsigned slot=(unsigned)(e.name[17]-'0');
        if(e.name[17]=='s'||e.name[17]=='S')slot=SATURN_SLOT_SUSPEND;
        else if(slot>=SATURN_SLOT_MANUAL_COUNT)continue;
        unsigned bank=e.name[18]=='b'||e.name[18]=='B';
        name[17]=slot==SATURN_SLOT_SUSPEND?'s':(char)('0'+slot);
        name[18]=(char)('a'+bank);
        if(!fat_name_eq(name,e.name))continue;
        unsigned bit=1u<<(2u*slot+bank);
        if((seen&bit)||e.is_dir)*ambiguous|=1u<<slot;
        seen|=bit;
    }
    return dir.end==FAT_DIR_ERROR?-5:(int)seen;
}
int saturn_slot_inventory(fat_vol *v,uint64_t game)
{
    unsigned ambiguous,mask=0;
    int seen=scan_slots(v,game,&ambiguous);
    if(seen<0)return seen;
    for(unsigned i=0;i<SATURN_SLOT_MANUAL_COUNT;i++)
        if(((unsigned)seen>>(2u*i))&3u)mask|=1u<<i;
    return (int)mask;
}
static int arguments(fat_vol *v,uint64_t game,unsigned slot,void *buffer,size_t cap)
{
    return v && v->mounted && !v->is_exfat && v->rd && game && slot<=SATURN_SLOT_SUSPEND &&
           cap>=SATURN_SLOT_BUFFER_MIN && span(buffer,cap) && apart(buffer,cap,v,sizeof *v) &&
           (!v->ctx||apart(buffer,cap,v->ctx,1));
}
struct record {uint64_t generation;uint32_t bytes,crc,image;struct saturn_slot_profile profile;};
static int profile_valid(const struct saturn_slot_profile *profile)
{
    size_t n=0;while(n<sizeof profile->bios&&profile->bios[n])++n;
    if(n>=sizeof profile->bios||n<=10u||memcmp(profile->bios,"/bios/",6)||
       !fat_name_eq(profile->bios+n-4,".bin")||profile->pal>1||profile->backup>1||
       (profile->cart_ram_mib!=0&&profile->cart_ram_mib!=1&&profile->cart_ram_mib!=4))return 0;
    for(size_t i=6;i<n;i++) {
        unsigned c=(uint8_t)profile->bios[i];
        if(c<32||c==127||c=='/'||c=='\\'||c==':'||c=='"'||c=='*'||c=='?'||c=='<'||c=='>'||c=='|')return 0;
    }
    return profile->bios[6]!=' '&&profile->bios[n-1]!=' ';
}
static int profile_equal(const struct saturn_slot_profile *a,const struct saturn_slot_profile *b)
{return a->pal==b->pal&&a->cart_ram_mib==b->cart_ram_mib&&a->backup==b->backup&&!strcmp(a->bios,b->bios);}
/* Check the raw capture identity and ICRC trailer without interpreting any
 * guest's device payload. The pinned core's full check remains mandatory. */
static int raw_head(const uint8_t *p)
{
    return !memcmp(p,"SATCAP04",8)&&get32(p+8)==4u&&get32(p+12)==sizeof(void *)*8u&&
           !memcmp(p+16,"IDNT",4)&&get32(p+20)==1u&&get32(p+24)==24u&&
           get32(p+28)==SATURN_STATE_BUILD_ID;
}
static int raw_tail(const uint8_t *p,uint32_t crc)
{return !memcmp(p,"ICRC",4)&&get32(p+4)==1u&&get32(p+8)==4u&&get32(p+12)==crc;}
static void header(uint8_t *p,uint64_t game,uint32_t image,unsigned slot,const struct record *r)
{
    memset(p,0,SATURN_SLOT_HEADER);memcpy(p,"SATSLT02",8);put32(p+8,SATURN_SLOT_HEADER);put32(p+12,r->bytes);
    put32(p+16,image);put32(p+20,slot);put64(p+24,game);put64(p+32,r->generation);
    put32(p+40,r->crc); /* 44 reserved */
    if(slot==SATURN_SLOT_SUSPEND) {
        memcpy(p+48,r->profile.bios,strlen(r->profile.bios)+1);
        put32(p+304,r->profile.pal);put32(p+308,r->profile.cart_ram_mib);put32(p+312,r->profile.backup);
    }
    put32(p+316,saturn_state_crc32(p,316));
}
static int parse(const uint8_t *p,uint64_t game,uint32_t image,unsigned slot,unsigned any_image,struct record *r)
{
    if(memcmp(p,"SATSLT02",8)||get32(p+8)!=SATURN_SLOT_HEADER||
       (!any_image&&get32(p+16)!=image)||get32(p+20)!=slot||get64(p+24)!=game||
       get32(p+44)||get32(p+316)!=saturn_state_crc32(p,316))return -3;
    r->bytes=get32(p+12);r->generation=get64(p+32);r->crc=get32(p+40);r->image=get32(p+16);
    memset(&r->profile,0,sizeof r->profile);
    if(slot==SATURN_SLOT_SUSPEND) {
        memcpy(r->profile.bios,p+48,256);
        r->profile.pal=get32(p+304);r->profile.cart_ram_mib=get32(p+308);r->profile.backup=get32(p+312);
        if(!profile_valid(&r->profile))return -3;
        for(size_t i=strlen(r->profile.bios)+1;i<256;i++)if(r->profile.bios[i])return -3;
    } else for(unsigned i=48;i<316;i++)if(p[i])return -3;
    return r->generation && r->bytes>=68u && r->bytes<=SATURN_LK_CAPTURE_MAX?0:-3;
}
/* Prevent corrupt/cyclic FAT chains from ever reaching fat_read or
 * fat_wr_put's old-chain deletion. Exact expected extent and EOC are
 * required; a structurally unsafe existing bank is never overwritten. */
/* 128 Ki entries (512 KiB) fit inside the existing verification scratch;
 * a 16 MiB record needs at most 32769 512-byte clusters. */
#define CHAIN_MAP_SLOTS (128u*1024u)
static int chain_check(const fat_file *f,uint8_t *map,unsigned insert)
{
    fat_vol *v=f->v;uint32_t spc=v->sec_per_clus,cluster=f->first_clus;
    if(!spc||!f->size||v->bytes_per_sec!=512)return -6;
    uint32_t count=1u+(f->size-1u)/(spc*512u);
    if(count>v->total_clusters)return -6;
    uint32_t width=v->is_fat32?4u:2u,reserved=v->is_fat32?0x0ffffff0u:0xfff0u;
    uint32_t eoc=v->is_fat32?0x0ffffff8u:0xfff8u,cached=(uint32_t)-1;
    uint8_t fat[512];
    for(uint32_t i=0;i<count;i++) {
        if(cluster<2||cluster>=reserved||cluster-2u>=v->total_clusters)return -6;
        if(map) {
            uint32_t at=(cluster*2654435761u)&(CHAIN_MAP_SLOTS-1u),entry;
            unsigned probes=0;
            while((entry=get32(map+at*4u))!=0) {
                if(entry==cluster)return -6; /* same-chain cycle or overlap with the other bank */
                at=(at+1u)&(CHAIN_MAP_SLOTS-1u);if(++probes>=CHAIN_MAP_SLOTS)return -6;
            }
            if(insert)put32(map+at*4u,cluster);
        }
        uint32_t offset=cluster*width,sector=offset/512u;
        uint64_t data=(uint64_t)v->data_start+(uint64_t)(cluster-2u)*spc;
        if(sector>=v->fat_sectors||(uint64_t)v->fat_start+sector>0xffffffffu||data+spc-1u>0xffffffffu)return -6;
        if(sector!=cached) {
            if(v->rd(v->ctx,v->fat_start+sector,1,fat)!=1)return -5;
            cached=sector;
        }
        const uint8_t *p=fat+(offset%512u);
        uint32_t next=width==4?get32(p)&0x0fffffffu:(uint32_t)p[0]|(uint32_t)p[1]<<8;
        if(i+1u==count)return next>=eoc?0:-6;
        cluster=next; /* early EOC, free, reserved and cycles fail on next hop or terminal */
    }
    return -6;
}
/* Returns 1 for a completely verified bank, 0 absent, -3 damaged/wrong
 * build, -5 read failure, -6 unsafe existing FAT chain. Verify with a bounded 1 MiB scratch buffer;
 * fat_read restarts at the first cluster so avoid tiny repeated reads.
 * A second header read during load below prevents selecting based on
 * stale header bytes. All card access is serialized by the caller. */
static int probe(fat_vol *v,uint64_t game,uint32_t image,unsigned slot,unsigned bank,
                 uint8_t *scratch,struct record *r,const uint8_t *compare,size_t compare_bytes)
{
    char name[25],path[48];filename(name,game,slot,bank);filepath(path,name);
    fat_file f;int found=fat_open(v,path,&f);
    if(found)return found==-3?0:-5;
    if(f.size<SATURN_SLOT_HEADER+68u||f.size>SATURN_SLOT_HEADER+SATURN_LK_CAPTURE_MAX)return -6;
    int chain=chain_check(&f,0,0);if(chain)return chain;
    uint8_t h[SATURN_SLOT_HEADER];
    if(fat_read(&f,0,h,sizeof h)!=sizeof h)return -5;
    if(parse(h,game,image,slot,0,r)||f.size!=SATURN_SLOT_HEADER+r->bytes)return -3;
    if(compare&&r->bytes!=compare_bytes)return -3;
    uint32_t crc=0xffffffffu,offset=0;
    uint8_t tail[16];
    while(offset<r->bytes) {
        uint32_t n=r->bytes-offset;if(n>SATURN_SLOT_SCRATCH)n=SATURN_SLOT_SCRATCH;
        if(fat_read(&f,SATURN_SLOT_HEADER+offset,scratch,n)!=n)return -5;
        if(!offset&&!raw_head(scratch))return -3;
        if(compare&&memcmp(compare+offset,scratch,n))return -3;
        /* The ICRC payload itself is excluded from capture CRC. Retain
         * its exact 16-byte trailer even if it straddles a read boundary. */
        uint32_t end=offset+n,limit=r->bytes-4u,tail_start=r->bytes-16u;
        uint32_t hash_n=offset<limit?(end<=limit?n:limit-offset):0;
        crc=saturn_state_crc32_update(crc,scratch,hash_n);
        if(end>tail_start) {
            uint32_t from=offset>tail_start?offset:tail_start;
            memcpy(tail+from-tail_start,scratch+from-offset,end-from);
        }
        offset=end;
    }
    return (~crc==r->crc&&raw_tail(tail,r->crc))?1:-3;
}
static int newest(const int status[2],const struct record r[2])
{
    if(status[0]!=1)return status[1]==1?1:-1;
    if(status[1]!=1)return 0;
    if(r[0].generation==r[1].generation&&
       (r[0].crc!=r[1].crc||r[0].bytes!=r[1].bytes||r[0].image!=r[1].image||!profile_equal(&r[0].profile,&r[1].profile)))return -2;
    return r[1].generation>r[0].generation?1:0;
}
int saturn_slot_file_write(fat_vol *v,uint64_t game,uint32_t image,unsigned slot,void *work,size_t cap,size_t bytes,const struct saturn_slot_profile *profile)
{
    if(!arguments(v,game,slot,work,cap)||!v->wr||bytes<68u||bytes>SATURN_LK_CAPTURE_MAX||
       (slot==SATURN_SLOT_SUSPEND?(!profile||!profile_valid(profile)):profile!=0))return -1;
    uint8_t *p=work,*raw=p+SATURN_SLOT_HEADER,*scratch=p+cap-SATURN_SLOT_SCRATCH;
    struct record r[2]={{0},{0}};
    uint32_t crc=saturn_state_crc32(raw,bytes-4u);
    if(!raw_head(raw)||!raw_tail(raw+bytes-16u,crc))return -3;
    if(fat_wr_mkpath(v,SATURN_SLOT_DIR))return -5;
    unsigned ambiguous;
    int seen=scan_slots(v,game,&ambiguous);
    if(seen<0||(ambiguous&(1u<<slot)))return -5;
    int status[2];for(unsigned i=0;i<2;i++)status[i]=probe(v,game,image,slot,i,scratch,r+i,0,0);
    for(unsigned i=0;i<2;i++)
        if((((unsigned)seen>>(2u*slot+i))&1u)!=(unsigned)(status[i]!=0))return -5;
    if(status[0]==-5||status[1]==-5||status[0]==-6||status[1]==-6)return -5;
    /* An otherwise well-formed old chain can still share clusters
     * with the other copy. Never replace/free either bank in that case.
     * Both chains were checked above, so this pass is bounded. */
    if(status[0]&&status[1]) {
        memset(scratch,0,CHAIN_MAP_SLOTS*4u);
        for(unsigned i=0;i<2;i++) {
            char name[25],path[48];filename(name,game,slot,i);filepath(path,name);
            fat_file file;if(fat_open(v,path,&file)||file.size<SATURN_SLOT_HEADER+68u||
               file.size>SATURN_SLOT_HEADER+SATURN_LK_CAPTURE_MAX||chain_check(&file,scratch,!i))return -5;
        }
    }
    int old=newest(status,r);if(old==-2)return -3;
    unsigned bank=old<0?0u:(unsigned)old^1u;
    if(old>=0&&r[old].generation==(uint64_t)-1)return -3;
    struct record next={.generation=old<0?1u:r[old].generation+1u,.bytes=(uint32_t)bytes,.crc=crc,.image=image};
    if(profile)next.profile=*profile;
    header(p,game,image,slot,&next);
    char name[25];filename(name,game,slot,bank);
    if(fat_wr_put(v,SATURN_SLOT_DIR,name,p,(uint32_t)(SATURN_SLOT_HEADER+bytes)))return -5;
    struct record actual;
    int rc=probe(v,game,image,slot,bank,scratch,&actual,raw,bytes);
    if(rc!=1||actual.generation!=next.generation||actual.bytes!=next.bytes||actual.crc!=next.crc||!profile_equal(&actual.profile,&next.profile))return -5;
    return 0;
}
int saturn_slot_file_read(fat_vol *v,uint64_t game,uint32_t image,unsigned slot,void *work,size_t cap,size_t *bytes,const struct saturn_slot_profile *profile)
{
    if(!span(bytes,sizeof *bytes)||!arguments(v,game,slot,work,cap)||
       !apart(bytes,sizeof *bytes,work,cap)||!apart(bytes,sizeof *bytes,v,sizeof *v)||
       (slot==SATURN_SLOT_SUSPEND?(!profile||!profile_valid(profile)):profile!=0))return -1;
    *bytes=0;uint8_t *p=work,*scratch=p+cap-SATURN_SLOT_SCRATCH;
    struct record r[2]={{0},{0}};
    int status[2];for(unsigned i=0;i<2;i++)status[i]=probe(v,game,image,slot,i,scratch,r+i,0,0);
    int bank=newest(status,r);if(bank==-2)return -3;
    if(bank<0)return status[0]==-3||status[1]==-3||status[0]==-6||status[1]==-6?-3:-5;
    if(profile&&!profile_equal(profile,&r[bank].profile))return -3;
    char name[25],path[48];filename(name,game,slot,(unsigned)bank);filepath(path,name);
    fat_file f;uint32_t extent=SATURN_SLOT_HEADER+r[bank].bytes;
    if(fat_open(v,path,&f)||f.size!=extent||chain_check(&f,0,0)||fat_read(&f,0,p,extent)!=extent){memset(p,0,extent);return -5;}
    struct record actual;
    if(parse(p,game,image,slot,0,&actual)||actual.generation!=r[bank].generation||
       actual.bytes!=r[bank].bytes||actual.crc!=r[bank].crc||!profile_equal(&actual.profile,&r[bank].profile)||
       !raw_head(p+SATURN_SLOT_HEADER)||!raw_tail(p+extent-16u,actual.crc)||
       saturn_state_crc32(p+SATURN_SLOT_HEADER,actual.bytes-4u)!=actual.crc) {
        memset(p,0,extent);return -3;
    }
    *bytes=actual.bytes;return 0;
}

/* Cold-launch hint only: bounded headers, no arena or raw restore. A valid
 * header never promises the payload is restorable. The selected core still
 * validates the complete newest readable bank and its live identity. */
int saturn_slot_resume_peek(fat_vol *v,uint64_t game,unsigned candidate,struct saturn_slot_profile *out)
{
    if(!v||!v->mounted||v->is_exfat||!v->rd||!game||candidate>1||!span(out,sizeof *out)||
       !apart(out,sizeof *out,v,sizeof *v)||(v->ctx&&!apart(out,sizeof *out,v->ctx,1)))return -1;
    struct record r[2]={{0},{0}};int status[2]={0,0};
    for(unsigned i=0;i<2;i++) {
        char name[25],path[48];filename(name,game,SATURN_SLOT_SUSPEND,i);filepath(path,name);
        fat_file f;if(fat_open(v,path,&f))continue;
        if(f.size<SATURN_SLOT_HEADER+68u||f.size>SATURN_SLOT_HEADER+SATURN_LK_CAPTURE_MAX||
           f.first_clus<2||f.first_clus-2u>=v->total_clusters){status[i]=-3;continue;}
        uint8_t h[SATURN_SLOT_HEADER];
        if(fat_read(&f,0,h,sizeof h)!=sizeof h){status[i]=-5;continue;}
        if(parse(h,game,0,SATURN_SLOT_SUSPEND,1,r+i)||f.size!=SATURN_SLOT_HEADER+r[i].bytes)status[i]=-3;
        else status[i]=1;
    }
    /* An update may start a new generation-1 sequence in the inactive
     * bank while a generation-1 record from the old image still exists.
     * They are different formats, not a split-brain generation of one
     * build. Try either profile; the actual loader accepts only its image. */
    int bank=newest(status,r);
    if(bank==-2&&status[0]==1&&status[1]==1&&r[0].image!=r[1].image)bank=0;
    if(bank<0)return bank==-2?-3:-5;
    if(candidate){bank^=1;if(status[bank]!=1)return -5;}
    *out=r[bank].profile;return 0;
}
