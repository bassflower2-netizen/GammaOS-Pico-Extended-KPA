/* SPDX-License-Identifier: GPL-2.0-or-later; generated BIOS/disc, no real media. */
#define _GNU_SOURCE
#include "../../emu/saturn/saturn_session.h"
#include "pad.h"
#include "../../emu/saturn/saturn_state_file.h"
#include "cart_capture_test.h"
#include "service_capture_test.h"
#include "state_crc.h"
#ifdef SATURN_WORKER_TEST
#include "../../emu/saturn/saturn_worker.h"
#include "worker_posix.h"
#define saturn_session_begin saturn_worker_begin
#define saturn_session_retained saturn_worker_retained
#define saturn_session_frame saturn_worker_frame
#define saturn_session_reset saturn_worker_reset
#define saturn_session_capture_size saturn_worker_capture_size
#define saturn_session_capture saturn_worker_capture
#define saturn_session_checkpoint saturn_worker_checkpoint
#define saturn_session_rollback saturn_worker_rollback
#define saturn_session_save_slot saturn_worker_save_slot
#define saturn_session_load_slot saturn_worker_load_slot
#define saturn_session_backup_dirty saturn_worker_backup_dirty
#define saturn_session_backup_copy saturn_worker_backup_copy
#define saturn_session_backup_flush saturn_worker_backup_flush
#define saturn_session_read32 saturn_worker_read32
#define saturn_session_end saturn_worker_end
#endif
#ifdef SATURN_HOST_TEST
#include "../../emu/saturn/saturn_lk_host.h"
#undef saturn_session_begin
#undef saturn_session_retained
#undef saturn_session_frame
#undef saturn_session_reset
#undef saturn_session_capture_size
#undef saturn_session_capture
#undef saturn_session_checkpoint
#undef saturn_session_rollback
#undef saturn_session_save_slot
#undef saturn_session_load_slot
#undef saturn_session_backup_dirty
#undef saturn_session_backup_copy
#undef saturn_session_backup_flush
#undef saturn_session_read32
#undef saturn_session_end
#define saturn_session_begin saturn_lk_begin
#define saturn_session_retained saturn_lk_retained
#define saturn_session_frame host_frame
#define saturn_session_reset saturn_lk_reset
#define saturn_session_capture_size saturn_lk_capture_size
#define saturn_session_capture saturn_lk_capture
#define saturn_session_checkpoint saturn_lk_checkpoint
#define saturn_session_rollback saturn_lk_rollback
#define saturn_session_save_slot saturn_lk_save_slot
#define saturn_session_load_slot saturn_lk_load_slot
#define saturn_session_backup_dirty saturn_lk_backup_dirty
#define saturn_session_backup_copy saturn_lk_backup_copy
#define saturn_session_backup_flush saturn_lk_backup_flush
#define saturn_session_read32 saturn_lk_read32
#define saturn_session_end saturn_lk_end
static int host_frame(void);
#endif
#ifdef SATURN_CARD_TEST
#undef saturn_session_begin
#ifdef SATURN_HOST_TEST
#define saturn_session_begin saturn_lk_begin_card
#elif defined(SATURN_WORKER_TEST)
#define saturn_session_begin saturn_worker_begin_card
#else
#define saturn_session_begin saturn_session_begin_card
#endif
#ifdef SATURN_WORKER_TEST
#define saturn_worker_begin saturn_worker_begin_card
#endif
#endif
#include "kpa_owner_fixture.h"
#include "flat-identity.h"
#include <stdio.h>
#include <sys/mman.h>
#ifdef SATURN_CARD_TEST
static const char *packaged_profile;
#endif
struct medium {struct disk disk;uint32_t bios,cd,bios_dir,profile,profile_bytes;unsigned bios_reads,cd_reads,unguarded_write;char json[1537];};
static struct {
    struct medium *medium;unsigned videos,audio,ticks,inputs,prepares,saves,closes,fail_prepare,fail_save,fail_clock,fail_cd;
    uint8_t *saved;
    struct saturn_session_request *request;char *bios_path,*media_path;unsigned withdraw;
} sink;
static void guarded(void)
{
#ifdef SATURN_WORKER_TEST
    saturn_test_worker_require_current();
    assert(saturn_worker_retained()==-2);
#endif
#ifdef SATURN_HOST_TEST
    assert(saturn_lk_pause(1)==-2&&saturn_lk_frame(0,0)==-2&&saturn_lk_end(1)==-2);
#endif
    assert(saturn_session_retained());
    assert(saturn_session_begin((const void *)(uintptr_t)1)==-2&&saturn_session_frame()==-2&&saturn_session_reset()==-2&&saturn_session_end(0)==-2);
    assert(saturn_session_backup_dirty()==-2&&saturn_session_backup_copy(0,0)==-2&&saturn_session_backup_flush()==-2);
    assert(saturn_session_capture_size()==-2&&saturn_session_capture(0,0)==-2);
    assert(saturn_session_checkpoint()==-2&&saturn_session_rollback()==-2);
    assert(saturn_session_save_slot(0)==-2&&saturn_session_load_slot(0)==-2);
    assert(saturn_session_read32(0,0)==-2&&saturn_kpa_call(0,0)==-2);
}
/* Actual public core capture, through whichever adapter this fixture builds.
 * BIOS/CD, input, AV and dirty backup have already run on the owned machine. */
