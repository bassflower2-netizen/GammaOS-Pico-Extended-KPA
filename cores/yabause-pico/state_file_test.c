/* SPDX-License-Identifier: GPL-2.0-or-later; original synthetic file/FAT fixture. */
#include "../../emu/saturn/saturn_state_file.h"
#include "../../emu/gba/fat_wr.h"
#include "state_envelope.h"
#include "state_crc.h"
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct card {uint8_t *p;uint32_t sectors,fat,data;unsigned fail_burst,failed,writes,fail_lba,fail_at,write_lba,write_at,write_through;};
static unsigned rd(void *ctx,uint32_t lba,uint32_t n,void *out)
{
    struct card *c=ctx;if(lba>=c->sectors||n>c->sectors-lba)return 0;
    if(c->fail_at&&lba==c->fail_lba&&!--c->fail_at)return 0;
    memcpy(out,c->p+(size_t)lba*512u,(size_t)n*512u);return n;
}
static unsigned wr(void *ctx,uint32_t lba,uint32_t n,const void *in)
{
    struct card *c=ctx;if(lba>=c->sectors||n>c->sectors-lba)return 0;
    if(c->fail_burst&&!c->failed&&lba>=c->data&&n>1){c->failed=1;return 0;}
    unsigned fail=c->write_at&&lba==c->write_lba&&!--c->write_at;
    if(fail&&!c->write_through)return 0;
    c->writes++;memcpy(c->p+(size_t)lba*512u,in,(size_t)n*512u);return fail?0:n;
}
static void put16(uint8_t *p,uint32_t n){p[0]=(uint8_t)n;p[1]=(uint8_t)(n>>8);}
static void put32(uint8_t *p,uint32_t n){put16(p,n);put16(p+2,n>>16);}
static void disk(struct card *c,unsigned fat32)
{
    memset(c,0,sizeof *c);
    uint32_t clusters=fat32?65536u:8192u,spc=fat32?1u:4u,reserved=fat32?32u:1u;
    uint32_t fat=((clusters+2u)*(fat32?4u:2u)+511u)/512u;
    c->fat=reserved;c->data=reserved+fat+(fat32?0u:2u);c->sectors=c->data+clusters*spc;
    c->p=calloc(c->sectors,512u);assert(c->p);
    uint8_t *b=c->p;b[0]=0xeb;b[2]=0x90;put16(b+11,512);b[13]=(uint8_t)spc;
    put16(b+14,reserved);b[16]=1;b[21]=0xf8;put16(b+510,0xaa55);
    if(fat32) {
        put32(b+32,c->sectors);put32(b+36,fat);put32(b+44,2);
        b+=reserved*512u;put32(b,0x0ffffff8u);put32(b+4,0xffffffffu);put32(b+8,0x0fffffffu);
    } else {
        put16(b+17,32);put16(b+19,c->sectors);put16(b+22,fat);
        b+=reserved*512u;put16(b,0xfff8);put16(b+2,0xffff);
    }
}
/* Simulate a lost acknowledgement of a completed short-entry write and
 * the opposite failure while retiring an old entry. Both files on disk
 * must still point at allocated storage after a fresh mount. */
