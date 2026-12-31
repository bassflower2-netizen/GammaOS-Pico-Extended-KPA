/* SPDX-License-Identifier: GPL-2.0-or-later; original data and SH-2 fixture. */
#define _POSIX_C_SOURCE 200112L
#include "engine.h"
#include "cs2.h"
#include "scu.h"
#include <stddef.h>
#include "state_envelope.h"
#include "state_crc.h"
#include "memory.h"
#include "sh2core.h"
#include "yabause.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
extern CDInterface SaturnFatCD;
extern ip_struct *cdip;
static const uint8_t program[]={0xd1,0x03,0xe0,0x00,0x70,0x01,0x21,0x02,0xaf,0xfc,0x00,0x09,
    0x00,0x09,0x00,0x09,0x06,0x00,0x80,0x00};
enum { CD_SECTORS=24 };
struct disk {uint8_t *bytes,*bios_seen;uint32_t sectors,fat,data,root,first,directory,next;unsigned fat32,fail,fail_at,fail_data_at,guard,reads,data_reads,capture_bios;};
static unsigned av,video_callbacks,audio_callbacks;
static unsigned record_pcm,silence;
static size_t pcm_frames;
static int16_t pcm[8192*2];
static void put16(uint8_t *p,uint32_t n) {p[0]=n;p[1]=n>>8;}
static void put32(uint8_t *p,uint32_t n) {put16(p,n);put16(p+2,n>>16);}
static unsigned bread(void *context,uint32_t lba,uint32_t n,void *out)
{
    struct disk *d=context;++d->reads;
    if(d->capture_bios&&BiosRom)d->bios_seen=BiosRom;
    if(lba>=d->data)++d->data_reads;
    if(d->guard){assert(saturn_engine_measure_media()==SATURN_BUSY);assert(saturn_engine_end()==SATURN_BUSY);assert(saturn_engine_frame()==SATURN_BUSY);}
    if(d->fail || (d->fail_at&&d->reads>=d->fail_at) ||
       (d->fail_data_at&&d->data_reads>=d->fail_data_at) || lba>=d->sectors || n>d->sectors-lba)return 0;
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
    d->directory=cluster_lba(d,saturn);d->next=256;
    entry(dir,"ORIGINALISO",0,d->first,CD_SECTORS*2048u);
    entry(dir+32,"BADSIZE ISO",0,d->first,2049u);
    entry(dir+64,"EMPTY   ISO",0,0,0);
    uint8_t data[CD_SECTORS*2048u];
    for(unsigned lba=0;lba<CD_SECTORS;lba++)for(unsigned i=0;i<2048;i++)data[lba*2048u+i]=payload(lba,i);
    memset(data,0,2048);memcpy(data,"SEGA SEGASATURN ",16);
    /* Deliberately long IP tokens exercise the checked upstream parser widths. */
    memset(data+0x20,'N',0x18);memset(data+0x38,'D',8);
    memcpy(data+0x30,"20261211",8);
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
{
    (void)ctx;assert(p&&n);++av;++audio_callbacks;
    if(silence)for(size_t i=0;i<n*2;i++)assert(!p[i]);
    if(record_pcm){assert(n<=8192-pcm_frames);memcpy(pcm+pcm_frames*2,p,n*4);pcm_frames+=n;}
    return n;
}
static void all_bytes(const uint8_t *p,size_t bytes,unsigned value)
{for(size_t i=0;i<bytes;i++)assert(p[i]==value);}
static uint32_t image_hash(const struct disk *disk)
{
    uint32_t hash=2166136261u;
    for(size_t i=0;i<(size_t)disk->sectors*512u;i++)hash=(hash^disk->bytes[i])*16777619u;
    return hash;
}
static void ip_window_tests(struct disk *disk)
{
    uint8_t *header=disk->bytes+(size_t)cluster_lba(disk,disk->first)*512u;
    uint8_t saved[256];memcpy(saved,header,sizeof saved);
    uint32_t free_blocks=Cs2Area->blockfreespace;
    memset(header+0x20,' ',10);memcpy(header+0x2a,"VGUARD",6);
    memset(header+0x38,' ',8);memset(header+0x40,' ',16);memset(header+0x50,' ',16);
    memcpy(header+0x60,"GUARD GAME NAME",15);
    assert(Cs2GetIP(1)==0);
    all_bytes((uint8_t *)cdip->itemnum,sizeof cdip->itemnum,0);
    all_bytes((uint8_t *)cdip->cdinfo,sizeof cdip->cdinfo,0);
    all_bytes((uint8_t *)cdip->region,sizeof cdip->region,0);
    all_bytes((uint8_t *)cdip->peripheral,sizeof cdip->peripheral,0);
    assert(!memcmp(cdip->version,"VGUARD",7)&&!memcmp(cdip->date,"12/11/2026",11));
    assert(!memcmp(cdip->gamename,"GUARD GAME NAME",15)&&Cs2Area->blockfreespace==free_blocks);
    memcpy(header+0x20,"\t AB CDE",8);memcpy(header+0x38,"\v\fD\n",4);
    memcpy(header+0x40,"\r\n U \t",6);memcpy(header+0x50,"\t P\r",4);
    assert(Cs2GetIP(1)==4);
    assert(!strcmp(cdip->itemnum,"AB")&&!strcmp(cdip->cdinfo,"D"));
    assert(!strcmp(cdip->region,"U")&&!strcmp(cdip->peripheral,"P"));
    all_bytes((uint8_t *)cdip->itemnum+3,sizeof cdip->itemnum-3,0);
    all_bytes((uint8_t *)cdip->region+2,sizeof cdip->region-2,0);
    memset(header+0x20,'X',10);memset(header+0x38,'D',8);
    memset(header+0x40,'J',16);memset(header+0x50,0x80,16);
    assert(Cs2GetIP(1)==1);
    assert(strlen(cdip->itemnum)==10&&strlen(cdip->cdinfo)==8&&strlen(cdip->region)==10&&strlen(cdip->peripheral)==16);
    all_bytes((uint8_t *)cdip->itemnum,10,'X');all_bytes((uint8_t *)cdip->region,10,'J');
    all_bytes((uint8_t *)cdip->peripheral,16,0x80);
    assert(cdip->itemnum[10]==0&&cdip->region[10]==0&&cdip->peripheral[16]==0);
    memcpy(header,saved,sizeof saved);assert(Cs2GetIP(1)==1&&Cs2Area->blockfreespace==free_blocks);
    assert(!memcmp(cdip->date,"12/11/2026",11));
    printf("Saturn real FAT%u CS2 IP windows passed: blank-field isolation, no neighbor leakage, ASCII whitespace, clipped/full/high-byte tokens, cleared stale tails, exact date, region and block release\n",disk->fat32?32:16);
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
/* Two consecutive Mode-1 sectors. Consume a non-sector-aligned prefix
 * through the data port, then schedule the remainder as an HBlank DMA.
 * No interrupt/DMA completion helper is called by the test. */
enum { TRANSFER_LBA=6, TRANSFER_PREFIX=124, TRANSFER_WORDS=(4096-TRANSFER_PREFIX)/4 };
static uint32_t transfer_word(unsigned offset)
{
    uint32_t value=0;
    for(unsigned i=0;i<4;i++,offset++)
        value=(value<<8)|payload(TRANSFER_LBA+offset/2048u,offset%2048u);
    return value;
}
static void transfer_finish(void)
{
    uint32_t old=0;
    assert(!saturn_engine_read32(0x06040000u,&old) && old==0x13572468u);
    assert(Cs2Area->datatranspartition==&Cs2Area->partition[3]);
    assert(Cs2Area->datatransoffset==TRANSFER_PREFIX && Cs2Area->cdwnum==TRANSFER_PREFIX);
    assert(Cs2Area->datatranspartition->numblocks==2);
    assert(!saturn_engine_frame());
    for(unsigned i=0;i<TRANSFER_WORDS;i++) {
        uint32_t actual;
        assert(!saturn_engine_read32(0x06040000u+i*4u,&actual));
        assert(actual==transfer_word(TRANSFER_PREFIX+4u*i));
    }
    assert(Cs2Area->datatransoffset==0 && Cs2Area->cdwnum==4096u);
    assert(Cs2Area->datanumsecttrans==2);
}
static uint8_t *chunk(uint8_t *state,size_t n,const char *name)
{
    for(size_t pos=16;pos+12<=n;) {
        uint32_t size;
        memcpy(&size,state+pos+8,4);
        assert(size<=n-pos-12);
        if(!memcmp(state+pos,name,4))return state+pos+12;
        pos+=12+size;
    }
    abort();
}
static void reject_transfers(uint8_t *state,int n,struct disk *disk)
{
    uint8_t *before=malloc(n),*after=malloc(n);
    unsigned reads=disk->reads,callbacks=av;
    assert(before && after && saturn_engine_capture(before,n)==n);
    uint8_t *aux=chunk(state,n,"OCD2");
    uint8_t *route=chunk(state,n,"OSYS")+4u*SYS_CD_PARTITION;
    uint8_t *sel=chunk(state,n,"CS2 ")+sizeof(blockregs_struct)+489u;
    uint8_t *row=sel+26u+MAX_BLOCKS*sizeof(block_struct)+3u*(5u+MAX_BLOCKS);
    assert(*route==3 && sel[5]==3 && sel[6]==TRANSFER_PREFIX && sel[16]==2);
    assert(row[4+MAX_BLOCKS]==2 && row[4]!=row[5]);
    const struct {uint8_t *field,invalid;} cases[]={
        {aux+3,128},{aux+28,24},{aux+SATURN_CD_AUX_BYTES-8u,4},{aux+SATURN_CD_AUX_BYTES-4u,3},{route,2},{sel+6,1},{sel+7,8},
        {sel+10,3},{sel+16,3},{sel+18,MAX_BLOCKS-1},
        {row,1},{row+4,255},{row+5,row[4]},{row+6,row[4]},
        {row+4+MAX_BLOCKS,1},{row+(5u+MAX_BLOCKS)+4,row[4]}
    };
    for(unsigned i=0;i<sizeof cases/sizeof *cases;i++) {
        uint8_t old=*cases[i].field;
        *cases[i].field=cases[i].invalid;
        saturn_state_seal(state,n); /* test semantics even with a valid CRC */
        assert(saturn_engine_restore_native(state,n)==SATURN_ARGUMENT);
        *cases[i].field=old;
    }
    /* Multi-word cases the single-byte table cannot express. Each is
     * rejected only by the strict active-transfer invariant in
     * saturn_cd_check (count>0, current<=count, terminal offset==0,
     * request extent within the selected partition). */
    uint8_t *cs2=chunk(state,n,"CS2 ");
    uint8_t *modes=cs2+(4u+sizeof(blockregs_struct)+4u+6u+4u)+8u+102u*4u+8u;
    uint8_t keep[10];
    memcpy(keep,sel+6,4);memcpy(keep+4,sel+10,2);
    memcpy(keep+6,sel+14,2);memcpy(keep+8,sel+16,2);
    /* At the terminal cursor, nonzero offset is invalid. The real
     * terminal state with offset zero is tested independently. */
    put32(sel+6,4);put16(sel+10,2);
    saturn_state_seal(state,n);
    assert(saturn_engine_restore_native(state,n)==SATURN_ARGUMENT);
    memcpy(sel+6,keep,4);memcpy(sel+10,keep+4,2);
    /* count==0 with current==offset==0. */
    put32(sel+6,0);put16(sel+10,0);put16(sel+16,0);
    saturn_state_seal(state,n);
    assert(saturn_engine_restore_native(state,n)==SATURN_ARGUMENT);
    memcpy(sel+6,keep,4);memcpy(sel+10,keep+4,2);memcpy(sel+16,keep+8,2);
    /* PUT with a range beyond the last sector must refuse. */
    uint8_t type=modes[16];
    put32(sel+6,0);put16(sel+10,0);put16(sel+14,1);put16(sel+16,2);
    modes[16]=3; /* PUTSECTOR */
    saturn_state_seal(state,n);
    assert(saturn_engine_restore_native(state,n)==SATURN_ARGUMENT);
    memcpy(sel+6,keep,4);memcpy(sel+10,keep+4,2);
    memcpy(sel+14,keep+6,2);memcpy(sel+16,keep+8,2);modes[16]=type;
    saturn_state_seal(state,n);
    /* PUT current beyond count, even if its offset is aligned. */
    put32(sel+6,0);put16(sel+10,2);put16(sel+14,0);put16(sel+16,1);
    modes[16]=3;
    saturn_state_seal(state,n);
    assert(saturn_engine_restore_native(state,n)==SATURN_ARGUMENT);
    memcpy(sel+6,keep,4);memcpy(sel+10,keep+4,2);
    memcpy(sel+14,keep+6,2);memcpy(sel+16,keep+8,2);modes[16]=type;
    saturn_state_seal(state,n);
    /* PUT block whose size differs from putsectsize: blocks are
     * allocated with putsectsize by Cs2AllocateBlock. */
    uint32_t putsize;memcpy(&putsize,modes+4,4);
    uint8_t *blk=sel+26u+row[4]*sizeof(block_struct);
    uint8_t oldblk[4];memcpy(oldblk,blk,4);
    put32(blk,putsize==2352u?2048u:2352u);
    put32(sel+6,0);put16(sel+10,0);put16(sel+14,0);put16(sel+16,2);
    modes[16]=3;
    saturn_state_seal(state,n);
    assert(saturn_engine_restore_native(state,n)==SATURN_ARGUMENT);
    memcpy(blk,oldblk,4);
    memcpy(sel+6,keep,4);memcpy(sel+10,keep+4,2);
    memcpy(sel+14,keep+6,2);memcpy(sel+16,keep+8,2);modes[16]=type;
    saturn_state_seal(state,n);
    /* Info commands now terminate exactly at the advertised span.
     * A still-active cursor at/after the boundary is malformed. */
    uint8_t *tc=modes-(8u+102u*4u+8u);
    uint32_t oldinfo;memcpy(&oldinfo,modes+12,4);
    uint32_t oldtc;memcpy(&oldtc,tc,4);
    const struct {uint32_t info,cursor;} infos[]={{0u,408u},{1u,12u},{2u,3048u},{3u,10u},{4u,24u},{0u,407u}};
    for(unsigned i=0;i<sizeof infos/sizeof *infos;i++) {
        memcpy(modes+12,&infos[i].info,4);memcpy(tc,&infos[i].cursor,4);
        saturn_state_seal(state,n);
        assert(saturn_engine_restore_native(state,n)==SATURN_ARGUMENT);
    }
    memcpy(modes+12,&oldinfo,4);memcpy(tc,&oldtc,4);
    saturn_state_seal(state,n);
    assert(saturn_engine_capture(after,n)==n && !memcmp(before,after,n));
    assert(reads==disk->reads && av==callbacks);
    free(before);free(after);
}
/* check_scu must reject duplicate vectors and levels above the 4-bit
 * SH-2 IPR range before ScuLoadState queues them into the guest. */
static void reject_scu_interrupts(uint8_t *state,int n)
{
    uint8_t *scu=chunk(state,n,"SCU ");
    uint8_t *ints=scu+offsetof(Scu,interrupts);
    uint8_t keep[4+2*sizeof(scuinterrupt_struct)];
    memcpy(keep,scu+offsetof(Scu,NumberOfInterrupts),4);
    memcpy(keep+4,ints,2*sizeof(scuinterrupt_struct));
    put32(scu+offsetof(Scu,NumberOfInterrupts),2);
    memset(ints,0,2*sizeof(scuinterrupt_struct));
    ints[offsetof(scuinterrupt_struct,vector)]=0x40;
    ints[offsetof(scuinterrupt_struct,level)]=15;
    ints[sizeof(scuinterrupt_struct)+offsetof(scuinterrupt_struct,vector)]=0x40; /* duplicate */
    ints[sizeof(scuinterrupt_struct)+offsetof(scuinterrupt_struct,level)]=15;
    saturn_state_seal(state,n);
    assert(saturn_engine_restore_native(state,n)==SATURN_ARGUMENT);
    ints[sizeof(scuinterrupt_struct)+offsetof(scuinterrupt_struct,vector)]=0x41;
    ints[sizeof(scuinterrupt_struct)+offsetof(scuinterrupt_struct,level)]=16; /* > 15 */
    saturn_state_seal(state,n);
    assert(saturn_engine_restore_native(state,n)==SATURN_ARGUMENT);
    memcpy(scu+offsetof(Scu,NumberOfInterrupts),keep,4);
    memcpy(ints,keep+4,2*sizeof(scuinterrupt_struct));
    saturn_state_seal(state,n); /* data restored: re-seal the CRC */
}
static void transfer_test(void *memory,size_t bytes,struct disk *d,struct saturn_fat_cd *cd)
{
    struct saturn_engine_config cfg={.size=sizeof cfg,.bootstrap=1,.cd=cd,.pal=d->fat32};
    d->guard=1;
    assert(!saturn_engine_begin(memory,bytes,&cfg));
    assert(!saturn_engine_bootstrap(0,program,sizeof program,0x06001000u,0x06001000u));
    Cs2Area->outconcddev=Cs2Area->filter;
    Cs2Area->outconcddevnum=0;
    Cs2Area->filter[0].condtrue=3;
    d->guard=0; /* direct core fixture setup outside the engine */
    for(unsigned i=0;i<2;i++)
        assert(Cs2ReadUnFilteredSector(150+TRANSFER_LBA+i)==&Cs2Area->partition[3]);
    d->guard=1;
    /* GET SECTOR DATA from partition 3, dispatched by the real scheduler. */
    MappedMemoryWriteWordNocache(MSH2,0x05890018,0x6100);
    MappedMemoryWriteWordNocache(MSH2,0x0589001c,0);
    MappedMemoryWriteWordNocache(MSH2,0x05890020,0x0300);
    MappedMemoryWriteWordNocache(MSH2,0x05890024,2);
    assert(!saturn_engine_frame());
    assert(Cs2Area->datatranspartition==&Cs2Area->partition[3]);
    for(unsigned i=0;i<TRANSFER_PREFIX;i+=4)
        assert(MappedMemoryReadLongNocache(MSH2,0x05818000)==transfer_word(i));
    MappedMemoryWriteLongNocache(MSH2,0x06040000u,0x13572468u);
    MappedMemoryWriteLongNocache(MSH2,0x05fe0000,0x25818000);
    MappedMemoryWriteLongNocache(MSH2,0x05fe0004,0x06040000);
    MappedMemoryWriteLongNocache(MSH2,0x05fe0008,TRANSFER_WORDS*4u);
    MappedMemoryWriteLongNocache(MSH2,0x05fe000c,2); /* fixed source, +4 destination */
    MappedMemoryWriteLongNocache(MSH2,0x05fe0014,2); /* HBlank IN */
    MappedMemoryWriteLongNocache(MSH2,0x05fe0010,0x100);
    assert(!saturn_engine_measure_media());
    int n=saturn_engine_capture_size();assert(n>0);
    uint8_t *state=malloc(n);assert(state && saturn_engine_capture(state,n)==n);
    uint32_t clock=Cs2Area->_statuscycles;
    transfer_finish();
    reject_transfers(state,n,d);
    reject_scu_interrupts(state,n);
    unsigned reads=d->reads;
    assert(!saturn_engine_restore_native(state,n) && d->reads==reads);
    assert(Cs2Area->_statuscycles==clock);
    transfer_finish();
    assert(!saturn_engine_end());
    void *other=NULL;assert(!posix_memalign(&other,32,bytes));
    assert(!saturn_engine_begin(other,bytes,&cfg));
    assert(saturn_engine_restore_native(state,n)==SATURN_ARGUMENT);
    assert(!saturn_engine_measure_media());
    reads=d->reads;
    assert(!saturn_engine_restore_native(state,n) && d->reads==reads);
    assert(Cs2Area->_statuscycles==clock);
    transfer_finish();
    assert(!saturn_engine_end());
    d->guard=0;free(other);free(state);
    printf("Saturn FAT%u partial CD read and pending HBlank SCU DMA replayed across arenas\n",d->fat32?32:16);
}

/* Real command scheduling and bus ports, not a call to a restore helper
 * masquerading as a CD command. A completed data cursor remains active
 * until an End Transfer command or GET+DELETE's extra read. */
static void cd_command(uint16_t cr1,uint16_t cr2,uint16_t cr3,uint16_t cr4)
{
    MappedMemoryWriteWordNocache(MSH2,0x05890018,cr1);
    MappedMemoryWriteWordNocache(MSH2,0x0589001c,cr2);
    MappedMemoryWriteWordNocache(MSH2,0x05890020,cr3);
    MappedMemoryWriteWordNocache(MSH2,0x05890024,cr4);
    assert(!saturn_engine_frame());
}
static uint8_t *take_state(int *bytes)
{
    *bytes=saturn_engine_capture_size();
    assert(*bytes>0);
    uint8_t *p=malloc((size_t)*bytes);
    assert(p && saturn_engine_capture(p,(size_t)*bytes)==*bytes);
    return p;
}
static void load_state(const uint8_t *state,int n,struct disk *d)
{
    unsigned reads=d->reads,calls=av;
    assert(!saturn_engine_restore_native(state,(size_t)n));
    assert(d->reads==reads && av==calls);
}
static uint32_t sector_word(unsigned lba,unsigned offset)
{
    uint32_t value=0;
    for(unsigned i=0;i<4;i++)value=(value<<8)|payload(lba,offset+i);
    return value;
}
static uint32_t written_word(unsigned word)
{return 0xa5390000u^(word*0x10203u);}
static void assert_cd_partition(unsigned selector,unsigned count)
{
    const partition_struct *p=&Cs2Area->partition[selector];
    assert(p->numblocks==count && p->size==(int)(2048u*count));
    for(unsigned i=0;i<MAX_BLOCKS;i++) {
        if(i<count) {
            assert(p->blocknum[i]<MAX_BLOCKS);
            assert(p->block[i]==Cs2Area->block+p->blocknum[i] && p->block[i]->size==2048);
        } else assert(!p->block[i] && p->blocknum[i]==255u);
    }
    assert(Cs2Area->blockfreespace==MAX_BLOCKS-count);
}
static void data_command_test(void *first,size_t bytes,struct disk *d,struct saturn_fat_cd *cd)
{
    struct saturn_engine_config cfg={.size=sizeof cfg,.bootstrap=1,.pal=d->fat32,.cd=cd};
    void *other=NULL;assert(!posix_memalign(&other,32,bytes));
    assert(!saturn_engine_begin(first,bytes,&cfg));
    assert(!saturn_engine_bootstrap(0,program,sizeof program,0x06001000u,0x06001000u));
    assert(!saturn_engine_measure_media());
    Cs2Area->outconcddev=Cs2Area->filter;
    Cs2Area->outconcddevnum=0;
    Cs2Area->filter[0].condtrue=3;
    d->guard=0;
    for(unsigned i=0;i<3;i++)
        assert(Cs2ReadUnFilteredSector(150+TRANSFER_LBA+i)==&Cs2Area->partition[3]);
    d->guard=1;
    assert_cd_partition(3,3);
    unsigned last_block=Cs2Area->partition[3].blocknum[2];
    /* GET+DELETE the middle sector only, capture before the final
     * word and again at the real completed-but-not-deleted cursor. */
    cd_command(0x6300,1,0x0300,1);
    assert(Cs2Area->datatranspartition==&Cs2Area->partition[3] && Cs2Area->datatranssectpos==1);
    for(unsigned i=0;i<2044;i+=4)
        assert(MappedMemoryReadLongNocache(MSH2,0x05818000)==sector_word(TRANSFER_LBA+1,i));
    int partial_n,terminal_n,after_n;
    uint8_t *partial=take_state(&partial_n);
    assert(MappedMemoryReadLongNocache(MSH2,0x05818000)==sector_word(TRANSFER_LBA+1,2044));
    assert(Cs2Area->datanumsecttrans==1 && Cs2Area->datatransoffset==0);
    uint8_t *terminal=take_state(&terminal_n);
    assert(MappedMemoryReadLongNocache(MSH2,0x05818000)==0);
    assert_cd_partition(3,2);
    assert(Cs2Area->partition[3].blocknum[1]==last_block);
    uint8_t *after=take_state(&after_n);
    for(unsigned reopen=0;reopen<2;reopen++) {
        if(reopen) {
            assert(!saturn_engine_begin(other,bytes,&cfg));
            assert(!saturn_engine_measure_media());
        }
        load_state(partial,partial_n,d);
        assert(MappedMemoryReadLongNocache(MSH2,0x05818000)==sector_word(TRANSFER_LBA+1,2044));
        assert(Cs2Area->datanumsecttrans==1 && !Cs2Area->datatransoffset);
        assert(MappedMemoryReadLongNocache(MSH2,0x05818000)==0);
        assert_cd_partition(3,2);
        load_state(terminal,terminal_n,d);
        assert(MappedMemoryReadLongNocache(MSH2,0x05818000)==0);
        assert_cd_partition(3,2);
        load_state(after,after_n,d);
        assert_cd_partition(3,2);
        /* The compacted block IDs must survive a second command and
         * a restore, not point to the freed middle sector. */
        cd_command(0x6100,0xffff,0x0300,1);
        for(unsigned i=0;i<2048;i+=4)
            assert(MappedMemoryReadLongNocache(MSH2,0x05818000)==sector_word(TRANSFER_LBA+2,i));
        int full_n;uint8_t *full=take_state(&full_n);
        load_state(full,full_n,d);
        assert(MappedMemoryReadLongNocache(MSH2,0x05818000)==0);
        free(full);
        cd_command(0x0600,0,0,0);
        assert(Cs2Area->reg.CR2==1024u);
        assert(Cs2Area->datatranstype==-1);
        if(!reopen)assert(!saturn_engine_end());
    }
    free(partial);free(terminal);free(after);
    /* Append two writable sectors to a nonempty partition. First
     * 31 words are in the snapshot; subsequent writes fill the two
     * new sectors without modifying either existing sector. */
    cd_command(0x6400,0,0x0300,2);
    assert(Cs2Area->datatranssectpos==2 && Cs2Area->datasectstotrans==2);
    assert_cd_partition(3,4);
    for(unsigned i=0;i<31;i++)MappedMemoryWriteLongNocache(MSH2,0x05818000,written_word(i));
    partial=take_state(&partial_n);
    for(unsigned i=31;i<1024;i++)MappedMemoryWriteLongNocache(MSH2,0x05818000,written_word(i));
    terminal=take_state(&terminal_n);
    for(unsigned reopen=0;reopen<2;reopen++) {
        if(reopen) {
            assert(!saturn_engine_begin(first,bytes,&cfg));
            assert(!saturn_engine_measure_media());
        }
        load_state(partial,partial_n,d);
        for(unsigned i=31;i<1024;i++)MappedMemoryWriteLongNocache(MSH2,0x05818000,written_word(i));
        assert(Cs2Area->datanumsecttrans==2 && !Cs2Area->datatransoffset);
        for(unsigned i=0;i<1024;i++) {
            const uint8_t *b=Cs2Area->partition[3].block[2+i/512u]->data+4u*(i%512u);
            uint32_t got=(uint32_t)b[0]<<24|(uint32_t)b[1]<<16|(uint32_t)b[2]<<8|b[3];
            assert(got==written_word(i));
        }
        load_state(terminal,terminal_n,d);
        assert(Cs2Area->datanumsecttrans==2 && !Cs2Area->datatransoffset);
        /* One extra write must not overrun or alter a completed sector. */
        MappedMemoryWriteLongNocache(MSH2,0x05818000,0xdeadbeefu);
        cd_command(0x0600,0,0,0);
        assert(Cs2Area->reg.CR2==2048u);
        assert_cd_partition(3,4);
        cd_command(0x6100,0,0x0300,4);
        for(unsigned i=0;i<2048;i++) {
            uint32_t want=i<512?sector_word(TRANSFER_LBA,i*4):
                          i<1024?sector_word(TRANSFER_LBA+2,(i-512)*4):written_word(i-1024);
            assert(MappedMemoryReadLongNocache(MSH2,0x05818000)==want);
        }
        assert(!saturn_engine_end());
    }
    free(other);free(partial);free(terminal);
    printf("Saturn FAT%u GET+DELETE nonzero offset, compacted block IDs, terminal GET and append PUT replay passed\n",d->fat32?32:16);
}
/* A pending READ FILE has the same sector cursor as PLAY, but must
 * assert EFLS as well as PEND at the end. Reopening resets playtype. */
static void read_file_test(void *first,size_t bytes,struct disk *d,struct saturn_fat_cd *cd)
{
    struct saturn_engine_config cfg={.size=sizeof cfg,.bootstrap=1,.pal=d->fat32,.cd=cd};
    void *other=NULL;assert(!posix_memalign(&other,32,bytes));
    assert(!saturn_engine_begin(first,bytes,&cfg));
    assert(!saturn_engine_bootstrap(0,program,sizeof program,0x06001000u,0x06001000u));
    assert(!saturn_engine_measure_media());
    Cs2Area->fileinfo[2].lba=150u+4u;
    Cs2Area->fileinfo[2].size=10u*2048u;
    Cs2Area->numfiles=3;
    Cs2Area->filter[3].condtrue=3;
    /* Guest register commands: overflow file ID, disconnected filter,
     * offset beyond EOF, then a genuine asynchronous READ FILE. */
    cd_command(0x7300,0,1,0);assert((Cs2Area->reg.CR1>>8)==0xff);
    cd_command(0x7400,0,0x1800,2);assert(Cs2Area->playtype==0);
    cd_command(0x7400,11,0x0300,2);assert(Cs2Area->playtype==0);
    Cs2Area->reg.HIRQ &= ~0x0200u; /* EFLS */
    cd_command(0x7400,0,0x0300,2);
    assert(Cs2Area->playtype==2 && Cs2Area->FAD<164u &&
           (Cs2Area->status&15u)==3u && !(Cs2Area->reg.HIRQ&0x0200u));
    int n;uint8_t *state=take_state(&n);
    unsigned expected_frames=0;
    while((Cs2Area->status&15u)==3u && expected_frames<20) {
        assert(!saturn_engine_frame());expected_frames++;
    }
    assert(expected_frames && expected_frames<20 && Cs2Area->FAD==164u);
    assert_cd_partition(3,10);
    assert(Cs2Area->reg.HIRQ&0x0200u);
    uint16_t hirq=Cs2Area->reg.HIRQ;
    for(unsigned reopen=0;reopen<2;reopen++) {
        if(reopen) {
            assert(!saturn_engine_begin(other,bytes,&cfg));assert(!saturn_engine_measure_media());
        }
        Cs2Area->playtype=1; /* prove restore overwrites the current mode */
        load_state(state,n,d);
        assert(Cs2Area->playtype==2);
        for(unsigned f=0;f<expected_frames;f++)assert(!saturn_engine_frame());
        assert(Cs2Area->FAD==164u && Cs2Area->reg.HIRQ==hirq);
        assert_cd_partition(3,10);
        cd_command(0x6100,0,0x0300,10);
        for(unsigned lba=4;lba<14;lba++)
            for(unsigned offset=0;offset<2048;offset+=4)
                assert(MappedMemoryReadLongNocache(MSH2,0x05818000)==sector_word(lba,offset));
        assert(!saturn_engine_end());
    }
    free(state);free(other);
    printf("Saturn FAT%u scheduled READ FILE completion and EFLS replay passed (%u frames)\n",d->fat32?32:16,expected_frames);
}
static uint16_t info_read(void)
{return MappedMemoryReadWordNocache(MSH2,0x05898000);}
static void info_test(void *first,size_t bytes,struct disk *d,struct saturn_fat_cd *cd)
{
    struct saturn_engine_config cfg={.size=sizeof cfg,.bootstrap=1,.pal=d->fat32,.cd=cd};
    void *other=NULL;assert(!posix_memalign(&other,32,bytes));
    /* One actual command for each information-transfer type. At the
     * last word, restore both in place and on a new arena, then read
     * one extra word to verify the transfer has ended without OOB. */
    for(unsigned type=0;type<5;type++) {
        assert(!saturn_engine_begin(first,bytes,&cfg));
        assert(!saturn_engine_bootstrap(0,program,sizeof program,0x06001000u,0x06001000u));
        assert(!saturn_engine_measure_media());
        uint16_t want[1524];unsigned words=0;
        if(!type) {
            u32 toc[102];assert(SaturnFatCD.ReadTOC(toc)==408);
            for(unsigned i=0;i<102;i++){want[2*i]=toc[i]>>16;want[2*i+1]=(uint16_t)toc[i];}
            words=204;cd_command(0x0200,0,0,0);
        } else if(type<=2) {
            /* Synthetic file table with a meaningful record at index
             * 255 (the last entry in the maximum 254-record response). */
            for(unsigned i=0;i<MAX_FILES;i++) {
                dirrec_struct *f=&Cs2Area->fileinfo[i];
                f->lba=0x12340000u+i;f->size=0x56780000u+i*4u;
                f->interleavegapsize=(uint8_t)i;f->fileunitsize=(uint8_t)(i^0x5a);
                f->flags=(uint8_t)(i^0x39);
            }
            unsigned start=type==1?255u:2u;
            for(unsigned i=start;i<MAX_FILES;i++) {
                want[words++]=0x1234;want[words++]=(uint16_t)i;
                want[words++]=0x5678;want[words++]=(uint16_t)(i*4u);
                want[words++]=(uint16_t)((i<<8)|(i^0x5a));
                want[words++]=(uint16_t)((i<<8)|(i^0x39));
            }
            cd_command(0x7300,0,type==1?0:0xff,type==1?255:0xffff);
        } else if(type==3) {
            cd_command(0x0200,0,0,0);
            cd_command(0x2000,0,0,0);
            words=5;
            for(unsigned i=0;i<words;i++)
                want[i]=(uint16_t)((Cs2Area->transscodeq[2*i]<<8)|Cs2Area->transscodeq[2*i+1]);
        } else {
            for(unsigned i=0;i<96;i++)Cs2Area->workblock.data[2352+i]=(uint8_t)i;
            cd_command(0x2001,0,0,0);
            assert(Cs2Area->reg.CR4==0);
            words=12;
            for(unsigned i=0;i<words;i++)want[i]=(uint16_t)((2*i<<8)|(2*i+1));
        }
        assert(words>0 && Cs2Area->infotranstype==(int)type);
        for(unsigned i=0;i+1<words;i++)assert(info_read()==want[i]);
        int n;uint8_t *state=take_state(&n);
        for(unsigned reopen=0;reopen<2;reopen++) {
            if(reopen) {
                assert(!saturn_engine_begin(other,bytes,&cfg));
                assert(!saturn_engine_measure_media());
            }
            load_state(state,n,d);
            assert(info_read()==want[words-1]);
            assert(Cs2Area->infotranstype==-1 && !Cs2Area->transfercount && info_read()==0);
            if(type==4) {
                /* The next group is stateful and must restart from the
                 * captured group, including wrap after the fourth. */
                for(unsigned group=1;group<=5;group++) {
                    cd_command(0x2001,0,0,0);
                    assert(Cs2Area->reg.CR4==(group&3u));
                    for(unsigned i=0;i<12;i++) {
                        unsigned b=(group&3u)*24u+2u*i;
                        assert(info_read()==(uint16_t)(((b&63u)<<8)|((b+1u)&63u)));
                    }
                    assert(info_read()==0);
                }
            }
            assert(!saturn_engine_end());
        }
        free(state);
    }
    free(other);
    printf("Saturn FAT%u TOC, 1/254 file-info records, Q and wrapped R-W subcode final-word replay passed\n",d->fat32?32:16);
}
/* Keep file size, clusters and all track extents identical. Change
 * only the product field of this synthetic disc between admissions. */
static void replay_disc_identity(void *memory,size_t bytes,struct disk *d,
                                 struct saturn_fat_cd *cd,size_t ip)
{
    struct saturn_engine_config cfg={.size=sizeof cfg,.bootstrap=1,.cd=cd};
    d->guard=1;
    assert(!saturn_engine_begin(memory,bytes,&cfg));
    assert(!saturn_engine_bootstrap(0,program,sizeof program,0x06001000u,0x06001000u));
    assert(!saturn_engine_frame());
    SaturnFatCD.SetStatus(CDCORE_OPEN);
    int n=saturn_engine_capture_size();assert(n>0);
    uint8_t *state=malloc(n);assert(state && saturn_engine_capture(state,n)==n);
    /* A failed scan leaves a healthy session and no usable partial ID. */
    d->fail_data_at=d->data_reads+4u;
    assert(saturn_engine_measure_media()==SATURN_IO);
    d->fail_data_at=0;
    assert(saturn_engine_restore_native(state,n)==SATURN_ARGUMENT);
    assert(!saturn_engine_measure_media());
    assert(saturn_engine_restore_native(state,n)==SATURN_ARGUMENT);
    unsigned reads=d->reads;
    assert(!saturn_engine_measure_media() && d->reads==reads);
    assert(saturn_engine_capture(state,n)==n);
    SaturnFatCD.SetStatus(CDCORE_NORMAL);
    assert(!saturn_engine_restore_native(state,n) && d->reads==reads);
    assert(SaturnFatCD.GetStatus()==CDCORE_OPEN);
    assert(!saturn_engine_end());
    d->bytes[ip+0x20]^=1;
    assert(!saturn_engine_begin(memory,bytes,&cfg));
    assert(!saturn_engine_measure_media());
    reads=d->reads;
    assert(saturn_engine_restore_native(state,n)==SATURN_ARGUMENT && d->reads==reads);
    assert(SaturnFatCD.GetStatus()==CDCORE_NORMAL);
    assert(!saturn_engine_bootstrap(0,program,sizeof program,0x06001000u,0x06001000u));
    assert(!saturn_engine_frame() && !saturn_engine_end());
    d->bytes[ip+0x20]^=1;
    size_t last=(size_t)cluster_lba(d,d->first+2u*(CD_SECTORS*4u-1u))*512u+511u;
    d->bytes[last]^=1;
    assert(!saturn_engine_begin(memory,bytes,&cfg));
    assert(!saturn_engine_measure_media());
    assert(saturn_engine_restore_native(state,n)==SATURN_ARGUMENT);
    assert(!saturn_engine_end());
    d->bytes[last]^=1;
    /* Reopen after physically relocating the first cluster. A change of
     * FAT placement alone must not change the logical disc identity. */
    d->guard=0;
    uint8_t *dir=d->bytes+(size_t)d->directory*512u;
    uint32_t relocated=d->first+1u;
    uint8_t *dest=d->bytes+(size_t)cluster_lba(d,relocated)*512u;
    memcpy(dest,d->bytes+ip,512u);
    link_cluster(d,relocated,d->first+2u);link_cluster(d,d->first,0);
    entry(dir,"ORIGINALISO",0,relocated,CD_SECTORS*2048u);
    fat_vol mounted;struct saturn_fat_cd moved;
    assert(!fat_mount(&mounted,bread,d));
    assert(!saturn_fat_cd_open(&mounted,"/roms/saturn/original.iso",&moved));
    cfg.cd=&moved;d->guard=1;
    assert(!saturn_engine_begin(memory,bytes,&cfg));
    assert(!saturn_engine_measure_media());
    assert(!saturn_engine_restore_native(state,n) && SaturnFatCD.GetStatus()==CDCORE_OPEN);
    assert(!saturn_engine_end());
    d->guard=0;
    memset(dest,0,512u);link_cluster(d,relocated,0);link_cluster(d,d->first,d->first+2u);
    entry(dir,"ORIGINALISO",0,d->first,CD_SECTORS*2048u);
    free(state);
    printf("Saturn FAT%u content mismatch, scan retry, cached restore and relocated disc passed\n",d->fat32?32:16);
}
static void add_file(struct disk *d,uint32_t directory,unsigned slot,const char *name,const void *bytes,uint32_t size)
{
    assert(slot<16&&size);uint32_t first=d->next,blocks=(size+511u)/512u;
    assert(first+blocks*2u<d->sectors-d->data);
    const uint8_t *p=bytes;
    for(uint32_t i=0;i<blocks;i++) {
        uint32_t cluster=first+i*2u,n=size-i*512u;if(n>512)n=512;
        link_cluster(d,cluster,i+1u==blocks?(d->fat32?0x0fffffffu:0xffffu):cluster+2u);
        memcpy(d->bytes+(size_t)cluster_lba(d,cluster)*512u,p+i*512u,n);
    }
    d->next+=blocks*2u;entry(d->bytes+(size_t)directory*512u+slot*32u,name,0,first,size);
}
static void pcm_sector(uint32_t lba,uint8_t out[2352])
{
    for(unsigned i=0;i<588;i++)for(unsigned channel=0;channel<2;channel++) {
        int value=(int)((lba*101u+i*7u+channel*13u)%3001u)-1500;
        put16(out+i*4u+channel*2u,(uint16_t)value);
    }
    /* Valid AUDIO can look like a data header. Only its declared track type
     * may choose the CS2 -> SCSP route; never modify these PCM bytes. */
    out[0]=out[11]=0;memset(out+1,0xff,10);
}
static void cue_fixtures(struct disk *d,fat_vol *vol)
{
    struct saturn_fat_cd iso;assert(!saturn_fat_cd_open(vol,"/roms/saturn/original.iso",&iso));
    const unsigned sectors=24+98;uint8_t *raw=malloc(sectors*2352u);assert(raw);
    for(unsigned lba=0;lba<24;lba++)assert(!ps1_disc_read(&iso.media.data,lba,raw+lba*2352u,2352));
    for(unsigned lba=24;lba<sectors;lba++)pcm_sector(lba,raw+lba*2352u);
    add_file(d,d->directory,3,"DATA    BIN",raw,32u*2352u);
    const char stored[]="FILE \"DATA.BIN\" BINARY\nTRACK 01 MODE1/2352\nINDEX 01 00:00:00\nTRACK 02 AUDIO\nINDEX 00 00:00:24\nINDEX 01 00:00:26\n";
    add_file(d,d->directory,4,"STORED  CUE",stored,sizeof stored-1);
    uint32_t sub=d->next;d->next+=2;link_cluster(d,sub,d->fat32?0x0fffffffu:0xffffu);
    entry(d->bytes+(size_t)d->directory*512u+5u*32u,"TRACKS     ",1,sub,0);
    uint8_t audio[7u*2352u];memset(audio,0xa7,2352);
    for(unsigned i=0;i<6;i++)memcpy(audio+(i+1u)*2352u,raw+(26u+i)*2352u,2352);
    add_file(d,cluster_lba(d,sub),0,"AUDIO   BIN",audio,sizeof audio);
    const char mixed[]="FILE \"ORIGINAL.ISO\" BINARY\nTRACK 01 MODE1/2048\nINDEX 01 00:00:00\nFILE \"tracks/audio.bin\" BINARY\nTRACK 02 AUDIO\nPREGAP 00:00:02\nINDEX 01 00:00:01\n";
    add_file(d,d->directory,6,"MIXED   CUE",mixed,sizeof mixed-1);
    add_file(d,d->directory,7,"DATAONLYBIN",raw,24u*2352u);
    add_file(d,d->directory,8,"MAX     BIN",raw,sectors*2352u);
    char cue[4096];int n=snprintf(cue,sizeof cue,"FILE \"MAX.BIN\" BINARY\nTRACK 01 MODE1/2352\nINDEX 01 00:00:00\n");
    assert(n>0);
    for(unsigned track=2;track<=99;track++) {
        unsigned lba=track+22u;
        int k=snprintf(cue+n,sizeof cue-(size_t)n,"TRACK %02u AUDIO\nINDEX 01 %02u:%02u:%02u\n",track,lba/4500u,lba/75u%60u,lba%75u);
        assert(k>0&&(size_t)k<sizeof cue-(size_t)n);n+=k;
    }
    add_file(d,d->directory,9,"MAX     CUE",cue,(uint32_t)n);
    const char escape[]="FILE \"../DATA.BIN\" BINARY\nTRACK 01 MODE1/2352\nINDEX 01 00:00:00\n";
    add_file(d,d->directory,10,"ESCAPE  CUE",escape,sizeof escape-1);
    const char mode2[]="FILE \"DATA.BIN\" BINARY\nTRACK 01 MODE2/2352\nINDEX 01 00:00:00\n";
    add_file(d,d->directory,11,"MODE2   CUE",mode2,sizeof mode2-1);
    uint8_t oversized[4097];memset(oversized,'x',sizeof oversized);
    add_file(d,d->directory,12,"TOOBIG  CUE",oversized,sizeof oversized);
    add_file(d,d->directory,13,"PARTIAL BIN",raw,32u*2352u-1u);
    const char truncated[]="FILE \"PARTIAL.BIN\" BINARY\nTRACK 01 MODE1/2352\nINDEX 01 00:00:00\n";
    add_file(d,d->directory,14,"TRUNC   CUE",truncated,sizeof truncated-1);
    free(raw);
}
/* Three queued sectors, with a non-sector-aligned playback cursor after
 * frame one. Consume the next frame, rewind and require identical stereo
 * PCM without re-reading the sector or publishing any callback on load. */
static void replay_audio(struct disk *disk,unsigned pal)
{
    assert(!saturn_engine_measure_media());
    int n=saturn_engine_capture_size();assert(n>0);
    uint8_t *state=malloc(n);assert(state && saturn_engine_capture(state,n)==n);
    int16_t expected[882*2];
    pcm_frames=0;record_pcm=1;
    assert(!saturn_engine_frame() && pcm_frames==(pal?882u:735u));
    memcpy(expected,pcm,pcm_frames*4u);
    size_t i=0;
    while(i<pcm_frames*2u && !expected[i])++i;
    assert(i<pcm_frames*2u);
    unsigned reads=disk->reads,callbacks=av;
    pcm_frames=0;
    assert(!saturn_engine_restore_native(state,n));
    assert(av==callbacks && disk->reads==reads && !pcm_frames);
    assert(!saturn_engine_frame() && pcm_frames==(pal?882u:735u));
    assert(!memcmp(expected,pcm,pcm_frames*4u));record_pcm=0;
    /* Leave the original amount pending for the close/reopen isolation test. */
    assert(!saturn_engine_restore_native(state,n));
    free(state);
}
/* A second, fragmented file ends partway through its final sector.
 * File data is significant, FAT padding is not. A broken final link
 * must never count as a successful read of the complete chain. */
static void audio_identity(void *memory,size_t bytes,struct disk *d,fat_vol *vol)
{
    struct saturn_fat_cd cd;
    assert(!saturn_fat_cd_open(vol,"/roms/saturn/mixed.cue",&cd));
    assert(cd.media.file_count==2);
    const fat_file *f=&cd.media.source[1].file;
    uint32_t last=f->first_clus+2u*((f->size-1u)/512u);
    size_t tail=(size_t)cluster_lba(d,last)*512u+(f->size-1u)%512u;
    assert(tail%512u!=511);
    struct saturn_engine_config cfg={.size=sizeof cfg,.bootstrap=1,.cd=&cd};
    d->guard=1;
    assert(!saturn_engine_begin(memory,bytes,&cfg));
    assert(!saturn_engine_measure_media());
    int n=saturn_engine_capture_size();
    assert(n>0);
    uint8_t *state=malloc(n);
    assert(state && saturn_engine_capture(state,n)==n && !saturn_engine_end());
    for(unsigned padding=0;padding<2;padding++) {
        d->bytes[tail+padding]^=1;
        assert(!saturn_engine_begin(memory,bytes,&cfg));
        assert(!saturn_engine_measure_media());
        unsigned reads=d->reads;
        int rc=saturn_engine_restore_native(state,n);
        assert(rc==(padding?SATURN_OK:SATURN_ARGUMENT) && d->reads==reads);
        assert(!saturn_engine_end());
        d->bytes[tail+padding]^=1;
    }
    const uint32_t eoc=d->fat32?0x0fffffffu:0xffffu;
    for(unsigned cycle=0;cycle<2;cycle++) {
        if(cycle)link_cluster(d,last,f->first_clus);
        else link_cluster(d,f->first_clus,eoc);
        assert(!saturn_engine_begin(memory,bytes,&cfg));
        assert(saturn_engine_measure_media()==SATURN_IO);
        assert(saturn_engine_restore_native(state,n)==SATURN_ARGUMENT);
        assert(!saturn_engine_end());
        link_cluster(d,last,eoc);link_cluster(d,f->first_clus,f->first_clus+2u);
    }
    d->guard=0;free(state);
    printf("Saturn FAT%u second audio source, sector padding and damaged chains passed\n",d->fat32?32:16);
}
static void cue_tests(void *memory,size_t bytes,struct disk *d,fat_vol *vol)
{
    cue_fixtures(d,vol);uint32_t original_hash=image_hash(d);
    audio_identity(memory,bytes,d,vol);
    struct saturn_fat_cd cd,prior;memset(&prior,0x5a,sizeof prior);
    const char *invalid[]={"escape.cue","mode2.cue","toobig.cue","trunc.cue"};
    for(unsigned i=0;i<4;i++) {
        char path[80];assert(snprintf(path,sizeof path,"/roms/saturn/%s",invalid[i])>0);cd=prior;
        assert(saturn_fat_cd_open(vol,path,&cd)==PS1_DISC_FORMAT&&!memcmp(&cd,&prior,sizeof cd));
    }
    const char *paths[]={"/roms/saturn/stored.cue","/roms/saturn/mixed.cue","/roms/saturn/max.cue","/roms/saturn/dataonly.bin"};
    const unsigned tracks[]={2,2,99,1},total[]={32,32,122,24},first_audio[]={26,26,24,0};
    for(unsigned profile=0;profile<4;profile++)for(unsigned pal=0;pal<2;pal++) {
        assert(!saturn_fat_cd_open(vol,paths[profile],&cd));
        assert(cd.media.track_count==tracks[profile]&&cd.media.sectors==total[profile]&&cd.media.data.sectors==24);
        struct saturn_engine_config cfg={.size=sizeof cfg,.pal=pal,.bootstrap=1,.video=show,.audio=sound,.cd=&cd};
        if(profile<3) {
            struct saturn_fat_cd bad=cd;bad.media.track[1].stored_pregap=bad.media.track[1].first_sector+1u;
            cfg.cd=&bad;unsigned reads=d->reads;
            assert(saturn_engine_begin(memory,bytes,&cfg)==SATURN_ARGUMENT&&!saturn_engine_retained()&&reads==d->reads);
            cfg.cd=&cd;
        }
        d->guard=1;assert(!saturn_engine_begin(memory,bytes,&cfg));d->guard=0;
        struct {uint32_t before[8],words[102],after[8];} toc;
        struct {uint8_t before[32];CDInterfaceToc10 rows[102];uint8_t after[32];} toc10;
        memset(&toc,0xa5,sizeof toc);memset(&toc10,0xa5,sizeof toc10);
        assert(SaturnFatCD.ReadTOC(toc.words)==408&&SaturnFatCD.ReadTOC10(toc10.rows)==(int)(tracks[profile]+3u));
        for(unsigned i=0;i<tracks[profile];i++) {
            unsigned start=!i?0:profile==2?23u+i:26u,ctrl=i?0x01:0x41;
            assert(toc.words[i]==((ctrl<<24)|(start+150u)));
            assert(toc10.rows[i+3].point==i+1u&&toc10.rows[i+3].ctrladr==ctrl);
            assert(toc10.rows[i+3].pmin==(start+150u)/4500u&&toc10.rows[i+3].psec==(start+150u)/75u%60u&&toc10.rows[i+3].pframe==(start+150u)%75u);
        }
        unsigned last_ctrl=tracks[profile]>1?0x01000000u:0x41000000u;
        assert(toc.words[99]==0x41010000u&&toc.words[100]==(last_ctrl|(tracks[profile]<<16)));
        assert(toc.words[101]==(last_ctrl|(total[profile]+150u)));
        assert(toc10.rows[0].point==0xa0&&toc10.rows[0].pmin==1&&toc10.rows[1].pmin==tracks[profile]);
        assert(toc10.rows[2].pmin==(total[profile]+150u)/4500u&&toc10.rows[2].psec==(total[profile]+150u)/75u%60u&&toc10.rows[2].pframe==(total[profile]+150u)%75u);
        all_bytes((uint8_t *)toc.before,sizeof toc.before,0xa5);all_bytes((uint8_t *)toc.after,sizeof toc.after,0xa5);
        all_bytes(toc10.before,sizeof toc10.before,0xa5);all_bytes(toc10.after,sizeof toc10.after,0xa5);
        if(profile<2) {
            uint8_t frame[2448+64],expected[2352];memset(frame,0xa5,sizeof frame);
            unsigned reads=d->reads;assert(SaturnFatCD.ReadSectorFAD(174,frame+32));
            if(profile==1){all_bytes(frame+32,2448,0);assert(d->reads==reads);}
            else {pcm_sector(24,expected);assert(!memcmp(frame+32,expected,2352));all_bytes(frame+32+2352,96,0);}
            all_bytes(frame,32,0xa5);all_bytes(frame+32+2448,32,0xa5);
        }
        uint8_t data[2048];d->guard=1;assert(!saturn_engine_cd_read(17,data,sizeof data));
        assert(!memcmp(data,program,sizeof program));
        assert(!saturn_engine_bootstrap(0,data,sizeof program,0x06001000u,0x06001000u));
        unsigned reads=d->reads;
        assert(saturn_engine_cd_audio(0)==SATURN_ARGUMENT&&saturn_engine_cd_audio(total[profile])==SATURN_ARGUMENT&&reads==d->reads);
        if(profile<3) {
            assert(saturn_engine_cd_read(first_audio[profile],data,sizeof data)==SATURN_ARGUMENT&&reads==d->reads);
            for(unsigned i=0;i<3;i++)assert(!saturn_engine_cd_audio(first_audio[profile]+i));
        }
        pcm_frames=0;record_pcm=1;silence=profile==3;
        assert(!saturn_engine_frame());record_pcm=silence=0;
        assert(pcm_frames==(pal?882u:735u));
        if(profile<3) {
            uint8_t expected[3u*2352u];
            for(unsigned i=0;i<3;i++)pcm_sector(first_audio[profile]+i,expected+i*2352u);
            for(size_t i=0;i<pcm_frames;i++)for(unsigned channel=0;channel<2;channel++) {
                size_t at=i*4u+channel*2u;
                assert(pcm[i*2u+channel]==(int16_t)((uint16_t)expected[at]|(uint16_t)expected[at+1]<<8));
            }
        }
        uint32_t counter=0;assert(!saturn_engine_read32(0x06008000u,&counter)&&counter>0);
        if(profile<3)replay_audio(d,pal);
        assert(saturn_engine_cd_audio(profile<3?first_audio[profile]:24)==SATURN_ARGUMENT);
        assert(!saturn_engine_end()&&!saturn_engine_retained());d->guard=0;
        /* More than one audio sector remains queued. A fresh no-disc machine
         * must produce silence, never PCM from the previous borrowed medium. */
        cfg.cd=0;assert(!saturn_engine_begin(memory,bytes,&cfg));
        assert(!saturn_engine_bootstrap(0,program,sizeof program,0x06001000u,0x06001000u));
        silence=1;assert(!saturn_engine_frame());silence=0;assert(!saturn_engine_end());
        if(profile<3) {
            cfg.cd=&cd;d->guard=1;assert(!saturn_engine_begin(memory,bytes,&cfg));
            d->fail_data_at=d->data_reads+2u;av=0;
            assert(saturn_engine_cd_audio(first_audio[profile])==SATURN_ENGINE);
            all_bytes(Cs2Area->workblock.data,2448,0);
            reads=d->reads;assert(saturn_engine_frame()==SATURN_ENGINE&&!av&&reads==d->reads);
            assert(!saturn_engine_end()&&!saturn_engine_retained());d->fail_data_at=d->guard=0;
            run_frame(memory,bytes,d,&cfg);
        }
        printf("Saturn real FAT%u CUE/BIN typed TOC/CS2/SCSP exact PCM, pregaps, short-read park, silent reopen and SH-2 passed: PAL=%u tracks=%u profile=%u\n",d->fat32?32:16,pal,tracks[profile],profile);
    }
    assert(!vol->wr&&image_hash(d)==original_hash);
}
static void be32(uint8_t *p,uint32_t value)
{p[0]=value>>24;p[1]=value>>16;p[2]=value>>8;p[3]=value;}
static uint8_t *bios_fixture(struct disk *d,uint32_t entry_pc)
{
    uint8_t *image=malloc(SATURN_BIOS_BYTES);assert(image);
    for(unsigned i=0;i<SATURN_BIOS_BYTES;i++)image[i]=(uint8_t)(i*13u+(i>>9)+37u);
    be32(image,entry_pc);be32(image+4,0x060ff000u);
    be32(image+8,entry_pc);be32(image+12,0x060ff000u);
    /* No manual CPU bootstrap: the real power-on vector loads this ROM loop.
     * MOV.L R15,@(4,R1) records the actual reset stack as well as a RAM counter. */
    const uint8_t rom_program[]={0xd1,0x03,0x11,0xf1,0xe0,0x00,0x70,0x01,0x21,0x02,
        0xaf,0xfc,0x00,0x09,0x00,0x09,0x06,0x00,0x80,0x00};
    memcpy(image+0x100,rom_program,sizeof rom_program);
    uint32_t directory=d->next;d->next+=2;link_cluster(d,directory,d->fat32?0x0fffffffu:0xffffu);
    uint32_t root=d->fat32?cluster_lba(d,2):d->root;
    entry(d->bytes+(size_t)root*512u+32,"BIOS       ",1,directory,0);
    uint32_t first=d->next;
    add_file(d,cluster_lba(d,directory),0,"SATURN  BIN",image,SATURN_BIOS_BYTES);
    uint8_t *dir=d->bytes+(size_t)cluster_lba(d,directory)*512u;
    entry(dir+32,"SHORT   BIN",0,first,SATURN_BIOS_BYTES-1u);
    entry(dir+64,"LONG    BIN",0,first,SATURN_BIOS_BYTES+1u);
    entry(dir+96,"EMPTY   BIN",0,0,0);
    return image;
}
static void bios_frame(uint32_t entry_pc)
{
    sh2regs_struct regs;SH2GetRegisters(MSH2,&regs);
    assert(regs.PC==entry_pc&&regs.R[15]==0x060ff000u&&!yabsys.emulatebios);
    unsigned first_video=video_callbacks,first_audio=audio_callbacks;
    assert(!saturn_engine_frame());uint32_t counter=0,stack=0;
    assert(!saturn_engine_read32(0x06008000u,&counter)&&counter>0);
    assert(!saturn_engine_read32(0x06008004u,&stack)&&stack==0x060ff000u);
    assert(video_callbacks>first_video&&audio_callbacks>first_audio);
}
static void bios_tests(void *memory,size_t bytes,struct disk *d,fat_vol *cd_vol)
{
    uint32_t entry_pc=d->fat32?0x20000100u:0x00000100u;
    uint8_t *image=bios_fixture(d,entry_pc);uint32_t original_hash=image_hash(d);
    fat_vol vol;assert(!fat_mount(&vol,bread,d));
    struct saturn_bios rom,prior;memset(&prior,0x5a,sizeof prior);rom=prior;
    const char *invalid[]={"bios/saturn.bin","/bios/../saturn.bin","/bios//saturn.bin","/bios/./saturn.bin","/bios/saturn.bin/"};
    for(unsigned i=0;i<sizeof(invalid)/sizeof(*invalid);i++) {
        unsigned reads=d->reads;assert(saturn_bios_open(&vol,invalid[i],&rom)==SATURN_BIOS_ARGUMENT);
        assert(reads==d->reads&&!memcmp(&rom,&prior,sizeof rom));
    }
    char long_path[256];memset(long_path,'a',sizeof long_path);long_path[0]='/';
    assert(saturn_bios_open(&vol,long_path,&rom)==SATURN_BIOS_ARGUMENT&&!memcmp(&rom,&prior,sizeof rom));
    assert(saturn_bios_open(&vol,"/bios/short.bin",&rom)==SATURN_BIOS_FORMAT);
    assert(saturn_bios_open(&vol,"/bios/long.bin",&rom)==SATURN_BIOS_FORMAT);
    assert(saturn_bios_open(&vol,"/bios/empty.bin",&rom)==SATURN_BIOS_FORMAT);
    assert(saturn_bios_open(&vol,"/bios/missing.bin",&rom)==SATURN_BIOS_IO&&!memcmp(&rom,&prior,sizeof rom));
    assert(!saturn_bios_open(&vol,"/BIOS/SATURN.BIN",&rom));
    uint8_t *raw=malloc(SATURN_BIOS_BYTES+64u);assert(raw);memset(raw,0xa5,SATURN_BIOS_BYTES+64u);
    unsigned reads=d->reads;
    assert(saturn_bios_read(&rom,raw+32,SATURN_BIOS_BYTES-1u)==SATURN_BIOS_ARGUMENT);
    assert(saturn_bios_read(&rom,&vol,SATURN_BIOS_BYTES)==SATURN_BIOS_ARGUMENT&&reads==d->reads);
    all_bytes(raw,SATURN_BIOS_BYTES+64u,0xa5);
    d->fail_data_at=d->data_reads+2u;
    assert(saturn_bios_read(&rom,raw+32,SATURN_BIOS_BYTES)==SATURN_BIOS_IO);
    all_bytes(raw+32,SATURN_BIOS_BYTES,0);all_bytes(raw,32,0xa5);all_bytes(raw+32+SATURN_BIOS_BYTES,32,0xa5);
    d->fail_data_at=0;
    assert(!saturn_bios_read(&rom,raw+32,SATURN_BIOS_BYTES)&&!memcmp(raw+32,image,SATURN_BIOS_BYTES));
    free(raw);
    struct saturn_fat_cd cd;assert(!saturn_fat_cd_open(cd_vol,"/roms/saturn/mixed.cue",&cd));
    for(unsigned pal=0;pal<2;pal++)for(unsigned bootstrap=0;bootstrap<2;bootstrap++)for(unsigned with_cd=0;with_cd<2;with_cd++) {
        assert(!fat_mount(&vol,bread,d));assert(!saturn_bios_open(&vol,"/bios/saturn.bin",&rom));
        struct saturn_engine_config cfg={.size=sizeof cfg,.pal=pal,.bootstrap=bootstrap,
            .video=show,.audio=sound,.cd=with_cd?&cd:0,.boot_rom=&rom};
        d->guard=1;assert(!saturn_engine_begin(memory,bytes,&cfg));
        assert(BiosRom&&(uintptr_t)BiosRom>=(uintptr_t)memory&&(uintptr_t)BiosRom-(uintptr_t)memory<=bytes-SATURN_BIOS_BYTES);
        /* Discard the selection and withdraw its FAT volume before execution.
         * Every byte and both reset registers must now come from the owned ROM. */
        memset(&rom,0,sizeof rom);vol.mounted=0;vol.rd=0;vol.ctx=0;
        for(unsigned i=0;i<SATURN_BIOS_BYTES;i++)assert(BiosRomMemoryReadByte(i)==image[i]);
        if(!bootstrap) {
            uint8_t data[2048];reads=d->reads;
            assert(saturn_engine_bootstrap(0,program,sizeof program,0x06001000u,0x06001000u)==SATURN_ARGUMENT);
            assert(saturn_engine_cd_read(0,data,sizeof data)==SATURN_ARGUMENT&&saturn_engine_cd_audio(26)==SATURN_ARGUMENT&&reads==d->reads);
        }
        bios_frame(entry_pc);
        if(!bootstrap) {
            if(with_cd)assert(!saturn_engine_measure_media());
            int n=saturn_engine_capture_size();assert(n>0);
            uint8_t *state=malloc(n);assert(state && saturn_engine_capture(state,n)==n);
            uint32_t expected,actual;
            assert(!saturn_engine_frame() && !saturn_engine_read32(0x06008000u,&expected));
            assert(!saturn_engine_reset());
            unsigned before=av;
            assert(!saturn_engine_restore_native(state,n) && before==av);
            assert(!saturn_engine_frame() && !saturn_engine_read32(0x06008000u,&actual));
            assert(actual==expected && !saturn_engine_backup_dirty());
            free(state);
        }

        for(unsigned i=0;i<SATURN_BIOS_BYTES;i++)assert(BiosRomMemoryReadByte(i)==image[i]);
        assert(!saturn_engine_end()&&!saturn_engine_retained());d->guard=0;
        printf("Saturn real FAT%u exact BIOS -> owned T2 ROM -> SH-2 reset PC/SP, source withdrawal, ROM bytes and AV passed: PAL=%u bootstrap=%u cd=%u\n",d->fat32?32:16,pal,bootstrap,with_cd);
    }
    for(unsigned pal=0;pal<2;pal++) {
        assert(!fat_mount(&vol,bread,d));assert(!saturn_bios_open(&vol,"/bios/saturn.bin",&rom));
        struct saturn_engine_config cfg={.size=sizeof cfg,.pal=pal,.video=show,.audio=sound,.boot_rom=&rom};
        struct saturn_bios bad=rom;bad.file.size--;cfg.boot_rom=&bad;reads=d->reads;
        assert(saturn_engine_begin(memory,bytes,&cfg)==SATURN_ARGUMENT&&!saturn_engine_retained()&&reads==d->reads);
        cfg.boot_rom=(const struct saturn_bios *)memory;
        assert(saturn_engine_begin(memory,bytes,&cfg)==SATURN_ARGUMENT&&!saturn_engine_retained()&&reads==d->reads);
        bad=rom;bad.file.v=memory;cfg.boot_rom=&bad;
        assert(saturn_engine_begin(memory,bytes,&cfg)==SATURN_ARGUMENT&&!saturn_engine_retained()&&reads==d->reads);
        cfg.boot_rom=&rom;d->guard=d->capture_bios=1;d->bios_seen=0;d->fail_data_at=d->data_reads+2u;av=0;
        assert(saturn_engine_begin(memory,bytes,&cfg)==SATURN_ENGINE&&!saturn_engine_retained()&&!av);
        assert(d->bios_seen&&(uintptr_t)d->bios_seen>=(uintptr_t)memory&&(uintptr_t)d->bios_seen-(uintptr_t)memory<=bytes-SATURN_BIOS_BYTES);
        all_bytes(d->bios_seen,SATURN_BIOS_BYTES,0);
        d->fail_data_at=d->capture_bios=d->guard=0;
        assert(saturn_engine_frame()==SATURN_ENGINE);
        d->guard=1;assert(!saturn_engine_begin(memory,bytes,&cfg));bios_frame(entry_pc);
        assert(!saturn_engine_end());d->guard=0;
        unsigned covered=0;
        for(size_t fail=1;fail<=256;fail++) {
            assert(!saturn_arena_fail_after(fail));d->guard=1;av=0;
            int rc=saturn_engine_begin(memory,bytes,&cfg);
            if(!rc){assert(!saturn_engine_end());d->guard=0;break;}
            assert(rc==SATURN_ENGINE&&!saturn_engine_retained()&&!av);d->guard=0;
            assert(!saturn_arena_fail_after(0));d->guard=1;
            assert(!saturn_engine_begin(memory,bytes,&cfg));bios_frame(entry_pc);
            assert(!saturn_engine_end()&&!saturn_engine_retained());d->guard=0;++covered;assert(fail<256);
        }
        assert(!saturn_arena_fail_after(0)&&covered>20);
        printf("Saturn real FAT%u BIOS size/alias rejection, partial-ROM zeroing, no-frame failure and immediate reset-vector retry passed: PAL=%u allocation-failures=%u\n",d->fat32?32:16,pal,covered);
    }
    assert(!cd_vol->wr&&image_hash(d)==original_hash);free(image);
}
int main(void)
{
    assert(!saturn_stack_seed(UINT32_C(0x6ba79100))&&saturn_stack_ready());
    const size_t bytes=SATURN_ENGINE_ARENA_MIN;uint8_t *allocation;
    assert(!posix_memalign((void **)&allocation,32,bytes+64));uint8_t *memory=allocation+32;
    for(unsigned fat32=0;fat32<2;fat32++) {
        struct disk d;make_disk(&d,fat32);fat_vol vol;
        uint32_t original_hash=image_hash(&d);
        assert(!fat_mount(&vol,bread,&d)&&vol.is_fat32==fat32&&!vol.wr);
        struct saturn_fat_cd cd,prior;memset(&prior,0x5a,sizeof prior);cd=prior;
        const char *bad[]={"roms/saturn/original.iso","/roms/../saturn/original.iso","/roms//saturn/original.iso",
            "/roms/saturn/./original.iso","/roms/saturn/original.zip","/roms/saturn/original.iso/"};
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
        assert(cd.media.data.sectors==CD_SECTORS&&cd.media.data.mode==PS1_DISC_MODE1);
        replay_disc_identity(memory,bytes,&d,&cd,ip);
        transfer_test(memory,bytes,&d,&cd);
        d.guard=1;data_command_test(memory,bytes,&d,&cd);info_test(memory,bytes,&d,&cd);read_file_test(memory,bytes,&d,&cd);d.guard=0;
        for(unsigned pal=0;pal<2;pal++) {
            memset(allocation,0xa5,32);memset(memory+bytes,0x5a,32);av=0;
            struct saturn_engine_config cfg={.size=sizeof cfg,.pal=pal,.bootstrap=1,.video=show,.audio=sound,.cd=&cd};
            d.guard=1;assert(!saturn_engine_begin(memory,bytes,&cfg));d.guard=0;
            cd.media.data.sectors=0; /* admitted selection is copied, not borrowed */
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
            assert(!memcmp(cdip->date,"12/11/2026",11));
            assert(strlen(cdip->itemnum)==10&&strlen(cdip->cdinfo)==8&&strlen(cdip->region)==10&&strlen(cdip->peripheral)==16);
            ip_window_tests(&d);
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
            cd.media.data.sectors=CD_SECTORS;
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
        cue_tests(memory,bytes,&d,&vol);
        bios_tests(memory,bytes,&d,&vol);
        all_bytes(allocation,32,0xa5);all_bytes(memory+bytes,32,0x5a);
        free(d.bytes);
    }
    free(allocation);return 0;
}