static void capture_session(void *pool,uint8_t *copy,const uint8_t *expected,uint32_t counter,void *live_seed,unsigned mib,unsigned pal)
{
#ifdef SATURN_HOST_TEST
    assert(!saturn_lk_pause(0));
    assert(saturn_session_capture_size()==-2&&saturn_session_capture(0,0)==-2);
    assert(!saturn_lk_pause(1));
#endif
    unsigned videos=sink.videos,audio=sink.audio,ticks=sink.ticks,inputs=sink.inputs,saves=sink.saves;
    unsigned reads=sink.medium->disk.reads,bios=sink.medium->bios_reads,cd=sink.medium->cd_reads;
    unsigned owned=reserves,cached=syncs;
    int count=saturn_session_capture_size();assert(count>2*1024*1024&&count<=(int)SATURN_LK_CAPTURE_MAX);
    uint8_t *out=malloc((size_t)count+2),*again=malloc((size_t)count);assert(out&&again);
    memset(out,0xa5,(size_t)count+2);
    assert(saturn_session_capture(out+1,(size_t)count-1)==-1);
    for(int i=0;i<count+2;i++)assert(out[i]==0xa5);
    assert(saturn_session_capture(0,(size_t)count)==-1&&saturn_session_capture(out,0)==-1);
    assert(saturn_session_capture(out,SATURN_LK_CAPTURE_MAX+1u)==-1);
    assert(saturn_session_capture((void *)(UINTPTR_MAX-3u),8)==-1);
    assert(saturn_session_capture(pool,(size_t)count)==-1);
    assert(saturn_session_capture((uint8_t *)pool+SATURN_KPA_IMAGE,(size_t)count)==-1);
    assert(saturn_session_capture((uint8_t *)pool+SATURN_KPA_IMAGE+SATURN_KPA_STAGING,(size_t)count)==-1);
    assert(saturn_session_capture(&sink,(size_t)count)==-1);
    assert(saturn_session_capture(live_seed,1)==-1);
#ifdef SATURN_WORKER_TEST
    void *stack=ayaneo_emu_stack(EMU_STACK_SATURN,EMU_STACK_BYTES);
    assert(saturn_session_capture(stack,1)==-1);
    /* Even a span beginning just outside the reserved stack may not overlap. */
    assert(saturn_session_capture((void *)((uintptr_t)stack-1u),2)==-1);
#endif
    assert(saturn_session_capture(out+1,(size_t)count)==count);
    assert(saturn_session_capture_size()==count&&saturn_session_capture(again,(size_t)count)==count);
    assert(!memcmp(out+1,again,(size_t)count)&&!memcmp(out+1,"SATCAP04",8));
    cart_capture(out+1,(size_t)count,mib);
    /* Four frames (one before reset and one after each retained reset) have
     * elapsed. Reset retains the owned clock; capture itself must not tick. */
    service_capture(out+1,(size_t)count,0,4u*(pal?1200u:1001u),(uint64_t)sink.ticks*1000u,0,1,3,0);
    assert(out[0]==0xa5&&out[count+1]==0xa5);
    assert(saturn_session_backup_dirty()==1&&!saturn_session_backup_copy(copy,65536)&&!memcmp(copy,expected,65536));
    uint32_t after;assert(!saturn_session_read32(0x06008000,&after)&&after==counter);
    assert(sink.videos==videos&&sink.audio==audio&&sink.ticks==ticks&&sink.inputs==inputs&&sink.saves==saves);
    assert(sink.medium->disk.reads==reads&&sink.medium->bios_reads==bios&&sink.medium->cd_reads==cd);
    assert(reserves==owned&&syncs==cached&&saturn_session_retained());excluded();
    free(out);free(again);
}
/* Real flat-image ABI, owner staging, worker and paused host. Do
 * not route SD bytes into the checked restore yet. */