static void directory_transactions(unsigned fat32)
{
    struct card c;disk(&c,fat32);fat_vol v;fat_dir d;
    assert(!fat_mount(&v,rd,&c));fat_set_writer(&v,wr);
    assert(!fat_wr_mkpath(&v,"/states")&&!fat_opendir(&v,"/states",&d));
    uint32_t first=d.cluster,dlba=v.data_start+(first-2u)*v.sec_per_clus;
    uint8_t one[512]={1},two[512]={2},check[512];
    c.write_lba=dlba;c.write_at=1;c.write_through=1;
    assert(fat_wr_put(&v,"/states","one.sav",one,sizeof one)&&!c.write_at);
    assert(!fat_mount(&v,rd,&c));fat_set_writer(&v,wr);
    assert(!fat_wr_put(&v,"/states","two.sav",two,sizeof two));
    fat_file a,b;
    assert(!fat_open(&v,"/states/one.sav",&a)&&!fat_open(&v,"/states/two.sav",&b));
    assert(a.first_clus!=b.first_clus&&fat_read(&a,0,check,sizeof check)==sizeof check&&!memcmp(check,one,sizeof one));
    c.write_at=2;c.write_through=0;
    assert(fat_wr_put(&v,"/states","one.sav",two,sizeof two)&&!c.write_at);
    assert(!fat_mount(&v,rd,&c));fat_set_writer(&v,wr);
    assert(!fat_wr_put(&v,"/states","third.sav",two,sizeof two));
    assert(!fat_open(&v,"/states/one.sav",&a)&&fat_read(&a,0,check,sizeof check)==sizeof check&&!memcmp(check,one,sizeof one));
    /* Force growth with no free entries. Fail the zero-fill of the fresh
     * cluster. It must not be attached to the directory on this path. */
    unsigned width=fat32?4u:2u;
    uint8_t *table=c.p+(size_t)c.fat*512u;
    uint8_t previous[4];memcpy(previous,table+first*width,width);
    for(unsigned i=6;i<16u*v.sec_per_clus;i++)
        memcpy(c.p+(size_t)dlba*512u+32u*i,"FILLER  DAT",11);
    uint32_t spare=2;
    while(spare<v.total_clusters&&memcmp(table+spare*width,(uint8_t[4]){0},width))++spare;
    assert(spare<v.total_clusters);
    /* mkdir uses spare for the child, then allocates the next free
     * cluster to extend its parent. */
    do { ++spare; } while(spare<v.total_clusters&&memcmp(table+spare*width,(uint8_t[4]){0},width));
    assert(spare<v.total_clusters);
    c.write_lba=v.data_start+(spare-2u)*v.sec_per_clus;c.write_at=1;
    assert(fat_wr_mkpath(&v,"/states/newdir")&&!c.write_at);
    assert(!fat_mount(&v,rd,&c));fat_set_writer(&v,wr);
    assert(!memcmp(previous,table+first*width,width)&&fat_opendir(&v,"/states/newdir",&d)==-2);
    assert(!fat_wr_mkpath(&v,"/states/newdir")&&!fat_opendir(&v,"/states/newdir",&d));
    free(c.p);
}
enum { FIXTURE_BYTES=1024u*1024u+8u };
static void record(uint8_t *p,unsigned id)
{
    for(size_t i=0;i<FIXTURE_BYTES;i++)p[i]=(uint8_t)(id*31u+i*11u);
    memcpy(p,"SATCAP04",8);put32(p+8,4);put32(p+12,sizeof(void *)*8u);
    memcpy(p+16,"IDNT",4);put32(p+20,1);put32(p+24,24);put32(p+28,SATURN_STATE_BUILD_ID);
    uint8_t *tail=p+FIXTURE_BYTES-16;
    memcpy(tail,"ICRC",4);put32(tail+4,1);put32(tail+8,4);saturn_state_seal(p,FIXTURE_BYTES);
}
/* Actual files rather than mocked backend operations: open the exact bank
 * and damage a byte in its committed data cluster. CRC fallback must find
 * the older complete bank, never accept the damaged one. */
