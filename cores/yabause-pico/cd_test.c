/* SPDX-License-Identifier: GPL-2.0-or-later; original data and SH-2 fixture. */
#define _POSIX_C_SOURCE 200112L
#include "engine.h"
#include "cs2.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
extern CDInterface SaturnFatCD;
extern ip_struct *cdip;
static const uint8_t program[]={0xd1,0x03,0xe0,0x00,0x70,0x01,0x21,0x02,0xaf,0xfc,0x00,0x09,
    0x00,0x09,0x00,0x09,0x06,0x00,0x80,0x00};
enum { CD_SECTORS=24 };
struct disk {uint8_t *bytes;uint32_t sectors,fat,data,root,first;unsigned fat32,fail,fail_at,guard,reads;};
static unsigned av,video_callbacks,audio_callbacks;
static void put16(uint8_t *p,uint32_t n) {p[0]=n;p[1]=n>>8;}
static void put32(uint8_t *p,uint32_t n) {put16(p,n);put16(p+2,n>>16);}
static unsigned bread(void *context,uint32_t lba,uint32_t n,void *out)
{
    struct disk *d=context;++d->reads;
    if(d->guard){assert(saturn_engine_end()==SATURN_BUSY);assert(saturn_engine_frame()==SATURN_BUSY);}
    if(d->fail || (d->fail_at&&d->reads>=d->fail_at) || lba>=d->sectors || n>d->sectors-lba)return 0;
    memcpy(out,d->bytes+(size_t)lba*512u,(size_t)n*512u);return n;
}
static void link_cluster(struct disk *d,uint32_t cluster,uint32_t next)
{
    uint8_t *p=d->bytes+(size_t)d->fat*512u+cluster*(d->fat32?4u:2u);
    if(d->fat32)put32(p,next);else put16(p,next);
}
static uint32_t cluster_lba(const struct disk *d,uint32_t cluster) {return d->data+cluster-2u;}
static void entry(uint8_t *p,const char *name,unsigned directory,uint32_t cluster,uint32_t size)
{
    memcpy(p,name,11);p[11]=directory?0x10:0x20;put16(p+20,cluster>>16);put16(p+26,cluster);put32(p+28,size);
}
static uint8_t payload(unsigned lba,unsigned offset) {return (uint8_t)(lba*29u+offset*7u);}
static void make_disk(struct disk *d,unsigned fat32)
{
    memset(d,0,sizeof(*d));d->fat32=fat32;
    uint32_t clusters=fat32?65536u:8192u,reserved=fat32?32u:1u;
    uint32_t fat_sectors=((clusters+2u)*(fat32?4u:2u)+511u)/512u;
    d->fat=reserved;d->root=reserved+fat_sectors;
    d->data=d->root+(fat32?0u:2u);d->sectors=d->data+clusters;d->first=5;
    d->bytes=calloc(d->sectors,512u);assert(d->bytes);
    uint8_t *b=d->bytes;b[0]=0xeb;b[2]=0x90;put16(b+11,512);b[13]=1;put16(b+14,reserved);b[16]=1;
    b[21]=0xf8;put16(b+510,0xaa55);
    if(fat32){put32(b+32,d->sectors);put32(b+36,fat_sectors);put32(b+44,2);}
    else {put16(b+17,32);put16(b+19,d->sectors);put16(b+22,fat_sectors);}
    uint32_t end=fat32?0x0fffffffu:0xffffu;
    link_cluster(d,0,end);link_cluster(d,1,end);
    uint32_t roms=fat32?3u:2u,saturn=fat32?4u:3u;
    if(fat32)link_cluster(d,2,end);
    link_cluster(d,roms,end);link_cluster(d,saturn,end);
    uint8_t *root=d->bytes+(size_t)(fat32?cluster_lba(d,2):d->root)*512u;
    entry(root,"ROMS       ",1,roms,0);
    entry(d->bytes+(size_t)cluster_lba(d,roms)*512u,"SATURN     ",1,saturn,0);
    uint8_t *dir=d->bytes+(size_t)cluster_lba(d,saturn)*512u;
    entry(dir,"ORIGINALISO",0,d->first,CD_SECTORS*2048u);
    entry(dir+32,"BADSIZE ISO",0,d->first,2049u);
    entry(dir+64,"EMPTY   ISO",0,0,0);
    uint8_t data[CD_SECTORS*2048u];
    for(unsigned lba=0;lba<CD_SECTORS;lba++)for(unsigned i=0;i<2048;i++)data[lba*2048u+i]=payload(lba,i);
    memset(data,0,2048);memcpy(data,"SEGA SEGASATURN ",16);
    /* Deliberately long IP tokens exercise the checked upstream parser widths. */
    memset(data+0x20,'N',0x18);memset(data+0x38,'D',8);
    memset(data+0x40,'J',16);memset(data+0x50,'P',64);
    memcpy(data+17u*2048u,program,sizeof program);
    for(unsigned i=0;i<sizeof(data)/512u;i++) {
        uint32_t cluster=d->first+2u*i;
        link_cluster(d,cluster,i+1u==sizeof(data)/512u?end:cluster+2u);
        memcpy(d->bytes+(size_t)cluster_lba(d,cluster)*512u,data+i*512u,512u);
    }
}
static void show(void *ctx,const uint16_t *p,unsigned w,unsigned h,size_t pitch)
{(void)ctx;assert(p&&w&&h&&pitch);++av;++video_callbacks;assert(saturn_engine_end()==SATURN_BUSY);}
static size_t sound(void *ctx,const int16_t *p,size_t n)
{(void)ctx;assert(p&&n);++av;++audio_callbacks;return n;}
static void all_bytes(const uint8_t *p,size_t bytes,unsigned value)
{for(size_t i=0;i<bytes;i++)assert(p[i]==value);}
static uint32_t image_hash(const struct disk *disk)
{
    uint32_t hash=2166136261u;
    for(size_t i=0;i<(size_t)disk->sectors*512u;i++)hash=(hash^disk->bytes[i])*16777619u;
    return hash;
}
static void run_frame(void *memory,size_t bytes,struct disk *disk,struct saturn_engine_config *cfg)
{
    unsigned first_video=video_callbacks,first_audio=audio_callbacks;
    disk->guard=1;assert(!saturn_engine_begin(memory,bytes,cfg));
    uint8_t data[2048];assert(!saturn_engine_cd_read(17,data,sizeof data));
    assert(!memcmp(data,program,sizeof program));
    assert(!saturn_engine_bootstrap(0,data,sizeof program,0x06001000u,0x06001000u));
    assert(!saturn_engine_frame());uint32_t n=0;
    assert(!saturn_engine_read32(0x06008000u,&n)&&n>0&&video_callbacks>first_video&&audio_callbacks>first_audio);
    assert(!saturn_engine_end()&&!saturn_engine_retained());disk->guard=0;
}
int main(void)
{
    const size_t bytes=SATURN_ENGINE_ARENA_MIN;uint8_t *allocation;
    assert(!posix_memalign((void **)&allocation,32,bytes+64));uint8_t *memory=allocation+32;
    for(unsigned fat32=0;fat32<2;fat32++) {
        struct disk d;make_disk(&d,fat32);fat_vol vol;
        uint32_t original_hash=image_hash(&d);
        assert(!fat_mount(&vol,bread,&d)&&vol.is_fat32==fat32&&!vol.wr);
        struct saturn_fat_cd cd,prior;memset(&prior,0x5a,sizeof prior);cd=prior;
        const char *bad[]={"roms/saturn/original.iso","/roms/../saturn/original.iso","/roms//saturn/original.iso",
            "/roms/saturn/./original.iso","/roms/saturn/original.bin","/roms/saturn/original.iso/"};
        for(unsigned i=0;i<sizeof(bad)/sizeof(*bad);i++) {
            unsigned reads=d.reads;assert(saturn_fat_cd_open(&vol,bad[i],&cd));
            assert(!memcmp(&cd,&prior,sizeof cd)&&d.reads==reads);
        }
        assert(saturn_fat_cd_open(&vol,"/roms/saturn/badsize.iso",&cd)==PS1_DISC_FORMAT);
        assert(saturn_fat_cd_open(&vol,"/roms/saturn/empty.iso",&cd)==PS1_DISC_FORMAT);
        assert(!memcmp(&cd,&prior,sizeof cd));
        char long_path[256];memset(long_path,'a',sizeof long_path);long_path[0]='/';
        assert(saturn_fat_cd_open(&vol,long_path,&cd)==PS1_DISC_ARGUMENT&&!memcmp(&cd,&prior,sizeof cd));
        size_t ip=(size_t)cluster_lba(&d,d.first)*512u;d.bytes[ip]='X';
        assert(saturn_fat_cd_open(&vol,"/roms/saturn/original.iso",&cd)==PS1_DISC_FORMAT&&!memcmp(&cd,&prior,sizeof cd));
        d.bytes[ip]='S';
        assert(!saturn_fat_cd_open(&vol,"/roms/saturn/original.iso",&cd));
        assert(cd.data.sectors==CD_SECTORS&&cd.data.mode==PS1_DISC_MODE1);
        for(unsigned pal=0;pal<2;pal++) {
            memset(allocation,0xa5,32);memset(memory+bytes,0x5a,32);av=0;
            struct saturn_engine_config cfg={.size=sizeof cfg,.pal=pal,.bootstrap=1,.video=show,.audio=sound,.cd=&cd};
            d.guard=1;assert(!saturn_engine_begin(memory,bytes,&cfg));d.guard=0;
            cd.data.sectors=0; /* admitted selection is copied, not borrowed */
            assert(Cs2Area->cdi==&SaturnFatCD&&SaturnFatCD.GetStatus()==CDCORE_NORMAL);
            u32 table[102];assert(SaturnFatCD.ReadTOC(table)==408);
            assert(table[0]==0x41000096u&&table[99]==0x41010000u&&table[100]==table[99]);
            assert(table[1]==0xffffffffu&&table[101]==(0x41000000u|(CD_SECTORS+150u)));
            CDInterfaceToc10 toc[102];assert(SaturnFatCD.ReadTOC10(toc)==4);
            assert(toc[0].point==0xa0&&toc[1].point==0xa1&&toc[2].pframe==CD_SECTORS&&toc[3].psec==2);
            uint8_t raw[SATURN_CD_FRAME_BYTES+64];memset(raw,0xa5,sizeof raw);
            assert(SaturnFatCD.ReadSectorFAD(150,raw+32));
            all_bytes(raw,32,0xa5);all_bytes(raw+32+SATURN_CD_FRAME_BYTES,32,0xa5);
            all_bytes(raw+32+2352,96,0);assert(raw[32+15]==1&&!memcmp(raw+32+16,"SEGA SEGASATURN",15));
            unsigned reads=d.reads;
            assert(!SaturnFatCD.ReadSectorFAD(149,raw+32));all_bytes(raw+32,SATURN_CD_FRAME_BYTES,0);
            assert(!SaturnFatCD.ReadSectorFAD(150+CD_SECTORS,raw+32)&&reads==d.reads);
            SaturnFatCD.SetStatus(CDCORE_OPEN);
            assert(SaturnFatCD.GetStatus()==CDCORE_OPEN&&!SaturnFatCD.ReadSectorFAD(150,raw+32));
            SaturnFatCD.SetStatus(CDCORE_NODISC);
            assert(SaturnFatCD.GetStatus()==CDCORE_NODISC&&!SaturnFatCD.ReadSectorFAD(150,raw+32)&&reads==d.reads);
            SaturnFatCD.SetStatus(1);assert(SaturnFatCD.GetStatus()==1&&SaturnFatCD.ReadTOC(table)==408);
            SaturnFatCD.SetStatus(CDCORE_NORMAL);
            assert(Cs2GetIP(1)==1&&cdip);
            assert(strlen(cdip->itemnum)==10&&strlen(cdip->cdinfo)==8&&strlen(cdip->region)==10&&strlen(cdip->peripheral)==16);
            uint8_t data[2048+64];memset(data,0xa5,sizeof data);d.guard=1;
            reads=d.reads;assert(saturn_engine_cd_read(CD_SECTORS,data+32,2048)==SATURN_ARGUMENT);
            assert(saturn_engine_cd_read(0,&vol,2048)==SATURN_ARGUMENT);
            assert(saturn_engine_cd_read(0,memory,2048)==SATURN_ARGUMENT);
            assert(d.reads==reads);all_bytes(data,sizeof data,0xa5);
            uint32_t free_blocks=Cs2Area->blockfreespace;
            for(unsigned pass=0;pass<3;pass++)for(unsigned lba=1;lba<CD_SECTORS;lba++) {
                assert(!saturn_engine_cd_read(lba,data+32,2048));
                for(unsigned i=0;i<2048;i++)assert(data[32+i]==
                    (lba==17&&i<sizeof program?program[i]:payload(lba,i)));
                assert(Cs2Area->blockfreespace==free_blocks);
            }
            all_bytes(data,32,0xa5);all_bytes(data+32+2048,32,0xa5);
            assert(!saturn_engine_cd_read(17,data+32,2048));
            assert(!saturn_engine_bootstrap(0,data+32,sizeof program,0x06001000u,0x06001000u));
            unsigned first_video=video_callbacks,first_audio=audio_callbacks;
            assert(!saturn_engine_frame());uint32_t n=0;
            assert(!saturn_engine_read32(0x06008000u,&n)&&n>0&&video_callbacks>first_video&&audio_callbacks>first_audio);
            assert(saturn_engine_cd_read(0,data+32,2048)==SATURN_ARGUMENT);
            assert(!saturn_engine_end()&&!saturn_engine_retained());d.guard=0;
            cd.data.sectors=CD_SECTORS;
            /* I/O failure during admission must not fall back silently to DummyCD. */
            d.fail=d.guard=1;av=0;assert(saturn_engine_begin(memory,bytes,&cfg)==SATURN_ENGINE);
            assert(!saturn_engine_retained()&&!av);d.fail=0;
            assert(!saturn_engine_begin(memory,bytes,&cfg));
            d.fail_at=d.reads+3u;memset(data+32,0xa5,2048);free_blocks=Cs2Area->blockfreespace;
            assert(saturn_engine_cd_read(0,data+32,2048)==SATURN_ENGINE);all_bytes(data+32,2048,0);
            assert(Cs2Area->blockfreespace==free_blocks);
            reads=d.reads;assert(saturn_engine_frame()==SATURN_ENGINE&&!av&&reads==d.reads);
            assert(!saturn_engine_end()&&!saturn_engine_retained());d.fail_at=d.fail=d.guard=0;
            run_frame(memory,bytes,&d,&cfg);
            d.bytes[ip]='X';d.guard=1;av=0;
            assert(saturn_engine_begin(memory,bytes,&cfg)==SATURN_ENGINE&&!saturn_engine_retained()&&!av);
            d.bytes[ip]='S';d.guard=0;
            /* New medium callbacks also survive every partial engine admission. */
            unsigned covered=0;
            for(size_t fail=1;fail<=256;fail++) {
                assert(!saturn_arena_fail_after(fail));d.guard=1;
                int rc=saturn_engine_begin(memory,bytes,&cfg);
                if(!rc){assert(!saturn_engine_end());d.guard=0;break;}
                assert(rc==SATURN_ENGINE&&!saturn_engine_retained());d.guard=0;
                assert(!saturn_arena_fail_after(0));run_frame(memory,bytes,&d,&cfg);
                ++covered;assert(fail<256);
            }
            assert(!saturn_arena_fail_after(0)&&covered>20);
            all_bytes(allocation,32,0xa5);all_bytes(memory+bytes,32,0x5a);
            assert(!vol.wr);
            printf("Saturn real FAT%u fragmented ISO -> owned CD/CS2 -> original SH-2 frame, TOCs, bounded IP, 2448-byte guards, I/O park and retry passed: PAL=%u allocation-failures=%u\n",fat32?32:16,pal,covered);
        }
        assert(image_hash(&d)==original_hash);
        free(d.bytes);
    }
    free(allocation);return 0;
}