static size_t checkpoint_session(void *pool,uint32_t counter,unsigned disc)
{
    uint8_t *stage=(uint8_t *)pool+SATURN_KPA_IMAGE+SATURN_SLOT_HEADER;
#ifdef SATURN_HOST_TEST
    assert(saturn_session_checkpoint()==-2&&saturn_session_rollback()==-2);
    assert(saturn_session_save_slot(0)==-2&&saturn_session_load_slot(0)==-2);
    assert(!saturn_lk_pause(1));
#endif
    assert(saturn_session_rollback()==-1); /* no capture in this lease */
    unsigned videos=sink.videos,audio=sink.audio,ticks=sink.ticks,inputs=sink.inputs,saves=sink.saves;
    unsigned reads=sink.medium->disk.reads;
    assert(!saturn_session_checkpoint()&&!memcmp(stage,"SATCAP04",8));
    int n=saturn_session_capture_size();assert(n>0 && (unsigned)n<=SATURN_LK_CAPTURE_MAX);
    assert(sink.videos==videos&&sink.audio==audio&&sink.ticks==ticks&&sink.inputs==inputs&&sink.saves==saves);
    assert(disc?sink.medium->disk.reads>reads:sink.medium->disk.reads==reads);
    reads=sink.medium->disk.reads;
    assert(!saturn_session_checkpoint()&&sink.medium->disk.reads==reads);
#ifdef SATURN_HOST_TEST
    assert(!saturn_lk_pause(0));
#endif
    assert(!saturn_session_frame());
    uint32_t next;assert(!saturn_session_read32(0x06008000,&next)&&next>counter);
#ifdef SATURN_HOST_TEST
    assert(!saturn_lk_pause(1));
#endif
    videos=sink.videos;audio=sink.audio;ticks=sink.ticks;inputs=sink.inputs;reads=sink.medium->disk.reads;
    stage[n-1]^=1;assert(saturn_session_rollback()==-1);stage[n-1]^=1;
    uint32_t got;assert(!saturn_session_read32(0x06008000,&got)&&got==next);
    assert(!saturn_session_rollback());
    assert(!saturn_session_read32(0x06008000,&got)&&got==counter);
    assert(sink.videos==videos&&sink.audio==audio&&sink.ticks==ticks&&sink.inputs==inputs&&sink.saves==saves);
    assert(sink.medium->disk.reads==reads && saturn_session_backup_dirty()==1);
#ifdef SATURN_HOST_TEST
    assert(host_frame()==-2);assert(!saturn_lk_pause(0));
#endif
    assert(!saturn_session_frame());assert(!saturn_session_read32(0x06008000,&got)&&got==next);
    excluded();puts("Saturn private measured checkpoint, corruption reject, exact RAM rollback and paused worker passed");return (size_t)n;
}
static unsigned read_medium(void *context,uint32_t sector,uint32_t count,void *out)
{
    struct medium *m=context;
    if(sector>=lba(&m->disk,m->bios)&&sector<lba(&m->disk,m->bios)+2048)++m->bios_reads;
    if(sector>=lba(&m->disk,m->cd)&&sector<lba(&m->disk,m->cd)+192)++m->cd_reads;
    return bread(&m->disk,sector,count,out);
}
static int prepare(void *context)
{
    assert(context==&sink);transition(0);++sink.prepares;
    if(sink.withdraw){sink.withdraw=0;memset(sink.request,0,sizeof *sink.request);sink.bios_path[0]='!';if(sink.media_path)sink.media_path[0]='!';}
    return sink.fail_prepare?-1:0;
}
static void close_session(void *context)
{assert(context==&sink);transition(0);++sink.closes;}
static void video(void *context,const uint16_t *p,unsigned w,unsigned h,size_t pitch)
{assert(context==&sink&&p&&w>=320&&h>=224&&pitch==(size_t)w*2);transition(0);++sink.videos;}
static size_t audio(void *context,const int16_t *p,size_t n)
{assert(context==&sink&&p&&n);transition(0);sink.audio+=(unsigned)n;return n;}
static int ticks(void *context,uint64_t *out)
{
    assert(context==&sink);transition(0);*out=(uint64_t)++sink.ticks*1000;
    if(sink.fail_cd)sink.medium->disk.fail_lba=lba(&sink.medium->disk,sink.medium->cd);
    return sink.fail_clock?-1:0;
}
static int save(void *context,const uint8_t *p,size_t n)
{assert(context==&sink&&p&&n==65536);transition(0);++sink.saves;if(sink.fail_save)return -1;memcpy(sink.saved,p,n);return 0;}
static int input(void *context,uint16_t pads[2])
{assert(context==&sink&&pads);transition(0);++sink.inputs;pads[0]=SATURN_PAD_A|SATURN_PAD_START;pads[1]=SATURN_PAD_C|SATURN_PAD_UP;return 0;}
#ifdef SATURN_HOST_TEST
volatile int g_genesis_aspect=7,g_genesis_filter=9;
volatile unsigned g_genesis_aspect_x1000=1777;
static unsigned displayed,submitted,restored,silenced,vfp;
void mtk_wdt_restart(void) {saturn_test_worker_require_current();}
unsigned gpt4_get_current_tick(void) {saturn_test_worker_require_current();static uint32_t t=0xffff0000u;t+=13000;return t;}
void card_writer_flush(void) {transition(0);}
int card_writer_pending(void) {return sink.fail_prepare;}
void ayaneo_genesis_show_frame(const unsigned short *p,unsigned w,unsigned h,unsigned stride)
{assert(g_genesis_aspect==1&&g_genesis_filter==0&&g_genesis_aspect_x1000==1333);++displayed;video(&sink,p,w,h,(size_t)stride*2);}
void ayaneo_snes_audio_submit(const short *p,unsigned n,unsigned rate)
{assert(rate==44100);++submitted;(void)audio(&sink,p,n);}
void ayaneo_menu_audio_silence(void) {++silenced;}
void ayaneo_gbc_audio_pause(int on) {assert(!on);}
void ayaneo_snes_rsz_restore(void) {transition(0);++restored;}
unsigned ayaneo_dsi_default_vfp(void) {return 777;}
unsigned ayaneo_dsi_vfp_for_fps(unsigned fps) {assert(fps==50000||fps==60000);return fps;}
void ayaneo_dsi_set_vfp(unsigned value) {if(value==777)transition(0);vfp=value;}
static int host_frame(void) {return saturn_lk_frame(SATURN_PAD_A|SATURN_PAD_START,SATURN_PAD_C|SATURN_PAD_UP);}
#endif
static void be32(uint8_t *p,uint32_t n) {p[0]=n>>24;p[1]=n>>16;p[2]=n>>8;p[3]=n;}
static uint32_t directory(struct disk *d,uint32_t *next,uint32_t parent,unsigned index,const char *name)
{
    uint32_t c=*next;*next+=2;link_cluster(d,c,d->end);entry(d->bytes+(size_t)parent*512+index*32,name,1,c,0);return lba(d,c);
}
static uint32_t add_file(struct disk *d,uint32_t *next,uint32_t dir,unsigned index,const char *name,const uint8_t *data,size_t bytes)
{
    uint32_t first=*next;unsigned blocks=(unsigned)((bytes+511)/512);*next+=blocks*2;
    assert(*next<d->sectors-d->data);entry(d->bytes+(size_t)dir*512+index*32,name,0,first,(uint32_t)bytes);
    for(unsigned i=0;i<blocks;i++) {
        uint32_t c=first+2*i;link_cluster(d,c,i+1==blocks?d->end:c+2);
        size_t n=bytes-(size_t)i*512;if(n>512)n=512;memcpy(d->bytes+(size_t)lba(d,c)*512,data+(size_t)i*512,n);
    }
    return first;
}
static void make_media_capacity(struct medium *m,unsigned fat32,const uint8_t *image,size_t bytes,uint32_t clusters)
{
    memset(m,0,sizeof *m);struct disk *d=&m->disk;make_disk_capacity(d,fat32,image,bytes,clusters);
    uint32_t next=5+(uint32_t)((bytes+511)/512)*2+16,root=fat32?lba(d,2):d->data-2;
    m->bios_dir=directory(d,&next,root,1,"BIOS       ");
    uint32_t roms=directory(d,&next,root,2,"ROMS       "),saturn=directory(d,&next,roms,0,"SATURN     ");
    uint8_t *bios=malloc(0x80000);assert(bios);for(unsigned i=0;i<0x80000;i++)bios[i]=(uint8_t)(i*13u+(i>>9)+37u);
    uint32_t pc=fat32?0x20000100u:0x100u;be32(bios,pc);be32(bios+4,0x060ff000);be32(bios+8,pc);be32(bios+12,0x060ff000);
    /* Real reset PC/SP, counter, and backup bus write; never manual bootstrap. */
    const uint8_t program[]={0xd1,0x05,0xd2,0x06,0x11,0xf1,0xe0,0x5a,0x22,0x00,0xe0,0x00,
        0x70,0x01,0x21,0x02,0xaf,0xfc,0x00,0x09,0x00,0x09,0x00,0x09,0x06,0x00,0x80,0x00,0x00,0x18,0x00,0x00};
    uint8_t cartridge_program[128];size_t program_bytes=cart_program(cartridge_program,program,sizeof program);
    memcpy(bios+0x100,cartridge_program,program_bytes);m->bios=add_file(d,&next,m->bios_dir,0,"SATURN  BIN",bios,0x80000);free(bios);
    entry(d->bytes+(size_t)m->bios_dir*512+32,"SHORT   BIN",0,m->bios,0x7ffff);
    uint8_t *iso=calloc(24,2048);assert(iso);memcpy(iso,"SEGA SEGASATURN ",16);memcpy(iso+0x30,"20261212",8);iso[0x40]='J';
    m->cd=add_file(d,&next,saturn,0,"ORIGINALISO",iso,24*2048);free(iso);
    uint8_t tone[4*2352];for(unsigned i=0;i<sizeof tone;i++)tone[i]=(uint8_t)(i*11u+29u);
    add_file(d,&next,saturn,1,"TONE    BIN",tone,sizeof tone);
    const char cue[]="FILE \"original.iso\" BINARY\n TRACK 01 MODE1/2048\n INDEX 01 00:00:00\nFILE \"tone.bin\" BINARY\n TRACK 02 AUDIO\n INDEX 01 00:00:00\n";
    add_file(d,&next,saturn,2,"MIXED   CUE",(const uint8_t *)cue,sizeof cue-1);
    int n=snprintf(m->json,sizeof m->json,
        "{\"version\":1,\"machine\":%u,\"pointer_bits\":%u,\"image_bytes\":%u,\"data_bytes\":%u,\"entry_offset\":%u,\"relocations\":%u,"
        "\"identity_crc32\":\"%08x\",\"image_sha256\":\"%064u\",\"elf_sha256\":\"%064u\",\"api_version\":2,"
        "\"path\":\"/cores/saturn.img\",\"source_sha256\":\"%064u\",\"upstream_commit\":\"%040u\"}",
        word(image+16),word(image+20),word(image+24),word(image+28),word(image+32),word(image+36),word(image+48),0u,0u,0u,0u);
#ifdef SATURN_CARD_TEST
    if(packaged_profile) {
        FILE *f=fopen(packaged_profile,"rb");assert(f&&!fseek(f,0,SEEK_END));long bytes=ftell(f);assert(bytes>0&&bytes<=1536);rewind(f);
        assert(fread(m->json,1,(size_t)bytes,f)==(size_t)bytes&&!fclose(f));n=(int)bytes;m->json[n]=0;
    }
#endif
    assert(n>0&&n<=1536);m->profile_bytes=(uint32_t)n;
    m->profile=add_file(d,&next,d->directory,1,"SATURN  JSN",(const uint8_t *)m->json,1536);
    /* FAT's 8.3 extension for JSON is four bytes: create its real LFN. */
    uint8_t *dir=d->bytes+(size_t)d->directory*512u;
    memmove(dir+64,dir+32,32);put32(dir+64+28,(uint32_t)n);uint8_t *lfn=dir+32;memset(lfn,0xff,32);lfn[0]=0x41;lfn[11]=0x0f;lfn[12]=0;lfn[26]=lfn[27]=0;
    unsigned sum=0;for(unsigned i=0;i<11;i++)sum=(((sum&1u)<<7)+(sum>>1)+dir[64+i])&255u;lfn[13]=(uint8_t)sum;
    static const unsigned offsets[]={1,3,5,7,9,14,16,18,20,22,24,28,30};
    const char name[]="saturn.json";for(unsigned i=0;i<13;i++)put16(lfn+offsets[i],i<sizeof name?(unsigned char)name[i]:0xffffu);
}
static void make_media(struct medium *m,unsigned fat32,const uint8_t *image,size_t bytes)
{make_media_capacity(m,fat32,image,bytes,8192u);}
static void released(void)
{assert(!saturn_session_retained()&&saturn_session_frame()==-1);available();}
static unsigned write_medium(void *context,uint32_t sector,uint32_t count,const void *data)
{
    struct medium *m=context;struct disk *d=&m->disk;if(!m->unguarded_write)transition(0);
    if(sector>=d->sectors||count>d->sectors-sector)return 0;
    memcpy(d->bytes+(size_t)sector*512u,data,(size_t)count*512u);return count;
}
static struct saturn_session_request request(fat_vol *volume,uint8_t *seed)
{
    struct saturn_session_request q={.volume=volume,.bios_path="/bios/saturn.bin",.media_path="/roms/saturn/original.iso",
        .image_identity=SATURN_TEST_IMAGE_CRC,.stack_seed=0x456789ab,.prepare=prepare,.prepare_context=&sink,.finish=close_session,
        .config={.size=sizeof q.config,.version=SATURN_LK_VERSION,.pointer_bits=sizeof(void *)*8u,.context=&sink,.video=video,.audio=audio,
            .monotonic_us=ticks,.save_backup=save,.backup_ram=seed,.backup_bytes=65536,.pad_ports=3,.digital_input=input}};
#ifdef SATURN_CARD_TEST
    q.image_identity=0;
#endif
    return q;
}
#ifdef SATURN_CARD_TEST
static void profile_text(struct medium *m,const char *text,size_t bytes)
{
    struct disk *d=&m->disk;assert(bytes<=1536);
    for(unsigned i=0;i<3;i++)memset(d->bytes+(size_t)lba(d,m->profile+i*2u)*512,0,512);
    for(size_t i=0;i<(bytes+511)/512;i++) {
        size_t n=bytes-i*512;if(n>512)n=512;
        memcpy(d->bytes+(size_t)lba(d,m->profile+(uint32_t)i*2u)*512,text+i*512,n);
    }
    put32(d->bytes+(size_t)d->directory*512+64+28,(uint32_t)bytes);
}
static void rejected_profile(struct medium *m,const struct saturn_session_request *q,const char *text,int expected)
{
    profile_text(m,text,strlen(text));unsigned cached=syncs;
    memset(reservation,0xa5,SATURN_KPA_IMAGE);memset((uint8_t *)reservation+SATURN_KPA_IMAGE,0x33,1536);
    int rc=saturn_session_begin(q);if(rc!=expected)fprintf(stderr,"profile expected %d got %d: %s\n",expected,rc,text);assert(rc==expected);released();assert(syncs==cached);all(reservation,SATURN_KPA_IMAGE,0xa5);
    /* Invalid size/missing entry do not read payload or write staging. */
    if(expected==-3&&strlen(text)>0)all((uint8_t *)reservation+SATURN_KPA_IMAGE,1536,0);
}
static void bad_profiles(struct medium *m,const struct saturn_session_request *q)
{
    static const char *changes[][2]={
        {"\"version\":1","\"version\":2"},{"\"version\":1","\"version\":01"},
        {"\"version\":1","\"version\":4294967296"},{"\"version\":1","\"version\":null"},
        {"\"version\":1","\"version\":1.0"},{"\"version\":1","\"version\":1,\"version\":1"},
        {"\"version\":1","\"unknown\":1"},{"\"api_version\":2","\"api_version\":1"},
        {"/cores/saturn.img","/cores/otherx.img"},{"\"path\":","\"pathx\":"},
        {"\"source_sha256\":\"0","\"source_sha256\":\"g"},
        {"\"source_sha256\":\"0","\"source_sha256\":\""},
        {"\"upstream_commit\":\"0","\"upstream_commit\":\"Z"}};
    char text[1537];
    for(unsigned i=0;i<sizeof changes/sizeof changes[0];i++) {
        const char *pos=strstr(m->json,changes[i][0]);assert(pos);size_t prefix=(size_t)(pos-m->json);
        memcpy(text,m->json,prefix);strcpy(text+prefix,changes[i][1]);strcat(text,pos+strlen(changes[i][0]));
        rejected_profile(m,q,text,-3);
    }
    static const char *numbers[]={"machine","pointer_bits","image_bytes","data_bytes","entry_offset","relocations"};
    for(unsigned i=0;i<sizeof numbers/sizeof numbers[0];i++) {
        strcpy(text,m->json);char key[40];snprintf(key,sizeof key,"\"%s\":",numbers[i]);char *pos=strstr(text,key);assert(pos);
        pos+=strlen(key);*pos=*pos=='9'?'8':'9';rejected_profile(m,q,text,-3);
    }
    strcpy(text,m->json);char *crc=strstr(text,"identity_crc32\":\"");assert(crc);crc+=strlen("identity_crc32\":\"");*crc=*crc=='f'?'0':'f';rejected_profile(m,q,text,-3);
    strcpy(text,m->json);strcat(text,"x");rejected_profile(m,q,text,-3);
    strcpy(text,m->json);text[strlen(text)-1]=0;rejected_profile(m,q,text,-3);
    strcpy(text,m->json);char *slash=strstr(text,"/cores/");assert(slash);*slash='\\';rejected_profile(m,q,text,-3);
    profile_text(m,m->json,m->profile_bytes);
    uint8_t *entry=m->disk.bytes+(size_t)m->disk.directory*512+64;uint32_t size=m->profile_bytes;
    unsigned cached=syncs;
    put32(entry+28,1537);assert(saturn_session_begin(q)==-3);released();put32(entry+28,0);assert(saturn_session_begin(q)==-3);released();put32(entry+28,size);
    entry[-32]=0xe5;entry[0]='X';assert(saturn_session_begin(q)==-5);released();entry[0]='S';entry[-32]=0x41;
    /* A missing SFN still carries the old LFN, so hide the LFN as well. */
    m->disk.fail_lba=lba(&m->disk,m->profile);assert(saturn_session_begin(q)==-5);released();m->disk.fail_lba=0;
    assert(syncs==cached);profile_text(m,m->json,m->profile_bytes);
    puts("Saturn packaged-card profile: bounded strict JSON, duplicates/overflow/target/layout/path/CRC rejection, missing/short I/O, no executable/cache writes and lease cleanup passed");
}
#endif
/* Actual closed flat module, both card formats and a completely fresh
 * machine lease. The card record is checked against exact build/media/BIOS
 * identity and the core preflight before any component setters. */