static void damage(struct card *c,fat_vol *v,uint64_t key,unsigned slot,char bank)
{
    char path[64];snprintf(path,sizeof path,SATURN_SLOT_DIR "/%016" PRIx64 "-%c%c.sts",key,slot==SATURN_SLOT_SUSPEND?'s':(char)('0'+slot),bank);
    fat_file f;assert(!fat_open(v,path,&f));
    size_t off=((size_t)v->data_start+(f.first_clus-2u)*v->sec_per_clus)*512u;
    c->p[off+SATURN_SLOT_HEADER+100u]^=0x40;
}
static void test(unsigned fat32)
{
    struct card c;disk(&c,fat32);fat_vol v;
    assert(!fat_mount(&v,rd,&c)&&v.is_fat32==fat32);fat_set_writer(&v,wr);
    size_t cap=SATURN_SLOT_BUFFER_MIN;
    uint8_t *work=malloc(cap+2u),*want=malloc(FIXTURE_BYTES);assert(work&&want);
    uint8_t *stage=work+1,*raw=stage+SATURN_SLOT_HEADER;
    work[0]=work[cap+1]=0xa5;
    uint64_t key=saturn_slot_game_key("/roms/saturn/Original.iso");
    uint64_t other=saturn_slot_game_key("/roms/saturn/Original.bin");
    assert(key&&other&&key!=other&&key==saturn_slot_game_key("/ROMS/SATURN/ORIGINAL.ISO"));
    const uint32_t image=0x27da317fu;
    size_t n=77;
    assert(saturn_slot_file_read(&v,key,image,0,stage,cap,&n,0)==-5&&!n);
    assert(saturn_slot_inventory(&v,key)==0);
    record(raw,1);
    assert(saturn_slot_file_write(&v,key,image,11,stage,cap,FIXTURE_BYTES,0)==-1);
    assert(saturn_slot_file_write(&v,key,image,0,stage,cap-1u,FIXTURE_BYTES,0)==-1);
    raw[100]^=1;assert(saturn_slot_file_write(&v,key,image,0,stage,cap,FIXTURE_BYTES,0)==-3);raw[100]^=1;
    assert(!saturn_slot_file_write(&v,key,image,0,stage,cap,FIXTURE_BYTES,0));
    record(want,1);memset(stage,0xa5,cap);
    unsigned writes=c.writes;assert(!saturn_slot_file_read(&v,key,image,0,stage,cap,&n,0));
    assert(n==FIXTURE_BYTES&&!memcmp(raw,want,n)&&c.writes==writes);
    /* A directory error must never make an occupied bank look unused.
     * Fail at the root, during inventory, then in the individual A/B probes. */
    fat_dir dir;assert(!fat_opendir(&v,SATURN_SLOT_DIR,&dir));
    uint32_t dlba=v.data_start+(dir.cluster-2u)*v.sec_per_clus;
    assert(saturn_slot_inventory(&v,key)==1&&saturn_slot_inventory(&v,other)==0);
    c.fail_lba=dlba;c.fail_at=1;
    assert(saturn_slot_inventory(&v,key)==-5&&!c.fail_at);
    for(unsigned i=0;i<4;i++) {
        c.fail_lba=i?dlba:(v.is_fat32?v.data_start:v.root_start);
        /* . and .., two long records, short entry, then end marker. */
        c.fail_at=(unsigned[]){1,1,7,12}[i];
        record(raw,2);
        assert(saturn_slot_file_write(&v,key,image,0,stage,cap,FIXTURE_BYTES,0)==-5);
        assert(!c.fail_at&&c.writes==writes);
        assert(!saturn_slot_file_read(&v,key,image,0,stage,cap,&n,0)&&!memcmp(raw,want,n));
    }
    uint8_t *lfn=c.p+(size_t)dlba*512u+64u;
    assert(lfn[0]==0x42&&lfn[32]==1&&lfn[64+11]==0x20);
    /* Malformed ordinals, detached continuation and mismatched checksum
     * must fall back to the short name, never borrow a preceding LFN. */
    const uint8_t bad[][2]={{0,0x40},{0,0x55},{0,2},{32,2},{32,0x21},{45,0},{13,0}};
    for(unsigned i=0;i<sizeof bad/sizeof *bad;i++) {
        uint8_t *pos=lfn+bad[i][0],saved=*pos;
        *pos=bad[i][1]?bad[i][1]:(uint8_t)(saved^1u);
        assert(!saturn_slot_inventory(&v,key));*pos=saved;
    }
    assert(saturn_slot_inventory(&v,key)==1);
    /* A torn prior replacement can leave duplicate entries. Retain the
     * readable copy, but do not delete any ambiguous data. */
    memcpy(lfn+96,lfn,96);
    record(raw,2);assert(saturn_slot_file_write(&v,key,image,0,stage,cap,FIXTURE_BYTES,0)==-5);
    assert(c.writes==writes);memset(lfn+96,0,96);
    assert(!saturn_slot_file_read(&v,key,image,0,stage,cap,&n,0)&&!memcmp(raw,want,n));
    record(raw,2);assert(!saturn_slot_file_write(&v,key,image,0,stage,cap,FIXTURE_BYTES,0));
    record(want,2);assert(!saturn_slot_file_read(&v,key,image,0,stage,cap,&n,0)&&!memcmp(raw,want,n));
    /* Corrupt the latest FAT chain into a cycle. The older complete bank
     * is loadable, but a write must not let fat_wr free the unsafe chain. */
    char chain_path[64];snprintf(chain_path,sizeof chain_path,SATURN_SLOT_DIR "/%016" PRIx64 "-0b.sts",key);
    fat_file cyclic;assert(!fat_open(&v,chain_path,&cyclic));
    unsigned width=fat32?4u:2u;
    uint8_t *fat_entry=c.p+(size_t)c.fat*512u+(size_t)cyclic.first_clus*width;
    uint8_t saved_link[4];memcpy(saved_link,fat_entry,width);
    if(fat32)put32(fat_entry,cyclic.first_clus);else put16(fat_entry,cyclic.first_clus);
    record(want,1);assert(!saturn_slot_file_read(&v,key,image,0,stage,cap,&n,0)&&!memcmp(raw,want,n));
    record(raw,3);assert(saturn_slot_file_write(&v,key,image,0,stage,cap,FIXTURE_BYTES,0)==-5);
    memcpy(fat_entry,saved_link,width);
    /* Structurally complete but cross-linked chains are also unsafe to
     * delete. Point B's successor at A's successor (same exact extent). */
    snprintf(chain_path,sizeof chain_path,SATURN_SLOT_DIR "/%016" PRIx64 "-0a.sts",key);
    fat_file a;assert(!fat_open(&v,chain_path,&a));
    const uint8_t *a_link=c.p+(size_t)c.fat*512u+(size_t)a.first_clus*width;
    memcpy(fat_entry,a_link,width);
    record(want,1);assert(!saturn_slot_file_read(&v,key,image,0,stage,cap,&n,0)&&!memcmp(raw,want,n));
    record(raw,3);assert(saturn_slot_file_write(&v,key,image,0,stage,cap,FIXTURE_BYTES,0)==-5);
    memcpy(fat_entry,saved_link,width);
    record(want,2);

    /* Inject short write on the inactive bank. Last complete copy stays. */
    record(raw,3);c.fail_burst=1;
    assert(saturn_slot_file_write(&v,key,image,0,stage,cap,FIXTURE_BYTES,0)==-5&&c.failed);
    c.fail_burst=0;assert(!saturn_slot_file_read(&v,key,image,0,stage,cap,&n,0)&&!memcmp(raw,want,n));
    damage(&c,&v,key,0,'b');record(want,1);
    assert(!saturn_slot_file_read(&v,key,image,0,stage,cap,&n,0)&&!memcmp(raw,want,n));
    record(raw,4);assert(!saturn_slot_file_write(&v,key,image,0,stage,cap,FIXTURE_BYTES,0));
    record(want,4);assert(!saturn_slot_file_read(&v,key,image,0,stage,cap,&n,0)&&!memcmp(raw,want,n));
    assert(saturn_slot_file_read(&v,key,image^1u,0,stage,cap,&n,0)==-3&&!n);
    assert(saturn_slot_file_read(&v,other,image,0,stage,cap,&n,0)==-5&&!n);
    assert(saturn_slot_file_read(&v,key,image,9,stage,cap,&n,0)==-5&&!n);
    record(raw,5);assert(!saturn_slot_file_write(&v,key,image,9,stage,cap,FIXTURE_BYTES,0));
    struct saturn_slot_profile profile={.bios="/bios/Own.bin",.pal=1,.cart_ram_mib=4,.backup=1},got={0};
    record(raw,6);assert(!saturn_slot_file_write(&v,key,image,SATURN_SLOT_SUSPEND,stage,cap,FIXTURE_BYTES,&profile));
    assert(!saturn_slot_resume_peek(&v,key,0,&got)&&!memcmp(&profile,&got,sizeof got));
    assert(saturn_slot_resume_peek(&v,key,1,&got)==-5);
    assert(saturn_slot_resume_peek(&v,other,0,&got)==-5);
    struct saturn_slot_profile invalid=profile;strcpy(invalid.bios,"/bios/../evil.bin");
    assert(saturn_slot_file_write(&v,key,image,SATURN_SLOT_SUSPEND,stage,cap,FIXTURE_BYTES,&invalid)==-1);
    struct saturn_slot_profile second=profile;strcpy(second.bios,"/bios/Other.bin");second.pal=0;
    record(raw,7);assert(!saturn_slot_file_write(&v,key,image,SATURN_SLOT_SUSPEND,stage,cap,FIXTURE_BYTES,&second));
    assert(!saturn_slot_resume_peek(&v,key,0,&got)&&!strcmp(got.bios,second.bios));
    assert(!saturn_slot_resume_peek(&v,key,1,&got)&&!memcmp(&profile,&got,sizeof got));
    damage(&c,&v,key,SATURN_SLOT_SUSPEND,'b');
    assert(saturn_slot_file_read(&v,key,image,SATURN_SLOT_SUSPEND,stage,cap,&n,&second)==-3&&!n);

    record(want,5);assert(!saturn_slot_file_read(&v,key,image,9,stage,cap,&n,0)&&!memcmp(raw,want,n));
    record(want,6);assert(!saturn_slot_file_read(&v,key,image,SATURN_SLOT_SUSPEND,stage,cap,&n,&profile)&&!memcmp(raw,want,n));
    record(want,4);assert(!saturn_slot_file_read(&v,key,image,0,stage,cap,&n,0)&&!memcmp(raw,want,n));
    for(unsigned slot=1;slot<9;slot++) {
        record(raw,slot+10u);assert(!saturn_slot_file_write(&v,key,image,slot,stage,cap,FIXTURE_BYTES,0));
    }
    for(unsigned slot=1;slot<9;slot++) {
        record(want,slot+10u);assert(!saturn_slot_file_read(&v,key,image,slot,stage,cap,&n,0)&&!memcmp(raw,want,n));
    }
    assert(saturn_slot_inventory(&v,key)==0x3ff&&saturn_slot_inventory(&v,other)==0);
    assert(work[0]==0xa5&&work[cap+1]==0xa5);
    free(work);free(want);free(c.p);
    printf("Saturn FAT%u alternating slot banks, FAT chain safety, directory read failures, VFAT ordering, duplicate protection, slot inventory, data CRC/readback, failed-write fallback, damaged newest recovery, game/build/all ten slots and independent suspend candidate/profile fallback passed\n",fat32?32:16);
}
int main(void){directory_transactions(0);directory_transactions(1);test(0);test(1);return 0;}
