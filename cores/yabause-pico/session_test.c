/* SPDX-License-Identifier: GPL-2.0-or-later; generated BIOS/disc, no real media. */
#define _GNU_SOURCE
#include "../../emu/saturn/saturn_session.h"
#include "pad.h"
#ifdef SATURN_WORKER_TEST
#include "../../emu/saturn/saturn_worker.h"
#include "worker_posix.h"
#define saturn_session_begin saturn_worker_begin
#define saturn_session_retained saturn_worker_retained
#define saturn_session_frame saturn_worker_frame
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
#undef saturn_session_backup_dirty
#undef saturn_session_backup_copy
#undef saturn_session_backup_flush
#undef saturn_session_read32
#undef saturn_session_end
#define saturn_session_begin saturn_lk_begin
#define saturn_session_retained saturn_lk_retained
#define saturn_session_frame host_frame
#define saturn_session_backup_dirty saturn_lk_backup_dirty
#define saturn_session_backup_copy saturn_lk_backup_copy
#define saturn_session_backup_flush saturn_lk_backup_flush
#define saturn_session_read32 saturn_lk_read32
#define saturn_session_end saturn_lk_end
static int host_frame(void);
#endif
#include "kpa_owner_fixture.h"
#include "flat-identity.h"
#include <stdio.h>
#include <sys/mman.h>
struct medium {struct disk disk;uint32_t bios,cd,bios_dir;unsigned bios_reads,cd_reads;};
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
    assert(saturn_session_begin((const void *)(uintptr_t)1)==-2&&saturn_session_frame()==-2&&saturn_session_end(0)==-2);
    assert(saturn_session_backup_dirty()==-2&&saturn_session_backup_copy(0,0)==-2&&saturn_session_backup_flush()==-2);
    assert(saturn_session_read32(0,0)==-2&&saturn_kpa_call(0,0)==-2);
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
int card_writer_pending(void) {return 0;}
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
static void make_media(struct medium *m,unsigned fat32,const uint8_t *image,size_t bytes)
{
    memset(m,0,sizeof *m);struct disk *d=&m->disk;make_disk(d,fat32,image,bytes);
    uint32_t next=5+(uint32_t)((bytes+511)/512)*2+16,root=fat32?lba(d,2):d->data-2;
    m->bios_dir=directory(d,&next,root,1,"BIOS       ");
    uint32_t roms=directory(d,&next,root,2,"ROMS       "),saturn=directory(d,&next,roms,0,"SATURN     ");
    uint8_t *bios=malloc(0x80000);assert(bios);for(unsigned i=0;i<0x80000;i++)bios[i]=(uint8_t)(i*13u+(i>>9)+37u);
    uint32_t pc=fat32?0x20000100u:0x100u;be32(bios,pc);be32(bios+4,0x060ff000);be32(bios+8,pc);be32(bios+12,0x060ff000);
    /* Real reset PC/SP, counter, and backup bus write; never manual bootstrap. */
    const uint8_t program[]={0xd1,0x05,0xd2,0x06,0x11,0xf1,0xe0,0x5a,0x22,0x00,0xe0,0x00,
        0x70,0x01,0x21,0x02,0xaf,0xfc,0x00,0x09,0x00,0x09,0x00,0x09,0x06,0x00,0x80,0x00,0x00,0x18,0x00,0x00};
    memcpy(bios+0x100,program,sizeof program);m->bios=add_file(d,&next,m->bios_dir,0,"SATURN  BIN",bios,0x80000);free(bios);
    entry(d->bytes+(size_t)m->bios_dir*512+32,"SHORT   BIN",0,m->bios,0x7ffff);
    uint8_t *iso=calloc(24,2048);assert(iso);memcpy(iso,"SEGA SEGASATURN ",16);memcpy(iso+0x30,"20261212",8);iso[0x40]='J';
    m->cd=add_file(d,&next,saturn,0,"ORIGINALISO",iso,24*2048);free(iso);
    uint8_t tone[4*2352];for(unsigned i=0;i<sizeof tone;i++)tone[i]=(uint8_t)(i*11u+29u);
    add_file(d,&next,saturn,1,"TONE    BIN",tone,sizeof tone);
    const char cue[]="FILE \"original.iso\" BINARY\n TRACK 01 MODE1/2048\n INDEX 01 00:00:00\nFILE \"tone.bin\" BINARY\n TRACK 02 AUDIO\n INDEX 01 00:00:00\n";
    add_file(d,&next,saturn,2,"MIXED   CUE",(const uint8_t *)cue,sizeof cue-1);
}
static void released(void)
{assert(!saturn_session_retained()&&saturn_session_frame()==-1);available();}
static struct saturn_session_request request(fat_vol *volume,uint8_t *seed)
{
    struct saturn_session_request q={.volume=volume,.bios_path="/bios/saturn.bin",.media_path="/roms/saturn/original.iso",
        .image_identity=SATURN_TEST_IMAGE_CRC,.stack_seed=0x456789ab,.prepare=prepare,.prepare_context=&sink,.finish=close_session,
        .config={.size=sizeof q.config,.version=1,.pointer_bits=sizeof(void *)*8u,.context=&sink,.video=video,.audio=audio,
            .monotonic_us=ticks,.save_backup=save,.backup_ram=seed,.backup_bytes=65536,.pad_ports=3,.digital_input=input}};return q;
}
int main(int argc,char **argv)
{
#ifdef SATURN_WORKER_TEST
    assert(argc==3);saturn_test_wait_failures=2;
    assert(!saturn_worker_retained()&&!saturn_worker_end(0)&&saturn_worker_end(2)==-1);
    assert(saturn_worker_begin(0)==-1&&saturn_worker_frame()==-1);
    assert(!saturn_test_thread_attempts&&!saturn_test_thread_starts);
#else
    assert(argc==2);
#endif
    FILE *f=fopen(argv[1],"rb");assert(f&&!fseek(f,0,SEEK_END));long n=ftell(f);assert(n>=64&&!fseek(f,0,SEEK_SET));
    file_bytes=(size_t)n;uint8_t *image=malloc(file_bytes),*seed=malloc(65536),*copy=malloc(65536),*expected=malloc(65536);sink.saved=malloc(65536);
    assert(image&&seed&&copy&&expected&&sink.saved&&fread(image,1,file_bytes,f)==file_bytes&&!fclose(f));
    memset(seed,0,65536);
    void *pool=mmap(0,SATURN_KPA_POOL+4096u,PROT_READ|PROT_WRITE|PROT_EXEC,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);assert(pool!=MAP_FAILED);
    reservation=pool;reservation_bytes=SATURN_KPA_POOL;additional_transition=guarded;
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
        sink.fail_prepare=1;assert(saturn_session_begin(&q)==-5&&medium.disk.reads==reads);sink.fail_prepare=0;released();
        unsigned videos=sink.videos;bad=q;bad.bios_path="/bios/short.bin";assert(saturn_session_begin(&bad)==-3&&sink.videos==videos);released();
        bad=q;bad.media_path="/roms/saturn/missing.iso";assert(saturn_session_begin(&bad)==-5&&sink.videos==videos);released();
        medium.disk.fail_lba=lba(&medium.disk,medium.bios+4);assert(saturn_session_begin(&q)==-3&&sink.videos==videos);medium.disk.fail_lba=0;released();
        sink.fail_cd=1;assert(saturn_session_begin(&q)==-3&&sink.videos==videos);sink.fail_cd=0;medium.disk.fail_lba=0;released();
        for(unsigned pal=0;pal<2;pal++)for(unsigned disc=0;disc<3;disc++) {
            char bios_path[32]="/bios/saturn.bin",media_path[64];
            strcpy(media_path,disc==2?"/roms/saturn/mixed.cue":"/roms/saturn/original.iso");
            q=request(&volume,seed);q.config.flags=pal?SATURN_LK_PAL:0;q.bios_path=bios_path;q.media_path=disc?media_path:0;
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
            unsigned closes_before=sink.closes;
            sink.fail_save=1;assert(saturn_session_end(0)==-5&&saturn_session_retained()&&sink.closes==closes_before);excluded();
            if(pal&&disc) {
                unsigned saves=sink.saves;assert(!saturn_session_end(1)&&sink.saves==saves);
            } else {
                assert(!saturn_session_frame());sink.fail_save=0;
                assert(!saturn_session_backup_flush()&&!saturn_session_backup_dirty()&&!memcmp(sink.saved,expected,65536));
                if(pal) {
                    sink.fail_clock=1;assert(saturn_session_frame()==-3);unsigned ticks_before=sink.ticks;
                    assert(saturn_session_frame()==-3&&sink.ticks==ticks_before);sink.fail_clock=0;
                }
                assert(!saturn_session_end(0));
            }
            assert(sink.closes==closes_before+1);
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
    puts("Saturn owned flat BIOS/CD session passed: real fragmented FAT16/FAT32 BIOS reset PC/SP, ISO/CUE/CS2 admission, PAL/NTSC SH-2/AV, source withdrawal, guarded callbacks, pre-I/O caller spans/writer preparation, backup retry/discard and failed-frame parking");return 0;
}