static void slot_session(const uint8_t *image,uint8_t *seed,unsigned fat32)
{
    struct medium medium;make_media_capacity(&medium,fat32,image,file_bytes,60000u);
    sink.medium=&medium;fat_vol volume;assert(!fat_mount(&volume,read_medium,&medium));
    fat_set_writer(&volume,write_medium);medium.disk.on_read=transition;
    struct saturn_session_request q=request(&volume,seed);q.prepare_slots=prepare;
    assert(!saturn_session_begin(&q));
    assert(!saturn_session_frame());uint32_t first,second,third,got;
    assert(!saturn_session_read32(0x06008000,&first)&&first);
#ifdef SATURN_HOST_TEST
    assert(saturn_session_save_slot(0)==-2&&saturn_session_load_slot(0)==-2);
    assert(!saturn_lk_pause(1));
#endif
    assert(saturn_session_load_slot(0)==-5);
    assert(saturn_session_save_slot(11)==-1&&saturn_session_load_slot(11)==-1);
    sink.fail_prepare=1;assert(saturn_session_save_slot(0)==-5);sink.fail_prepare=0;
    assert(!saturn_session_save_slot(0));
#ifdef SATURN_HOST_TEST
    assert(!saturn_lk_pause(0));
#endif
    assert(!saturn_session_frame()&&!saturn_session_read32(0x06008000,&second)&&second>first);
#ifdef SATURN_HOST_TEST
    assert(!saturn_lk_pause(1));
#endif
    assert(!saturn_session_save_slot(0));
    assert(!saturn_session_save_slot(SATURN_SLOT_SUSPEND));
#ifdef SATURN_HOST_TEST
    assert(!saturn_lk_pause(0));
#endif
    assert(!saturn_session_frame()&&!saturn_session_read32(0x06008000,&third)&&third>second);
#ifdef SATURN_HOST_TEST
    assert(!saturn_lk_pause(1));
#endif
    assert(!saturn_session_load_slot(0)&&!saturn_session_read32(0x06008000,&got)&&got==second);
    assert(saturn_session_rollback()==-1); /* reused single staging span */
#ifdef SATURN_HOST_TEST
    assert(!saturn_lk_pause(0));
#endif
    assert(!saturn_session_frame()&&!saturn_session_read32(0x06008000,&got)&&got==third);
    assert(!saturn_session_end(1));released();
    /* Damage the newest generation's payload while the core is closed. */
    medium.disk.on_read=0;
    struct saturn_slot_profile profile;assert(!saturn_slot_resume_peek(&volume,saturn_slot_game_key(q.media_path),0,&profile));
    assert(!strcmp(profile.bios,q.bios_path)&&!profile.pal&&!profile.cart_ram_mib&&profile.backup);
    /* A file with a valid outer header and re-sealed raw CRC, but wrong
     * live IDNT (PAL). The file layer alone must not grant core import. */
    uint8_t *forge=malloc(SATURN_SLOT_BUFFER_MIN);assert(forge);size_t raw_bytes=0;
    uint64_t game_key=saturn_slot_game_key(q.media_path);
    assert(!saturn_slot_file_read(&volume,game_key,SATURN_TEST_IMAGE_CRC,0,forge,SATURN_SLOT_BUFFER_MIN,&raw_bytes,0));
    uint8_t *raw=forge+SATURN_SLOT_HEADER;raw[32]^=1;saturn_state_seal(raw,raw_bytes);
    medium.unguarded_write=1;
    assert(!saturn_slot_file_write(&volume,game_key,SATURN_TEST_IMAGE_CRC,9,forge,SATURN_SLOT_BUFFER_MIN,raw_bytes,0));
    medium.unguarded_write=0;free(forge);
    char path[64];snprintf(path,sizeof path,SATURN_SLOT_DIR "/%016llx-0b.sts",(unsigned long long)saturn_slot_game_key(q.media_path));
    fat_file damaged;assert(!fat_open(&volume,path,&damaged));
    medium.disk.bytes[(size_t)lba(&medium.disk,damaged.first_clus)*512u+SATURN_SLOT_HEADER+100u]^=1;
    assert(!fat_mount(&volume,read_medium,&medium));fat_set_writer(&volume,write_medium);medium.disk.on_read=transition;
    memset(seed,0,65536);assert(!saturn_session_begin(&q));
#ifdef SATURN_HOST_TEST
    assert(!saturn_lk_pause(1));
#endif
    assert(!saturn_session_read32(0x06008000,&got)&&!got);
    assert(saturn_session_load_slot(9)==-1&&!saturn_session_read32(0x06008000,&got)&&!got);
    assert(!saturn_session_load_slot(0)&&!saturn_session_read32(0x06008000,&got)&&got==first);
    assert(!saturn_session_load_slot(SATURN_SLOT_SUSPEND)&&!saturn_session_read32(0x06008000,&got)&&got==second);
#ifdef SATURN_HOST_TEST
    assert(!saturn_lk_pause(0));
#endif
    assert(!saturn_session_frame()&&!saturn_session_read32(0x06008000,&got)&&got==third);
    assert(!saturn_session_end(1));released();free(medium.disk.bytes);
    printf("Saturn real flat FAT%u slot/suspend persistence, damaged newest fallback, fresh lease and exact CPU replay passed\n",fat32?32:16);
}
int main(int argc,char **argv)
{
#ifdef SATURN_WORKER_TEST
#ifdef SATURN_CARD_TEST
    assert(argc==3||argc==4);if(argc==4)packaged_profile=argv[3];
#else
    assert(argc==3);
#endif
    saturn_test_wait_failures=2;
    assert(!saturn_worker_retained()&&!saturn_worker_end(0)&&saturn_worker_end(2)==-1);
    assert(saturn_worker_begin(0)==-1&&saturn_worker_frame()==-1);
    assert(saturn_worker_capture_size()==-1&&saturn_worker_capture(0,0)==-1);
    assert(saturn_worker_checkpoint()==-1&&saturn_worker_rollback()==-1);
    assert(!saturn_test_thread_attempts&&!saturn_test_thread_starts);
#else
#ifdef SATURN_CARD_TEST
    assert(argc==2||argc==3);if(argc==3)packaged_profile=argv[2];
#else
    assert(argc==2);
#endif
#endif
    FILE *f=fopen(argv[1],"rb");assert(f&&!fseek(f,0,SEEK_END));long n=ftell(f);assert(n>=64&&!fseek(f,0,SEEK_SET));
    file_bytes=(size_t)n;uint8_t *image=malloc(file_bytes),*seed=malloc(65536),*copy=malloc(65536),*expected=malloc(65536);sink.saved=malloc(65536);
    assert(image&&seed&&copy&&expected&&sink.saved&&fread(image,1,file_bytes,f)==file_bytes&&!fclose(f));
    memset(seed,0,65536);
    /* Hint the pool at a fixed guest address outside both excluded ranges
     * (fixed LK region from 0x40000000 and BT/RA radio memory): qemu-user
     * versions differ in default anonymous-map placement and some map just
     * above 0x40000000, which saturn_kpa_partition() must then reject. */
    void *pool=mmap((void *)(uintptr_t)0x20000000u,SATURN_KPA_POOL+4096u,PROT_READ|PROT_WRITE|PROT_EXEC,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0);assert(pool==(void *)(uintptr_t)0x20000000u&&pool!=MAP_FAILED);
    reservation=pool;reservation_bytes=SATURN_KPA_POOL;additional_transition=guarded;
    if(getenv("SATURN_TEST_SLOTS")) {
        for(unsigned fat32=0;fat32<2;fat32++)slot_session(image,seed,fat32);
        assert(!critical&&!munmap(pool,SATURN_KPA_POOL+4096u));
        free(image);free(seed);free(copy);free(expected);free(sink.saved);return 0;
    }
    for(unsigned fat32=0;fat32<2;fat32++) {
        struct medium medium;make_media(&medium,fat32,image,file_bytes);uint32_t medium_hash=hash(&medium.disk);sink.medium=&medium;fat_vol volume;
        assert(!fat_mount(&volume,read_medium,&medium));medium.disk.on_read=transition;
        struct saturn_session_request q=request(&volume,seed),bad;
        unsigned reads=medium.disk.reads,calls=reserves,prepared=sink.prepares;
#ifdef SATURN_WORKER_TEST
        if(!fat32) {
            if(!strcmp(argv[2],"stack")) {
                saturn_test_no_stack=1;assert(saturn_worker_begin(&q)==-3&&!saturn_test_thread_attempts);saturn_test_no_stack=0;
            } else if(!strcmp(argv[2],"create")) {
                saturn_test_no_thread=1;assert(saturn_worker_begin(&q)==-3&&saturn_test_thread_attempts==1);saturn_test_no_thread=0;
            } else if(!strcmp(argv[2],"resume")) {
                saturn_test_no_resume=1;assert(saturn_worker_begin(&q)==-3&&saturn_test_thread_attempts==1);
                saturn_test_no_resume=0;assert(saturn_worker_begin(&q)==-3&&saturn_worker_retained()==-3);
                assert(saturn_test_thread_attempts==1&&!saturn_test_thread_starts&&medium.disk.reads==reads&&reserves==calls);
                puts("Saturn worker failed-resume permanent stack retained without recreation, inline execution or I/O passed");return 0;
            } else assert(!strcmp(argv[2],"normal"));
            assert(medium.disk.reads==reads&&reserves==calls);
        }
#endif
        bad=q;bad.live_count=SATURN_SESSION_LIVE_MAX+1;assert(saturn_session_begin(&bad)==-1);
        bad=q;bad.stack_seed=0;assert(saturn_session_begin(&bad)==-1);
        bad=q;bad.config.flags=SATURN_LK_BOOTSTRAP;assert(saturn_session_begin(&bad)==-1);
        bad=q;bad.bios_path="/bios/../saturn.bin";assert(saturn_session_begin(&bad)==-1);
        bad=q;bad.media_path="/roms/saturn/game.zip";assert(saturn_session_begin(&bad)==-1);
        assert(medium.disk.reads==reads&&reserves==calls&&sink.prepares==prepared);
#ifdef SATURN_WORKER_TEST
        void *private_stack=ayaneo_emu_stack(EMU_STACK_SATURN,EMU_STACK_BYTES);
        bad=q;bad.config.context=private_stack;assert(saturn_worker_begin(&bad)==-1);
        bad=q;bad.config.backup_ram=private_stack;assert(saturn_worker_begin(&bad)==-1);
        bad=q;bad.prepare_context=private_stack;assert(saturn_worker_begin(&bad)==-1);
        assert(medium.disk.reads==reads&&reserves==calls&&sink.prepares==prepared);
#endif
        for(int id=EMU_CORE_GBA;id<EMU_CORE_COUNT;id++) {
            assert(emu_core_acquire((enum emu_core_id)id));assert(saturn_session_begin(&q)==-2&&medium.disk.reads==reads&&reserves==calls);
            emu_core_release((enum emu_core_id)id);released();
        }
        bad=q;bad.config.context=pool;assert(saturn_session_begin(&bad)==-1&&medium.disk.reads==reads&&sink.prepares==prepared);released();
        bad=q;bad.config.backup_ram=(uint8_t *)pool+SATURN_KPA_IMAGE;assert(saturn_session_begin(&bad)==-1&&medium.disk.reads==reads);released();
        bad=q;bad.live_count=1;bad.live[0]=(struct saturn_kpa_range){pool,64};assert(saturn_session_begin(&bad)==-1);released();
        bad=q;bad.finish=(void (*)(void *))pool;assert(saturn_session_begin(&bad)==-1);released();
        fat_read_fn reader=volume.rd;volume.rd=(fat_read_fn)pool;
        assert(saturn_session_begin(&q)==-1&&medium.disk.reads==reads&&sink.prepares==prepared);
        volume.rd=reader;released();
        fat_write_fn writer=volume.wr;volume.wr=(fat_write_fn)pool;
        assert(saturn_session_begin(&q)==-1&&medium.disk.reads==reads&&sink.prepares==prepared);
        volume.wr=writer;released();
        sink.fail_prepare=1;assert(saturn_session_begin(&q)==-5&&medium.disk.reads==reads);sink.fail_prepare=0;released();
        unsigned videos=sink.videos;bad=q;bad.bios_path="/bios/short.bin";assert(saturn_session_begin(&bad)==-3&&sink.videos==videos);released();
        bad=q;bad.media_path="/roms/saturn/missing.iso";assert(saturn_session_begin(&bad)==-5&&sink.videos==videos);released();
        medium.disk.fail_lba=lba(&medium.disk,medium.bios+4);assert(saturn_session_begin(&q)==-3&&sink.videos==videos);medium.disk.fail_lba=0;released();
        sink.fail_cd=1;assert(saturn_session_begin(&q)==-3&&sink.videos==videos);sink.fail_cd=0;medium.disk.fail_lba=0;released();
#ifdef SATURN_CARD_TEST
        bad=q;bad.image_identity=1;reads=medium.disk.reads;assert(saturn_session_begin(&bad)==-1&&medium.disk.reads==reads);
        if(!packaged_profile)bad_profiles(&medium,&q);
#endif
        for(unsigned pal=0;pal<2;pal++)for(unsigned disc=0;disc<3;disc++) {
            char bios_path[32]="/bios/saturn.bin",media_path[64];
            strcpy(media_path,disc==2?"/roms/saturn/mixed.cue":"/roms/saturn/original.iso");
            q=request(&volume,seed);q.config.flags=pal?SATURN_LK_PAL:0;q.config.cart_ram_mib=disc==2?4:disc;q.bios_path=bios_path;q.media_path=disc?media_path:0;
            q.live_count=1;q.live[0]=(struct saturn_kpa_range){seed,65536};
            sink.request=&q;sink.bios_path=bios_path;sink.media_path=disc?media_path:0;sink.withdraw=1;
            for(unsigned i=0;i<65536;i++)seed[i]=(uint8_t)(i*31u+17u);
            memcpy(expected,seed,65536);
            unsigned before_bios=medium.bios_reads,before_cd=medium.cd_reads;
            assert(!saturn_session_begin(&q)&&saturn_session_retained());excluded();
#ifdef SATURN_HOST_TEST
            assert(vfp==(pal?50000u:60000u));
            unsigned before_pause=sink.videos;assert(!saturn_lk_pause(1)&&host_frame()==-2&&sink.videos==before_pause);
            assert(!saturn_lk_pause(0)&&saturn_lk_frame(0x8000,0)==-1);
#endif
#ifdef SATURN_WORKER_TEST
            void *worker_stack=ayaneo_emu_stack(EMU_STACK_SATURN,EMU_STACK_BYTES);
            assert(saturn_worker_backup_copy(worker_stack,65536)==-1&&saturn_worker_read32(0x06008000,worker_stack)==-1);
#endif
            assert(!q.volume&&bios_path[0]=='!'&&(!disc||media_path[0]=='!'));
            assert(medium.bios_reads>before_bios&&(!disc||medium.cd_reads>before_cd));
            memset(&q,0,sizeof q);memset(seed,0,65536);
            assert(saturn_session_backup_copy(seed,65536)==-1);
            assert(!saturn_session_backup_copy(copy,65536)&&!memcmp(copy,expected,65536));
            assert(saturn_session_backup_copy(pool,65536)==-1&&saturn_session_read32(0x06008000,pool)==-1);
            reads=medium.disk.reads;fat_vol snapshot=volume;if(!disc)memset(&volume,0,sizeof volume);
            unsigned inputs_before=sink.inputs;
            assert(!saturn_session_frame()&&sink.inputs>inputs_before);uint32_t counter=0,stack=0;
            assert(!saturn_session_read32(0x06008000,&counter)&&counter&& !saturn_session_read32(0x06008004,&stack)&&stack==0x060ff000);
            expected[1]=0x5a;assert(saturn_session_backup_dirty()==1&&!saturn_session_backup_copy(copy,65536)&&!memcmp(copy,expected,65536));
            assert(disc||medium.disk.reads==reads);
            /* Reset uses owned BIOS bytes after caller metadata/initial backup
             * and (BIOS-only) volume have been withdrawn. Never clear dirty RAM. */
            unsigned reset_bios=medium.bios_reads,reset_saves=sink.saves,reset_reserves=reserves,reset_syncs=syncs;
#ifdef SATURN_HOST_TEST
            assert(!saturn_lk_pause(1));
#endif
            for(unsigned reset=0;reset<3;reset++) {
                assert(!saturn_session_reset()&&saturn_session_retained());excluded();
                assert(!saturn_session_read32(0x06008000,&counter)&&!counter);
                assert(saturn_session_backup_dirty()==1&&!saturn_session_backup_copy(copy,65536)&&!memcmp(copy,expected,65536));
#ifdef SATURN_HOST_TEST
                assert(!saturn_lk_pause(0));
#endif
                assert(!saturn_session_frame()&&!saturn_session_read32(0x06008000,&counter)&&counter);
                assert(!saturn_session_read32(0x06008004,&stack)&&stack==0x060ff000);
#ifdef SATURN_HOST_TEST
                assert(!saturn_lk_pause(1));
#endif
            }
            capture_session(pool,copy,expected,counter,seed,disc==2?4:disc,pal);
#ifdef SATURN_HOST_TEST
            assert(!saturn_lk_pause(0));
#endif
            assert(medium.bios_reads==reset_bios&&sink.saves==reset_saves&&reserves==reset_reserves&&syncs==reset_syncs);
            size_t staged=checkpoint_session(pool,counter,disc);
            if(pal&&disc==2) {
#ifdef SATURN_HOST_TEST
                assert(!saturn_lk_pause(1));
#endif
                unsigned cd_before=medium.cd_reads;medium.disk.fail_lba=lba(&medium.disk,medium.cd);
                assert(saturn_session_reset()==-3&&medium.cd_reads>cd_before&&saturn_session_retained());
                medium.disk.fail_lba=0;
#ifdef SATURN_HOST_TEST
                assert(!saturn_lk_pause(0));
#endif
                assert(saturn_session_frame()==-3&&saturn_session_reset()==-3);
                assert(saturn_session_capture_size()==-3&&saturn_session_capture(copy,65536)==-3);
                assert(saturn_session_backup_dirty()==1&&!saturn_session_backup_copy(copy,65536)&&!memcmp(copy,expected,65536));
            }
            unsigned closes_before=sink.closes;
            sink.fail_save=1;assert(saturn_session_end(0)==-5&&saturn_session_retained()&&sink.closes==closes_before);excluded();
            assert(!memcmp((uint8_t *)pool+SATURN_KPA_IMAGE+SATURN_SLOT_HEADER,"SATCAP04",8));
            if(pal&&disc) {
                unsigned saves=sink.saves;assert(!saturn_session_end(1)&&sink.saves==saves);
            } else {
                assert(!saturn_session_frame());sink.fail_save=0;
                assert(!saturn_session_backup_flush()&&!saturn_session_backup_dirty()&&!memcmp(sink.saved,expected,65536));
                if(pal) {
                    sink.fail_clock=1;assert(saturn_session_frame()==-3);unsigned ticks_before=sink.ticks;
                    assert(saturn_session_frame()==-3&&sink.ticks==ticks_before&&saturn_session_reset()==-3);sink.fail_clock=0;
                }
                assert(!saturn_session_end(0));
            }
            assert(sink.closes==closes_before+1);
            all((uint8_t *)pool+SATURN_KPA_IMAGE,SATURN_SLOT_HEADER+staged,0);
            sink.fail_save=0;volume=snapshot;released();
#ifdef SATURN_HOST_TEST
            assert(g_genesis_aspect==7&&g_genesis_filter==9&&g_genesis_aspect_x1000==1777&&vfp==777);
#endif
        }
        assert(sink.audio&&sink.saves&&hash(&medium.disk)==medium_hash);free(medium.disk.bytes);
    }
    assert(!critical&&!munmap(pool,SATURN_KPA_POOL+4096u));free(image);free(seed);free(copy);free(expected);free(sink.saved);
#ifdef SATURN_WORKER_TEST
    assert(saturn_test_thread_starts==1&&!saturn_test_wait_failures&&saturn_test_concurrent_checks==1);
    assert(!saturn_worker_retained()&&!saturn_worker_end(0));
    printf("Saturn reusable guarded 256 KiB worker: real FAT16/32 BIOS/CD/SH-2/AV/backup, copied metadata, Kick/Done retry, concurrent/callback reentry and dirty close passed: %s\n",argv[2]);
#endif
#ifdef SATURN_HOST_TEST
    assert(displayed&&submitted&&restored&&silenced);
    puts("Saturn KPA hardware adapter on real worker/core: RGB565/44100-Hz AV, both pads, PAL/NTSC VFP, pause, guarded writer preparation and restore-before-lease-release passed");
#endif
#ifdef SATURN_CARD_TEST
    puts("Saturn packaged-card selected identity reached real owned BIOS/CD/SH-2/AV with source withdrawal and close recovery");
#endif
    puts("Saturn actual owned-service capture passed: exact RTC/tick fractions, unchanged external callbacks, non-consuming noise and complete positive-pad wire/cursor state through BIOS/CD worker/paused routes");
    puts("Saturn complete native RAM-cartridge capture passed: absent/1/4 MiB selection, guest-written bank/end markers, every byte/length/version, real BIOS/CD worker/paused routes, deterministic capture after retained reset and guarded output");
    puts("Saturn serialized native capture passed: real PAL/NTSC BIOS/CD, deterministic exports, dirty backup/CPU/AV/time preservation, all-pool/stack/live exclusions, short output refusal, no media/cache/arena reacquire and failure parking");
    puts("Saturn retained owned-BIOS reset passed: repeated PAL/NTSC BIOS/CD CPU restart, exact dirty backup, no BIOS reload/save/image-cache/arena reacquire, guarded worker, mid-reset CD I/O parking and failed-frame refusal");
    puts("Saturn owned flat BIOS/CD session passed: real fragmented FAT16/FAT32 BIOS reset PC/SP, ISO/CUE/CS2 admission, PAL/NTSC SH-2/AV, source withdrawal, guarded callbacks, pre-I/O caller spans/writer preparation, backup retry/discard and failed-frame parking");return 0;
}
