/* SPDX-License-Identifier: GPL-2.0-or-later; Linux host of the exact native image.
 * Only the linked-host variant directly links the production machine. */
#define _GNU_SOURCE
#include "ps1_blob_abi.h"
#include "blob_hash.h"
#include "io_state_layout.h"
#include "../../emu/ps1/ps1_state_file.h"
#include "../../emu/gba/fat_wr.h"
#ifndef PS1_BLOB_LINKED
#include "../../emu/ps1/ps1_core_loader.h"
#include "../../emu/ps1/ps1_kpa_owner.h"
#include "../../emu/gba/emu_ownership.h"
#include "../../emu/ps1/ps1_worker.h"
#include "worker_posix.h"
#include <sys/mman.h>
#endif
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static const struct ps1_blob_exports *api;
static unsigned reads,writes,videos,samples,nonzero,green,media_beats;
static unsigned fail_body,body_faults;
static unsigned fail_export_write,export_write_faults;
static unsigned fail_reads,reset_read_faults;
static uintptr_t fail_card_lo;
static uintptr_t fail_write_lo;
static unsigned card_read_faults,card_write_faults,partial_sectors,forwarded_puts,forwarded_paths;
static const uint8_t *boot_ram;
static const char body_marker[]="Original overlay CD second text block";
struct output_trace {uint64_t video_hash,audio_hash;unsigned video_calls,audio_frames;};
static struct output_trace trace;
#ifndef PS1_BLOB_LINKED
static int owner_mode,owner_unavailable,worker_mode,writer_pending;
static void *owner_arena;
static unsigned owner_reservations;
static void worker_reentry(void)
{
    ps1_test_worker_require_current();
    assert(ps1_worker_begin(0)==PS1_BLOB_BUSY && ps1_worker_frame(0,0)==PS1_BLOB_BUSY);
    assert(ps1_worker_end(1)==PS1_BLOB_BUSY && ps1_worker_retained()==PS1_BLOB_BUSY);
    assert(ps1_worker_reset()==PS1_BLOB_BUSY && ps1_worker_card_dirty()==PS1_BLOB_BUSY);
    assert(ps1_worker_pause(1)==PS1_BLOB_BUSY && ps1_worker_present()==PS1_BLOB_BUSY);
    assert(ps1_worker_snapshot_capture()==PS1_BLOB_BUSY && ps1_worker_snapshot_restore()==PS1_BLOB_BUSY);
    assert(ps1_worker_snapshot_drop()==PS1_BLOB_BUSY && ps1_worker_card_save(0)==PS1_BLOB_BUSY);
    assert(ps1_worker_identity(NULL)==PS1_BLOB_BUSY);
    assert(ps1_worker_snapshot_info(NULL)==PS1_BLOB_BUSY);
    assert(ps1_worker_snapshot_export()==PS1_BLOB_BUSY);
    assert(ps1_worker_snapshot_save(0)==PS1_BLOB_BUSY && ps1_worker_snapshot_suspend()==PS1_BLOB_BUSY);
    assert(ps1_worker_snapshot_load(0)==PS1_BLOB_BUSY && ps1_worker_snapshot_resume()==PS1_BLOB_BUSY);
}
static void owner_excluded(void)
{
    for(int id=EMU_CORE_GBA;id<EMU_CORE_COUNT;id++) assert(!emu_core_acquire((enum emu_core_id)id));
    emu_core_release(EMU_CORE_NEO); assert(!emu_core_acquire(EMU_CORE_GBA));
}
void *ayaneo_extended_arena_reserve(unsigned int *bytes)
{
    if(worker_mode)worker_reentry();
    ++owner_reservations;owner_excluded();
    assert(ps1_kpa_begin(NULL)==PS1_BLOB_BUSY && ps1_session_end(1)==PS1_BLOB_BUSY);
    *bytes=owner_unavailable ? 0 : 256u*1024u*1024u;return owner_unavailable ? NULL : owner_arena;
}
#endif
static uint64_t fold(uint64_t h,const void *data,unsigned bytes)
{ const uint8_t *p=data;for(unsigned i=0;i<bytes;i++)h=(h^p[i])*1099511628211ull;return h; }
static void reentry(void)
{
#ifndef PS1_BLOB_LINKED
    if(worker_mode)worker_reentry();
    if(owner_mode) {
        owner_excluded();assert(ps1_kpa_begin(NULL)==PS1_BLOB_BUSY);
        assert(ps1_session_end(1)==PS1_BLOB_BUSY && ps1_session_frame(0,0)==PS1_BLOB_BUSY);
        assert(ps1_session_reset()==PS1_BLOB_BUSY && ps1_session_card_dirty()==PS1_BLOB_BUSY);
        assert(ps1_session_card_save(0)==PS1_BLOB_BUSY && ps1_session_snapshot_capture()==PS1_BLOB_BUSY);
        assert(ps1_session_snapshot_restore()==PS1_BLOB_BUSY && ps1_session_snapshot_drop()==PS1_BLOB_BUSY);
        assert(ps1_session_identity(NULL)==PS1_BLOB_BUSY);
        assert(ps1_session_snapshot_info(NULL)==PS1_BLOB_BUSY);
        assert(ps1_session_snapshot_export()==PS1_BLOB_BUSY);
        assert(ps1_session_snapshot_save(0)==PS1_BLOB_BUSY && ps1_session_snapshot_suspend()==PS1_BLOB_BUSY);
        assert(ps1_session_snapshot_load(0)==PS1_BLOB_BUSY && ps1_session_snapshot_resume()==PS1_BLOB_BUSY);
        return;
    }
#endif
    assert(api->close(1)==PS1_BLOB_BUSY);
    assert(api->open_cd(NULL,NULL,NULL,NULL,0,0)==PS1_BLOB_BUSY);
    assert(api->card_dirty()==PS1_BLOB_BUSY && api->card_save(0)==PS1_BLOB_BUSY);
    assert(api->snapshot_capture(NULL,0,NULL,0,NULL)==PS1_BLOB_BUSY);
    assert(api->snapshot_restore()==PS1_BLOB_BUSY && api->snapshot_drop()==PS1_BLOB_BUSY);
    assert(api->reset()==PS1_BLOB_BUSY);
    assert(api->identity(NULL)==PS1_BLOB_BUSY);
    assert(api->snapshot_export(NULL,0,NULL)==PS1_BLOB_BUSY);
    assert(api->snapshot_import(NULL,0,NULL,0,NULL,0,NULL)==PS1_BLOB_BUSY);
}
static unsigned rd(void *ctx,uint32_t lba,uint32_t n,void *p)
{
    ++reads;
    if(api
#ifndef PS1_BLOB_LINKED
        ||owner_mode
#endif
    )reentry();
    if(fail_reads) {++reset_read_faults;return 0;}
    if(fail_card_lo && (uintptr_t)p>=fail_card_lo && (uintptr_t)p-fail_card_lo<PS1_BLOB_CARD_BYTES) {
        ++card_read_faults;return 0;
    }
    FILE *f=ctx;
    unsigned done=fseek(f,(long)lba*512,SEEK_SET)?0:(unsigned)fread(p,512,n,f);
    /* Target guest-body loading, not the new read-only content hash pass. */
    if(fail_body && done==n && boot_ram && boot_ram[0]==0x80 && boot_ram[1]==0x1f &&
       boot_ram[2]==0x08 && boot_ram[3]==0x3c) for(unsigned i=0;i+sizeof(body_marker)<=n*512u;i++)
        if(!memcmp((const uint8_t *)p+i,body_marker,sizeof(body_marker))) {
            /* The first text block has already reached owned guest RAM. */
            assert(boot_ram && boot_ram[0]==0x80 && boot_ram[1]==0x1f && boot_ram[2]==0x08 && boot_ram[3]==0x3c);
            ++body_faults;return 0;
        }
    return done;
}
static unsigned wr(void *ctx,uint32_t lba,uint32_t n,const void *p)
{
    ++writes;
    if(api
#ifndef PS1_BLOB_LINKED
        ||owner_mode
#endif
    )reentry();
    FILE *f=ctx;
    if(fseek(f,(long)lba*512,SEEK_SET))return 0;
    if(fail_export_write && n && !memcmp(p,"PS1STATE",8)) {
        assert(fwrite(p,512,1,f)==1);++export_write_faults;return n>1?1:0;
    }
    if(fail_write_lo && (uintptr_t)p>=fail_write_lo && (uintptr_t)p-fail_write_lo<PS1_BLOB_CARD_BYTES) {
        /* Accept one actual data sector, then report a short/failed transfer.
         * Metadata and cleanup writes still use the real FAT implementation. */
        assert(n&&fwrite(p,512,1,f)==1);++partial_sectors;++card_write_faults;return n>1 ? 1 : 0;
    }
    return (unsigned)fwrite(p,512,n,f);
}
static int32_t host_put(void *v,const char *d,const char *n,const void *p,uint32_t bytes)
{ reentry();++forwarded_puts;return fat_wr_put(v,d,n,p,bytes); }
static int32_t host_mkpath(void *v,const char *p)
{ reentry();++forwarded_paths;return fat_wr_mkpath(v,p); }
static void fatal(void *ctx,int32_t status) { (void)ctx; fprintf(stderr,"PS1 overlay fatal %d\n",(int)status); exit(99); }
static int32_t log_out(void *ctx,int32_t fd,const void *p,uint32_t n)
{ (void)ctx;if(fd==1 && !n){reentry();++media_beats;return 0;}return fd==1||fd==2?(int32_t)fwrite(p,1,n,stderr):-1; }
static void video(void *ctx,const struct ps1_blob_frame *f)
{
    (void)ctx; reentry(); ++videos;
    ++trace.video_calls;
    const uint32_t meta[]={f->bgr24,f->x,f->y,f->w,f->h,f->output_w,f->output_h};
    trace.video_hash=fold(trace.video_hash,meta,sizeof(meta));
    if(f->pixels) for(unsigned y=0;y<f->h;y++)
        trace.video_hash=fold(trace.video_hash,(const uint8_t *)f->pixels+y*f->stride_bytes,f->w*(f->bgr24?3:2));
    if(f->pixels && !f->bgr24) for(unsigned y=0;y<f->h;y++) for(unsigned x=0;x<f->w;x++) {
        assert((f->h-1)*f->stride_bytes+f->w*2<=f->available);
        const uint16_t *row=(const uint16_t *)((const uint8_t *)f->pixels+y*f->stride_bytes);
        green+=(row[x]&0x7fff)==0x03e0;
    }
}
static void audio(void *ctx,const int16_t *p,uint32_t n)
{ (void)ctx; reentry(); samples+=n;trace.audio_frames+=n;trace.audio_hash=fold(trace.audio_hash,p,n*4);for(unsigned i=0;i<n*2;i++)nonzero+=p[i]!=0; }
static void put32(uint8_t *p,uint32_t v) { for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(v>>(i*8)); }
static uint8_t card_pattern(unsigned slot,unsigned byte,unsigned salt)
{ uint8_t p=(uint8_t)(byte*13u+7u);return (uint8_t)((slot ? (uint8_t)~p : p)^salt); }
static void card_fixture(fat_vol *v,const char *name,unsigned salt)
{
    /* Actual original MIPS SIO writes, one checked transaction per card.
     * The runner needs only the public ABI and owned RAM, never SIO symbols. */
    uint8_t data[2048+16384]={0};unsigned n=0;
    memcpy(data,"PS-X EXE",8);put32(data+0x10,0x80010000);put32(data+0x18,0x80010000);put32(data+0x1c,16384);
#define EMIT(op) do {assert(n<4096);put32(data+2048+4*n++,(op));} while(0)
    EMIT(0x3c081f80u);
    for(unsigned slot=0;slot<2;slot++) {
        uint8_t tx[138]={0x81,0x57,0,0,3,255};
        for(unsigned i=0;i<128;i++)tx[6+i]=card_pattern(slot,i,salt);
        tx[134]=tx[4]^tx[5];for(unsigned i=0;i<128;i++)tx[134]^=tx[6+i];
        EMIT(0x3c108001u);EMIT(0x36108000u|(slot<<8)); /* s0 = guest replies */
        EMIT(0xa500104au);EMIT(0x34091003u|(slot<<13));EMIT(0xa509104au);
        for(unsigned i=0;i<sizeof(tx);i++) {
            EMIT(0x34090000u|tx[i]);EMIT(0xa1091040u);
            EMIT(0x340a0190u);EMIT(0x254affffu);EMIT(0x1540fffeu);EMIT(0);
            EMIT(0x910b1040u);EMIT(0);EMIT(0xa20b0000u|i);
        }
    }
    EMIT(0x3409beefu);EMIT(0xa60900f0u);EMIT(0x1000ffffu);EMIT(0);
#undef EMIT
    assert(!fat_wr_put(v,"/roms/ps1",name,data,sizeof(data)));
}
static void dual(uint8_t *p,uint32_t v,unsigned n)
{ for(unsigned i=0;i<n;i++) {p[i]=(uint8_t)(v>>(8u*i));p[n+i]=(uint8_t)(v>>(8u*(n-1-i)));} }
static unsigned entry(uint8_t *p,const char *name,unsigned len,unsigned lba,unsigned bytes,int dir)
{
    unsigned n=33u+len+!(len&1u);memset(p,0,n);p[0]=n;
    dual(p+2,lba,4);dual(p+10,bytes,4);p[25]=dir?2:0;dual(p+28,1,2);p[32]=len;memcpy(p+33,name,len);return n;
}
static void cd_fixture(fat_vol *v,const uint8_t *exe,unsigned bytes)
{
    /* Original minimal primary ISO tree, CNF and generated MIPS/ADPCM EXE. */
    enum {SECTORS=32,ROOT=20,CNF=21,EXE=22};
    static const char config[]="TCB=4\nEVENT=10\nSTACK=801F0000\nBOOT=cdrom:\\FLAT.EXE;1\n";
    uint8_t *iso=calloc(SECTORS,2048),*raw=calloc(SECTORS,2352);assert(iso&&raw&&bytes==6144);
    uint8_t *p=iso+16*2048;p[0]=1;memcpy(p+1,"CD001",5);p[6]=1;
    dual(p+80,SECTORS,4);dual(p+120,1,2);dual(p+124,1,2);dual(p+128,2048,2);p[881]=1;
    entry(p+156,"\0",1,ROOT,2048,1);
    p=iso+17*2048;p[0]=255;memcpy(p+1,"CD001",5);p[6]=1;
    p=iso+ROOT*2048;unsigned n=entry(p,"\0",1,ROOT,2048,1);
    n+=entry(p+n,"\1",1,ROOT,2048,1);n+=entry(p+n,"SYSTEM.CNF;1",12,CNF,sizeof(config)-1,0);
    entry(p+n,"FLAT.EXE;1",10,EXE,bytes,0);
    memcpy(iso+CNF*2048,config,sizeof(config)-1);memcpy(iso+EXE*2048,exe,bytes);
    assert(!fat_wr_put(v,"/roms/ps1","BOOT.ISO",iso,SECTORS*2048));
    static const char cooked_cue[]="FILE \"BOOT.ISO\" BINARY\n TRACK 01 MODE1/2048\n INDEX 01 00:00:00\n";
    assert(!fat_wr_put(v,"/roms/ps1","BOOT.CUE",cooked_cue,sizeof(cooked_cue)-1));
    for(unsigned mode=1;mode<=2;mode++) {
        memset(raw,0,SECTORS*2352);
        for(unsigned i=0;i<SECTORS;i++) {
            p=raw+i*2352;memset(p+1,255,10);p[13]=2;p[14]=(i/10u)*16u+i%10u;p[15]=mode;
            if(mode==2)p[18]=p[22]=8;
            memcpy(p+(mode==1?16:24),iso+i*2048,2048);
        }
        assert(!fat_wr_put(v,"/roms/ps1",mode==1?"MODE1.BIN":"MODE2.BIN",raw,SECTORS*2352));
        static const char mode1_cue[]="FILE \"MODE1.BIN\" BINARY\n TRACK 01 MODE1/2352\n INDEX 01 00:00:00\n";
        if(mode==1)assert(!fat_wr_put(v,"/roms/ps1","MODE1.CUE",mode1_cue,sizeof(mode1_cue)-1));
    }
    iso[16*2048+1]='X';assert(!fat_wr_put(v,"/roms/ps1","BAD.ISO",iso,SECTORS*2048));
    static const char missing_cue[]="FILE \"MISSING.BIN\" BINARY\n TRACK 01 MODE2/2352\n INDEX 01 00:00:00\n";
    assert(!fat_wr_put(v,"/roms/ps1","MISSING.CUE",missing_cue,sizeof(missing_cue)-1));
    free(iso);free(raw);
}
static void fixture(fat_vol *v)
{
    uint8_t data[2048+4096]={0}; unsigned n=0;
    memcpy(data,"PS-X EXE",8); put32(data+0x10,0x80010000); put32(data+0x18,0x80010000); put32(data+0x1c,4096);
#define EMIT(op) do { assert(n<1024); put32(data+2048+4*n++,(op)); } while(0)
#define WRITE(reg,val,op) do { uint32_t z=(val); EMIT(0x3c090000u|(z>>16));EMIT(0x35290000u|(z&65535));EMIT((op)|(reg)); } while(0)
    EMIT(0x3c081f80u);
    WRITE(0x1814,0x03000000u,0xad090000u); /* display enabled */
    WRITE(0x1810,0x0200ff00u,0xad090000u); WRITE(0x1810,0,0xad090000u); WRITE(0x1810,0x00f00100u,0xad090000u);
    WRITE(0x1da6,0x200,0xa5090000u); WRITE(0x1da8,0x0700,0xa5090000u);
    for(unsigned i=0;i<7;i++) WRITE(0x1da8,0x7777,0xa5090000u);
    WRITE(0x1d80,0x3fff,0xa5090000u);WRITE(0x1d82,0x3fff,0xa5090000u);
    WRITE(0x1c00,0x3fff,0xa5090000u);WRITE(0x1c02,0x1fff,0xa5090000u);
    WRITE(0x1c04,0x1000,0xa5090000u);WRITE(0x1c06,0x200,0xa5090000u);
    WRITE(0x1c08,0x000f,0xa5090000u);WRITE(0x1c0a,0x1fc0,0xa5090000u);WRITE(0x1c0e,0x200,0xa5090000u);
    WRITE(0x1daa,0xc000,0xa5090000u);WRITE(0x1d88,1,0xa5090000u);
    EMIT(0x3411beefu);EMIT(0x3c108001u);EMIT(0x36109000u);
    /* A real evolving guest counter makes snapshot replay observable in RAM. */
    EMIT(0x8e090000u);EMIT(0);EMIT(0x25290001u);EMIT(0xae090000u);EMIT(0x1000fffbu);EMIT(0);
#undef EMIT
#undef WRITE
    assert(!fat_wr_mkpath(v,"/roms/ps1")); assert(!fat_wr_put(v,"/roms/ps1","FLAT.EXE",data,sizeof(data)));
    assert(!fat_wr_put(v,"/roms/ps1","BAD.EXE",data,16));
    memcpy(data+4096,body_marker,sizeof(body_marker));cd_fixture(v,data,sizeof(data));
    card_fixture(v,"CARDA.EXE",0);card_fixture(v,"CARDB.EXE",0x5a);
}
static void *arena(unsigned bytes,void **allocation)
{ *allocation=malloc(bytes+128);assert(*allocation);return (void *)(((uintptr_t)*allocation+127u)&~(uintptr_t)63u); }
static void disk_card(fat_vol *v,unsigned slot,void *image,unsigned bytes,int write_image)
{
    /* Outside any core call: inspect/stage the real disk with reentry probes
     * detached. This does not bypass the production overlay's writer path. */
    const struct ps1_blob_exports *saved=api;api=NULL;
    const char *name=slot ? "CARD2.MCD" : "CARD1.MCD";
    if(write_image) {
        assert(!fat_wr_mkpath(v,"/saves/ps1"));assert(!fat_wr_put(v,"/saves/ps1",name,image,bytes));
    } else {
        const char *path=slot ? "/saves/ps1/CARD2.MCD" : "/saves/ps1/CARD1.MCD";
        fat_file f;assert(!fat_open(v,path,&f)&&f.size==bytes&&fat_read(&f,0,image,bytes)==bytes);
    }
    api=saved;
}
static void filled(const void *p,unsigned bytes,uint8_t value)
{ for(unsigned i=0;i<bytes;i++)assert(((const uint8_t *)p)[i]==value); }
static void card_guest(const struct ps1_blob_memory *m)
{
    const uint8_t *ram=m->cpu;
    for(unsigned i=0;i<24 && ram[0x181f0]!=0xef;i++)assert(!api->frame(0,0));
    assert(ram[0x181f0]==0xef && ram[0x181f1]==0xbe);
    assert(ram[0x18089]==0x47 && ram[0x18189]==0x47); /* actual SIO final replies */
    assert(api->card_dirty()==3);
}
static void card_tests(fat_vol *v,const struct ps1_blob_memory *m,const struct ps1_blob_av *av,
    const struct ps1_blob_requirements *r,void *heap)
{
    void *raw;struct ps1_blob_memory cm=*m;
    cm.card_work=arena(r->card_work,&raw);cm.card_work_bytes=r->card_work;cm.card_enabled=3;
    assert(r->card_work==PS1_BLOB_CARD_WORK_BYTES);
    uint8_t *expected=malloc(r->card_work),*readback=malloc(PS1_BLOB_CARD_BYTES);assert(expected&&readback);
    assert(api->card_dirty()==PS1_BLOB_ARGUMENT && api->card_save(0)==PS1_BLOB_ARGUMENT);
    struct ps1_blob_memory bad=cm;bad.card_enabled=4;
    assert(api->open_exe(v,"/roms/ps1/CARDA.EXE",&bad,av,0,0)==PS1_BLOB_ARGUMENT);
    bad=cm;bad.card_create=4;assert(api->open_exe(v,"/roms/ps1/CARDA.EXE",&bad,av,0,0)==PS1_BLOB_ARGUMENT);
    bad=cm;bad.card_work_bytes--;assert(api->open_cd(v,"/roms/ps1/BOOT.ISO",&bad,av,0,0)==PS1_BLOB_ARGUMENT);
    bad=cm;bad.card_work=m->cpu;assert(api->open_exe(v,"/roms/ps1/CARDA.EXE",&bad,av,0,0)==PS1_BLOB_ARGUMENT);
    bad=cm;bad.card_work=heap;assert(api->open_exe(v,"/roms/ps1/CARDA.EXE",&bad,av,0,0)==PS1_BLOB_ARGUMENT);
    bad=cm;bad.card_work=&bad;assert(api->open_exe(v,"/roms/ps1/CARDA.EXE",&bad,av,0,0)==PS1_BLOB_ARGUMENT);
    /* Missing existing cards reject before CPU/device mutation or any write. */
    memset(cm.cpu,0xa5,r->cpu);unsigned before_w=writes;
    assert(api->open_exe(v,"/roms/ps1/CARDA.EXE",&cm,av,0,0)==PS1_BLOB_IO);
    filled(cm.cpu,r->cpu,0xa5);filled(cm.card_work,r->card_work,0);
    assert(writes==before_w && api->frame(0,0)==PS1_BLOB_ARGUMENT && !api->close(0));
    for(unsigned pal=0;pal<2;pal++) {
        cm.card_create=3;assert(!api->open_exe(v,"/roms/ps1/CARDA.EXE",&cm,av,pal,pal));
        assert(api->card_dirty()==3 && api->close(0)==PS1_BLOB_DIRTY);
        assert(api->requirements(cm.card_work)==PS1_BLOB_ARGUMENT && api->requirements((void *)v)==PS1_BLOB_ARGUMENT);
        assert(api->card_save(2)==PS1_BLOB_ARGUMENT);
        assert(!api->card_save(0)&&api->card_dirty()==2&&!api->card_save(1)&&!api->card_dirty());
        memcpy(expected,cm.card_work,r->card_work);
        for(unsigned slot=0;slot<2;slot++) {
            uint8_t *p=expected+slot*PS1_BLOB_CARD_BYTES;
            assert(p[0]=='M' && p[1]=='C' && p[127]==('M'^'C'));
        }
        before_w=writes;assert(!api->card_save(0)&&writes==before_w); /* clean: no disk access */
        card_guest(&cm);
        fat_set_writer(v,NULL);assert(api->card_save(0)==PS1_BLOB_IO);
        assert(api->card_dirty()==3 && api->close(0)==PS1_BLOB_DIRTY);fat_set_writer(v,wr);
        fail_write_lo=(uintptr_t)cm.card_work;assert(api->card_save(0)==PS1_BLOB_IO);fail_write_lo=0;
        assert(card_write_faults==pal+1 && partial_sectors==pal+1 && api->card_dirty()==3);
        assert(api->close(0)==PS1_BLOB_DIRTY);
        for(unsigned slot=0;slot<2;slot++) {
            disk_card(v,slot,readback,PS1_BLOB_CARD_BYTES,0);
            assert(!memcmp(expected+slot*PS1_BLOB_CARD_BYTES,readback,PS1_BLOB_CARD_BYTES));
        }
        assert(!api->card_save(0)&&api->card_dirty()==2&&!api->card_save(1)&&!api->card_dirty());
        for(unsigned slot=0;slot<2;slot++) for(unsigned i=0;i<128;i++)
            expected[slot*PS1_BLOB_CARD_BYTES+1023*128+i]=card_pattern(slot,i,0);
        assert(!api->close(0));filled(cm.cpu,r->cpu,0);
        for(unsigned slot=0;slot<2;slot++) {
            disk_card(v,slot,readback,PS1_BLOB_CARD_BYTES,0);
            assert(!memcmp(expected+slot*PS1_BLOB_CARD_BYTES,readback,PS1_BLOB_CARD_BYTES));
        }
        cm.card_create=0;assert(!api->open_exe(v,"/roms/ps1/CARDB.EXE",&cm,av,pal,pal));
        assert(!api->card_dirty()&&!memcmp(expected,cm.card_work,r->card_work));card_guest(&cm);
        assert(api->close(0)==PS1_BLOB_DIRTY&&!api->card_save(0)&&api->card_dirty()==2&&!api->card_save(1));
        assert(!api->close(0));filled(cm.cpu,r->cpu,0);
        for(unsigned slot=0;slot<2;slot++) {
            for(unsigned i=0;i<128;i++)expected[slot*PS1_BLOB_CARD_BYTES+1023*128+i]=card_pattern(slot,i,0x5a);
            disk_card(v,slot,readback,PS1_BLOB_CARD_BYTES,0);
            assert(!memcmp(expected+slot*PS1_BLOB_CARD_BYTES,readback,PS1_BLOB_CARD_BYTES));
        }
        assert(!api->open_cd(v,"/roms/ps1/BOOT.CUE",&cm,av,pal,pal)&&!api->card_dirty());
        before_w=writes;assert(!api->card_save(0)&&!api->card_save(1)&&writes==before_w);
        assert(!api->frame(0,0)&&!api->close(0));
    }
    /* Bad-size card and a failed second-slot body read never format a card or
     * start a partial machine. A disabled bad-size slot does not affect slot 2. */
    disk_card(v,0,expected,128,1);memset(cm.cpu,0xa5,r->cpu);before_w=writes;
    assert(api->open_cd(v,"/roms/ps1/BOOT.CUE",&cm,av,0,0)==PS1_BLOB_CARD_FORMAT);
    filled(cm.cpu,r->cpu,0xa5);assert(writes==before_w&&api->card_dirty()==PS1_BLOB_ARGUMENT);
    cm.card_enabled=2;assert(!api->open_cd(v,"/roms/ps1/BOOT.CUE",&cm,av,0,0));
    assert(!api->card_dirty()&&api->card_save(0)==PS1_BLOB_ARGUMENT&&!api->card_save(1)&&!api->close(0));
    disk_card(v,0,expected,PS1_BLOB_CARD_BYTES,1);cm.card_enabled=3;
    fail_card_lo=(uintptr_t)cm.card_work+PS1_BLOB_CARD_BYTES;before_w=writes;memset(cm.cpu,0xa5,r->cpu);
    assert(api->open_exe(v,"/roms/ps1/CARDA.EXE",&cm,av,0,0)==PS1_BLOB_IO);fail_card_lo=0;
    assert(card_read_faults&&writes==before_w);filled(cm.cpu,r->cpu,0xa5);filled(cm.card_work,r->card_work,0);
    assert(api->frame(0,0)==PS1_BLOB_ARGUMENT&&!api->close(0));
    assert(!api->open_exe(v,"/roms/ps1/CARDA.EXE",&cm,av,0,0));card_guest(&cm);
    before_w=writes;assert(!api->close(1)&&writes==before_w); /* explicit discard does not pretend to save */
    for(unsigned slot=0;slot<2;slot++) {
        disk_card(v,slot,readback,PS1_BLOB_CARD_BYTES,0);
        assert(!memcmp(expected+slot*PS1_BLOB_CARD_BYTES,readback,PS1_BLOB_CARD_BYTES));
    }
#ifndef PS1_BLOB_LINKED
    assert(forwarded_puts&&forwarded_paths); /* exact native blob uses host's real synchronized FAT writer */
#endif
    printf("PS1 overlay two-card MIPS SIO PAL/NTSC create/load/dirty/save/reopen/read-failure/write-retry/discard passed: read_faults=%u write_faults=%u partial_sectors=%u forwarded_puts=%u forwarded_paths=%u\n",card_read_faults,card_write_faults,partial_sectors,forwarded_puts,forwarded_paths);
    free(expected);free(readback);free(raw);
}
static uint32_t word(const void *p)
{ const uint8_t *b=p;return b[0]|(uint32_t)b[1]<<8|(uint32_t)b[2]<<16|(uint32_t)b[3]<<24; }
static uint32_t fixture_crc(const void *p,unsigned n)
{
    uint32_t c=~0u;const uint8_t *b=p;
    for(unsigned i=0;i<n;i++) {c^=b[i];for(unsigned j=0;j<8;j++)c=(c>>1)^((c&1)?0xedb88320u:0);}
    return ~c;
}
static void identity_tests(fat_vol *v,const struct ps1_blob_memory *m,const struct ps1_blob_av *av)
{
    struct ps1_blob_identity id={.size=sizeof(id)},previous,iso;
    memset(&iso,0,sizeof iso);
    assert(api->identity(&id)==PS1_BLOB_ARGUMENT);
    const char *paths[]={"/roms/ps1/FLAT.EXE","/roms/ps1/BOOT.ISO","/roms/ps1/BOOT.CUE"};
    for(unsigned pal=0;pal<2;pal++)for(unsigned kind=0;kind<3;kind++) {
        for(unsigned again=0;again<2;again++) {
            int rc=(kind?api->open_cd:api->open_exe)(v,paths[kind],m,av,pal,pal);assert(!rc);
            id=(struct ps1_blob_identity){.size=sizeof(id)};
            unsigned old_reads=reads,old_writes=writes;struct output_trace old_trace=trace;
            assert(!api->identity(&id)&&id.format==PS1_BLOB_IDENTITY_FORMAT&&id.cd==(kind!=0)&&
                id.region==pal&&id.fractional==pal&&!id.card_enabled);
            assert(reads==old_reads&&writes==old_writes&&!memcmp(&old_trace,&trace,sizeof trace));
            unsigned build=0,media=0;for(unsigned i=0;i<32;i++){build|=id.build[i];media|=id.media[i];}assert(build&&media);
            if(again)assert(!memcmp(&id,&previous,sizeof id));else previous=id;
            assert(api->identity((void *)v)==PS1_BLOB_ARGUMENT&&api->identity(m->cpu)==PS1_BLOB_ARGUMENT);
            struct ps1_blob_identity bad=id;bad.size=0;
            assert(api->identity(&bad)==PS1_BLOB_ARGUMENT&&bad.size==0);
            assert(!api->close(0)&&api->identity(&id)==PS1_BLOB_ARGUMENT&&!memcmp(&id,&previous,sizeof id));
        }
        if(kind==1)iso=id;
        if(kind==2)assert(!memcmp(&iso,&id,sizeof id));
    }
    puts("PS1 actual ABI 8 pointer-free identity: EXE/ISO/CUE, PAL/NTSC, no-I/O query, stable reopen and ISO/CUE equivalence passed");
}
static void snapshot_tests(fat_vol *v,const struct ps1_blob_memory *m,const struct ps1_blob_av *av,
    const struct ps1_blob_requirements *r)
{
    void *rr,*wr,*cr;uint8_t *record=arena(r->snapshot_min,&rr),*work=arena(r->snapshot_work,&wr);
    uint8_t *copy=malloc(r->snapshot_min),*gold=malloc(r->cpu),*before=malloc(r->cpu);assert(copy&&gold&&before);
    uint32_t export_capacity=r->snapshot_min+PS1_STATE_FILE_HEADER;
    uint8_t *exported=malloc(export_capacity);assert(exported);
    struct ps1_blob_memory cm=*m;cm.card_work=arena(r->card_work,&cr);cm.card_work_bytes=r->card_work;
    uint32_t used=0xabcdef01u;
    assert(api->snapshot_restore()==PS1_BLOB_ARGUMENT&&!api->snapshot_drop());
    assert(!api->open_exe(v,"/roms/ps1/FLAT.EXE",m,av,0,0));
    assert(api->snapshot_capture(record,r->snapshot_min,work,r->snapshot_work,&used)==PS1_BLOB_ARGUMENT);
    assert(used==0xabcdef01u&&!api->close(0));
    for(unsigned pal=0;pal<2;pal++)for(unsigned cards=0;cards<2;cards++) {
        cm.card_enabled=cm.card_create=cards ? 3 : 0;
        const struct ps1_blob_memory *mem=cards ? &cm : m;
        const char *path=pal ? "/roms/ps1/MODE2.BIN" : "/roms/ps1/BOOT.CUE";
        assert(!api->open_cd(v,path,mem,av,pal,pal));
        if(cards)assert(!api->card_save(0)&&!api->card_save(1));
        for(unsigned i=0;i<3;i++)assert(!api->frame(0x4018,0x2020));
        assert(word((uint8_t *)m->cpu+0x19000));
        memcpy(before,m->cpu,r->cpu);used=0xabcdef01u;
        assert(api->snapshot_capture(m->cpu,r->snapshot_min,work,r->snapshot_work,&used)==PS1_BLOB_ARGUMENT);
        assert(api->snapshot_capture(record,r->snapshot_min,work+1,r->snapshot_work,&used)==PS1_BLOB_ARGUMENT);
        assert(api->snapshot_capture(record,r->snapshot_min,work,r->snapshot_work,(uint32_t *)work)==PS1_BLOB_ARGUMENT);
        assert(used==0xabcdef01u&&!memcmp(before,m->cpu,r->cpu));
        assert(!api->snapshot_capture(record,r->snapshot_min,work,r->snapshot_work,&used));
        assert(used>1024*1024&&used<=r->snapshot_min);memcpy(copy,record,used);memcpy(before,m->cpu,r->cpu);
        assert(api->snapshot_capture(record,r->snapshot_min,work,r->snapshot_work,&used)==PS1_BLOB_BUSY);
        assert(api->requirements((void *)record)==PS1_BLOB_ARGUMENT&&api->requirements((void *)work)==PS1_BLOB_ARGUMENT);
        assert(api->identity((void *)record)==PS1_BLOB_ARGUMENT&&api->identity((void *)work)==PS1_BLOB_ARGUMENT);
        struct ps1_blob_identity id={.size=sizeof(id)};assert(!api->identity(&id));
        uint32_t exported_bytes=0xabcdef01u;memset(exported,0xa5,export_capacity);
        assert(api->snapshot_export(exported,used,&exported_bytes)==PS1_BLOB_ARGUMENT);
        assert(api->snapshot_export(record,export_capacity,&exported_bytes)==PS1_BLOB_ARGUMENT);
        assert(api->snapshot_export(exported,export_capacity,(void *)exported)==PS1_BLOB_ARGUMENT);
        assert(exported_bytes==0xabcdef01u);filled(exported,export_capacity,0xa5);
        unsigned export_reads=reads,export_writes=writes;struct output_trace export_trace=trace;
        assert(!api->snapshot_export(exported,export_capacity,&exported_bytes));
        assert(exported_bytes==PS1_STATE_FILE_HEADER+used&&
            !memcmp(exported+PS1_STATE_FILE_HEADER,record,used)&&
            !ps1_state_file_check(exported,exported_bytes,&id,used));
        assert(reads==export_reads&&writes==export_writes&&!memcmp(&trace,&export_trace,sizeof trace));
        filled(exported+exported_bytes,export_capacity-exported_bytes,0xa5);
        /* Repair both container CRCs after editing guest RAM: CRC-valid bytes
         * still lack the private capture's SHA-256 capability. */
        unsigned at=word(record+112+16+4),n=word(record+112+16+8);assert(at+n<=used&&n>0x19000);
        record[at+0x19000]^=0x40;put32(record+112+16+12,fixture_crc(record+at,n));
        put32(record+24,0);put32(record+24,fixture_crc(record,256));
        struct output_trace unchanged=trace;unsigned rd_before=reads,wr_before=writes;
        assert(api->snapshot_restore()==PS1_BLOB_CHANGED);
        memset(exported,0xa5,export_capacity);exported_bytes=0xabcdef01u;
        assert(api->snapshot_export(exported,export_capacity,&exported_bytes)==PS1_BLOB_CHANGED);
        assert(exported_bytes==0xabcdef01u);filled(exported,export_capacity,0xa5);
        assert(!memcmp(before,m->cpu,r->cpu)&&!memcmp(&unchanged,&trace,sizeof(trace))&&reads==rd_before&&writes==wr_before);
        memcpy(record,copy,used);
        trace=(struct output_trace){0};
        for(unsigned i=0;i<5;i++)assert(!api->frame(0x4018,0x2020));
        struct output_trace expected=trace;memcpy(gold,m->cpu,r->cpu);
        assert(expected.video_calls&&expected.audio_frames&&expected.video_hash&&expected.audio_hash);
        assert(memcmp(before,gold,0x200000));
        unchanged=trace;rd_before=reads;wr_before=writes;
        assert(!api->snapshot_restore());
        assert(!memcmp(before,m->cpu,r->cpu)&&!memcmp(&unchanged,&trace,sizeof(trace))&&reads==rd_before&&writes==wr_before);
        assert(api->card_dirty()==(cards?3:0));
        trace=(struct output_trace){0};
        for(unsigned i=0;i<5;i++)assert(!api->frame(0x4018,0x2020));
        assert(!memcmp(gold,m->cpu,r->cpu));
        if(memcmp(&expected,&trace,sizeof(trace)))fprintf(stderr,"snapshot AV mismatch PAL=%u cards=%u v=%u/%u a=%u/%u vh=%llu/%llu ah=%llu/%llu\n",pal,cards,expected.video_calls,trace.video_calls,expected.audio_frames,trace.audio_frames,(unsigned long long)expected.video_hash,(unsigned long long)trace.video_hash,(unsigned long long)expected.audio_hash,(unsigned long long)trace.audio_hash);
        assert(!memcmp(&expected,&trace,sizeof(trace)));
        assert(!api->snapshot_drop()&&api->snapshot_restore()==PS1_BLOB_ARGUMENT);
        assert(!api->snapshot_capture(record,r->snapshot_min,work,r->snapshot_work,&used));
        if(cards) {assert(api->close(0)==PS1_BLOB_DIRTY);assert(!api->card_save(0)&&!api->card_save(1));}
        assert(!api->close(0)&&api->snapshot_restore()==PS1_BLOB_ARGUMENT);
        assert(!api->open_cd(v,path,m,av,pal,pal));
        assert(api->snapshot_restore()==PS1_BLOB_ARGUMENT&&!api->close(0));
        printf("PS1 overlay leased snapshot exact RAM/pixel/PCM replay, SHA-256 tamper rejection, no-I/O restore and session/drop/close invalidation passed: PAL=%u cards=%u bytes=%u\n",pal,cards,used);
    }
    free(exported);free(copy);free(gold);free(before);free(rr);free(wr);free(cr);
}
/* An external card edit while the guest is parked, outside core callbacks.
 * Do not apply the callback-reentry assertion to this independent test writer. */
static void replace_media(fat_vol *v,const char *name,unsigned kind)
{
    const struct ps1_blob_exports *saved_api=api;api=NULL;
    char path[256];snprintf(path,sizeof path,"/roms/ps1/%s",name);fat_file f;
    assert(!fat_open(v,path,&f)&&f.size&&f.size<16u*1024u*1024u);
    uint8_t *bytes=malloc(f.size);assert(bytes&&fat_read(&f,0,bytes,f.size)==f.size);
    if(kind==0)bytes[f.size-1]^=1;
    else if(kind==1) {
        char *at=NULL;
        for(uint32_t i=0;i+17u<=f.size;i++)if(!memcmp(bytes+i,"INDEX 01 00:00:0",16)){at=(char *)bytes+i;break;}
        assert(at&&(at[16]=='0'||at[16]=='1'));at[16]=at[16]=='0'?'1':'0';
    }
    assert(!fat_wr_put(v,"/roms/ps1",name,bytes,f.size));free(bytes);api=saved_api;
}
static void import_tests(fat_vol *v,const struct ps1_blob_memory *m,const struct ps1_blob_av *av,
    const struct ps1_blob_requirements *r)
{
    void *rr,*wr,*cr;uint8_t *record=arena(r->snapshot_min,&rr),*work=arena(r->snapshot_work,&wr);
    uint32_t capacity=r->snapshot_min+PS1_STATE_FILE_HEADER;
    uint8_t *image=malloc(capacity),*mutant=malloc(capacity),*copy=malloc(r->snapshot_min);
    uint8_t *before=malloc(r->cpu),*gold=malloc(r->cpu),*cards_image=malloc(r->card_work);
    assert(image&&mutant&&copy&&before&&gold&&cards_image);
    struct ps1_blob_memory cm=*m;cm.card_work=arena(r->card_work,&cr);cm.card_work_bytes=r->card_work;
    for(unsigned pal=0;pal<2;pal++)for(unsigned cards=0;cards<2;cards++) {
        cm.card_enabled=cm.card_create=cards?3:0;
        const struct ps1_blob_memory *mem=cards?&cm:m;
        const char *path=pal?"/roms/ps1/MODE2.BIN":"/roms/ps1/BOOT.CUE";
        struct output_trace cold_trace=trace;
        assert(!api->open_cd(v,path,mem,av,pal,pal));
        assert(!memcmp(&cold_trace,&trace,sizeof trace));
        if(cards)assert(!api->card_save(0)&&!api->card_save(1));
        for(unsigned i=0;i<3;i++)assert(!api->frame(0x4018,0x2020));
        uint32_t used=0,bytes=0;assert(!api->snapshot_capture(record,r->snapshot_min,work,r->snapshot_work,&used));
        assert(!api->snapshot_export(image,capacity,&bytes));memcpy(copy,record,used);
        struct ps1_blob_identity id={.size=sizeof(id)};assert(!api->identity(&id));
        trace=(struct output_trace){0};
        for(unsigned i=0;i<5;i++)assert(!api->frame(0x4018,0x2020));
        struct output_trace expected=trace;memcpy(gold,m->cpu,r->cpu);
        if(cards)memcpy(cards_image,cm.card_work,r->card_work);
        assert(!api->close(0));cm.card_create=0;
        const char *reopened=pal?path:"/roms/ps1/BOOT.ISO";
        cold_trace=trace;
        assert(!api->open_cd(v,reopened,mem,av,pal,pal));
        assert(!memcmp(&cold_trace,&trace,sizeof trace));
        memcpy(before,m->cpu,r->cpu);struct output_trace quiet=trace;
        unsigned old_reads=reads,old_writes=writes;uint32_t imported=0xabcdef01u;
        memset(record,0xa5,r->snapshot_min);
        assert(api->snapshot_import(image,bytes,image,r->snapshot_min,work,r->snapshot_work,&imported)==PS1_BLOB_ARGUMENT);
        assert(api->snapshot_import(image,bytes,record,r->snapshot_min,work+1,r->snapshot_work,&imported)==PS1_BLOB_ARGUMENT);
        assert(api->snapshot_import(image,bytes,record,r->snapshot_min,work,r->snapshot_work,(void *)record)==PS1_BLOB_ARGUMENT);
        image[144]^=1;
        assert(api->snapshot_import(image,bytes,record,r->snapshot_min,work,r->snapshot_work,&imported)==PS1_BLOB_CHANGED);
        image[144]^=1;
        /* Recompute all public hashes/CRCs: malformed typed state or a forged
         * private build/geometry must still reject before guest mutation. */
        for(unsigned bad=0;bad<4;bad++) {
            memcpy(copy,image+PS1_STATE_FILE_HEADER,used);
            if(bad==0)put32(copy+4,9);
            if(bad==1)copy[32]^=1;
            if(bad==2) {
                unsigned at=word(copy+112+8*16+4),n=word(copy+112+8*16+8);
                put32(copy+at+32,word(copy+at+32)+1);
                put32(copy+112+8*16+12,fixture_crc(copy+at,n));
            }
            if(bad==3) {
                unsigned at=word(copy+112+7*16+4),n=word(copy+112+7*16+8);
                memset(copy+at+offsetof(PcsxNativeIoState,revisions),0xff,8);
                put32(copy+112+7*16+12,fixture_crc(copy+at,n));
            }
            put32(copy+24,0);put32(copy+24,fixture_crc(copy,256));
            uint32_t n=0;assert(!ps1_state_file_pack(mutant,capacity,&id,copy,used,&n));
            assert(api->snapshot_import(mutant,n,record,r->snapshot_min,work,r->snapshot_work,&imported)==
                (bad==3?PS1_BLOB_DIRTY:PS1_BLOB_CHANGED));
        }
        assert(imported==0xabcdef01u);filled(record,r->snapshot_min,0xa5);
        assert(reads==old_reads&&writes==old_writes&&!memcmp(before,m->cpu,r->cpu)&&!memcmp(&quiet,&trace,sizeof trace));
        /* File counters cannot manufacture a future live save acknowledgement.
         * Rebase a large nonexhausted counter to the admitted clean live card. */
        memcpy(copy,image+PS1_STATE_FILE_HEADER,used);
        unsigned io_at=word(copy+112+7*16+4),io_bytes=word(copy+112+7*16+8);
        put32(copy+io_at+offsetof(PcsxNativeIoState,revisions),0xfffffffeu);
        put32(copy+io_at+offsetof(PcsxNativeIoState,revisions)+4,0xffffffffu);
        put32(copy+112+7*16+12,fixture_crc(copy+io_at,io_bytes));
        put32(copy+24,0);put32(copy+24,fixture_crc(copy,256));
        uint32_t candidate_bytes=0;assert(!ps1_state_file_pack(mutant,capacity,&id,copy,used,&candidate_bytes));
        int import_rc=api->snapshot_import(mutant,candidate_bytes,record,r->snapshot_min,work,r->snapshot_work,&imported);
        if(import_rc) {
            int original_rc=api->snapshot_import(image,bytes,record,r->snapshot_min,work,r->snapshot_work,&imported);
            fprintf(stderr,"PS1 reopened import rejected: counter-rebased=%d original=%d PAL=%u cards=%u bytes=%u\n",
                import_rc,original_rc,pal,cards,candidate_bytes);
        }
        assert(!import_rc);
        assert(!ps1_state_file_check(mutant,candidate_bytes,&id,used));
        assert(word(record+io_at+offsetof(PcsxNativeIoState,revisions))!=0xfffffffeu);
        assert(imported==used&&memcmp(record+32,image+PS1_STATE_FILE_HEADER+32,64));
        assert(reads==old_reads&&writes==old_writes&&!memcmp(before,m->cpu,r->cpu)&&!memcmp(&quiet,&trace,sizeof trace));
        assert(api->snapshot_import(image,bytes,record,r->snapshot_min,work,r->snapshot_work,&imported)==PS1_BLOB_BUSY);
        assert(!api->snapshot_restore()&&api->card_dirty()==(cards?3:0));
        assert(reads==old_reads&&writes==old_writes&&!memcmp(&quiet,&trace,sizeof trace));
        trace=(struct output_trace){0};for(unsigned i=0;i<5;i++)assert(!api->frame(0x4018,0x2020));
        assert(!memcmp(gold,m->cpu,r->cpu)&&!memcmp(&expected,&trace,sizeof trace));
        assert(!ps1_state_file_check(image,bytes,&id,used)&&!api->snapshot_drop());
        if(cards) {
            old_reads=reads;old_writes=writes;quiet=trace;memcpy(before,m->cpu,r->cpu);
            assert(api->snapshot_import(image,bytes,record,r->snapshot_min,work,r->snapshot_work,&imported)==PS1_BLOB_DIRTY);
            assert(reads==old_reads&&writes==old_writes&&!memcmp(before,m->cpu,r->cpu)&&!memcmp(&quiet,&trace,sizeof trace));
            assert(!api->card_save(0)&&!api->card_save(1)&&!api->close(0));
            cards_image[0x3000]^=1;disk_card(v,0,cards_image,PS1_BLOB_CARD_BYTES,1);
            assert(!api->open_cd(v,reopened,mem,av,pal,pal));memcpy(before,m->cpu,r->cpu);
            quiet=trace;old_reads=reads;old_writes=writes;
            assert(api->snapshot_import(image,bytes,record,r->snapshot_min,work,r->snapshot_work,&imported)==PS1_BLOB_CHANGED);
            assert(!api->card_dirty()&&reads==old_reads&&writes==old_writes&&
                !memcmp(before,m->cpu,r->cpu)&&!memcmp(&quiet,&trace,sizeof trace));
            assert(!api->frame(0,0)&&!api->close(0));
            cards_image[0x3000]^=1;disk_card(v,0,cards_image,PS1_BLOB_CARD_BYTES,1);
        } else assert(!api->close(0));
        assert(!api->open_cd(v,reopened,mem,av,pal^1u,pal));memcpy(before,m->cpu,r->cpu);
        quiet=trace;old_reads=reads;old_writes=writes;
        assert(api->snapshot_import(image,bytes,record,r->snapshot_min,work,r->snapshot_work,&imported)==PS1_BLOB_CHANGED);
        assert(reads==old_reads&&writes==old_writes&&!memcmp(before,m->cpu,r->cpu)&&!memcmp(&quiet,&trace,sizeof trace));
        assert(!api->close(0));
        printf("PS1 actual ABI 8 external import same-content reopen/ISO-CUE rebind, typed/geometry/hash/profile rejection, clean exact cards/revision rebase and no-I-O RAM-pixel-PCM replay passed: PAL=%u cards=%u\n",pal,cards);
    }
    free(rr);free(wr);free(cr);free(image);free(mutant);free(copy);free(before);free(gold);free(cards_image);
}
static void reset_tests(fat_vol *v,const struct ps1_blob_memory *m,const struct ps1_blob_av *av,
    const struct ps1_blob_requirements *r)
{
    void *rr,*wr,*cr;uint8_t *record=arena(r->snapshot_min,&rr),*work=arena(r->snapshot_work,&wr);
    uint8_t *boot=malloc(r->cpu),*gold=malloc(r->cpu),*cards=malloc(r->card_work);assert(boot&&gold&&cards);
    struct ps1_blob_memory cm=*m;cm.card_work=arena(r->card_work,&cr);cm.card_work_bytes=r->card_work;cm.card_enabled=3;
    uint32_t used=0;assert(api->reset()==PS1_BLOB_ARGUMENT);
    for(unsigned pal=0;pal<2;pal++) {
        /* Reset must repeat the original cold program/timing and actual AV,
         * independent of later caller path-buffer edits. */
        const char *paths[]={"/roms/ps1/FLAT.EXE","/roms/ps1/BOOT.CUE","/roms/ps1/MODE2.BIN"};
        for(unsigned mode=0;mode<3;mode++) {
            char selected[64];strcpy(selected,paths[mode]);
            int rc=mode ? api->open_cd(v,selected,m,av,pal,pal) : api->open_exe(v,selected,m,av,pal,pal);
            assert(!rc);memset(selected,'X',sizeof(selected));selected[sizeof(selected)-1]=0;
            memcpy(boot,m->cpu,r->cpu);assert(!word((uint8_t *)m->cpu+0x19000));
            trace=(struct output_trace){0};for(unsigned i=0;i<3;i++)assert(!api->frame(0x4018,0x2020));
            struct output_trace expected=trace;memcpy(gold,m->cpu,r->cpu);
            assert(word((uint8_t *)m->cpu+0x19000)&&expected.video_calls&&expected.audio_frames);
            if(mode)assert(!api->snapshot_capture(record,r->snapshot_min,work,r->snapshot_work,&used));
            for(unsigned repeat=0;repeat<2;repeat++) {
                struct output_trace unchanged=trace;unsigned rd_before=reads,wr_before=writes;
                assert(!api->reset());
                assert(reads>rd_before&&writes==wr_before&&!memcmp(&unchanged,&trace,sizeof(trace)));
                assert(!memcmp(boot,m->cpu,r->cpu)&&!api->card_dirty()&&api->snapshot_restore()==PS1_BLOB_ARGUMENT);
                trace=(struct output_trace){0};for(unsigned i=0;i<3;i++)assert(!api->frame(0x4018,0x2020));
                assert(!memcmp(gold,m->cpu,r->cpu)&&!memcmp(&expected,&trace,sizeof(trace)));
            }
            assert(!api->close(0));
        }
        /* Retained selection now fences the complete source bytes and TOC,
         * independently of FAT placement. Changed media cannot cold-boot a
         * different program under a reset request or keep an old capsule. */
        static const struct {const char *path,*file;unsigned cd,edit;} edits[]={
            {"/roms/ps1/FLAT.EXE","FLAT.EXE",0,0},
            {"/roms/ps1/BOOT.CUE","BOOT.ISO",1,0},
            {"/roms/ps1/BOOT.CUE","BOOT.CUE",1,1}
        };
        for(unsigned i=0;i<sizeof(edits)/sizeof(edits[0]);i++) {
            int rc=edits[i].cd?api->open_cd(v,edits[i].path,m,av,pal,pal):api->open_exe(v,edits[i].path,m,av,pal,pal);
            assert(!rc);for(unsigned frame=0;frame<3;frame++)assert(!api->frame(0,0));
            if(edits[i].cd)assert(!api->snapshot_capture(record,r->snapshot_min,work,r->snapshot_work,&used));
            replace_media(v,edits[i].file,edits[i].edit);
            struct output_trace old_trace=trace;unsigned old_writes=writes;
            assert(api->reset()==PS1_BLOB_CHANGED);filled(m->cpu,r->cpu,0);
            assert(writes==old_writes&&!memcmp(&old_trace,&trace,sizeof trace));
            assert(api->frame(0,0)==PS1_BLOB_ARGUMENT&&api->snapshot_restore()==PS1_BLOB_ARGUMENT&&!api->close(0));
            replace_media(v,edits[i].file,edits[i].edit);
        }
        assert(!api->open_cd(v,"/roms/ps1/BOOT.CUE",m,av,pal,pal));
        replace_media(v,"BOOT.ISO",2); /* same bytes, newly written FAT chain */
        assert(!api->reset()&&!api->frame(0,0)&&!api->close(0));
        printf("PS1 retained reset complete EXE/CD bytes and normalized TOC change rejection plus same-content rebind passed: PAL=%u\n",pal);
        /* Formatting is initial-open-only. Save real guest card changes,
         * reset with the retained create request, and demand exact reload. */
        cm.card_create=3;assert(!api->open_exe(v,"/roms/ps1/CARDA.EXE",&cm,av,pal,pal));
        memcpy(boot,m->cpu,r->cpu);struct output_trace unchanged=trace;unsigned rd_before=reads,wr_before=writes;
        assert(api->reset()==PS1_BLOB_DIRTY&&!memcmp(boot,m->cpu,r->cpu));
        assert(reads==rd_before&&writes==wr_before&&!memcmp(&unchanged,&trace,sizeof(trace)));
        assert(!api->card_save(0)&&!api->card_save(1));card_guest(&cm);memcpy(gold,m->cpu,r->cpu);
        unchanged=trace;rd_before=reads;wr_before=writes;
        assert(api->reset()==PS1_BLOB_DIRTY&&api->card_dirty()==3&&!memcmp(gold,m->cpu,r->cpu));
        assert(reads==rd_before&&writes==wr_before&&!memcmp(&unchanged,&trace,sizeof(trace)));
        assert(!api->card_save(0)&&!api->card_save(1));memcpy(cards,cm.card_work,r->card_work);
        wr_before=writes;assert(!api->reset()&&!api->card_dirty()&&writes==wr_before);
        assert(!memcmp(cards,cm.card_work,r->card_work)&&!memcmp(boot,m->cpu,r->cpu));
        card_guest(&cm);assert(!api->card_save(0)&&!api->card_save(1)&&!api->close(0));
        /* A rejected dirty reset preserves the existing snapshot capability;
         * a successful reset drops it, even with originally created cards. */
        assert(!api->open_cd(v,"/roms/ps1/BOOT.CUE",&cm,av,pal,pal));
        for(unsigned i=0;i<3;i++)assert(!api->frame(0x4018,0x2020));
        assert(!api->snapshot_capture(record,r->snapshot_min,work,r->snapshot_work,&used));
        memcpy(gold,m->cpu,r->cpu);unchanged=trace;rd_before=reads;wr_before=writes;
        assert(api->reset()==PS1_BLOB_DIRTY&&!memcmp(gold,m->cpu,r->cpu));
        assert(reads==rd_before&&writes==wr_before&&!memcmp(&unchanged,&trace,sizeof(trace)));
        assert(!api->snapshot_restore()&&api->card_dirty()==3);
        assert(!api->card_save(0)&&!api->card_save(1)&&!api->reset());
        assert(api->snapshot_restore()==PS1_BLOB_ARGUMENT&&!api->close(0));
        /* Block-device failure after successful teardown must not leave the
         * old program resumable. No automatic save or format is permitted. */
        assert(!api->open_exe(v,"/roms/ps1/FLAT.EXE",m,av,pal,pal)&&!api->frame(0,0));
        unchanged=trace;wr_before=writes;fail_reads=1;assert(api->reset()==PS1_BLOB_IO);fail_reads=0;
        filled(m->cpu,r->cpu,0);assert(writes==wr_before&&!memcmp(&unchanged,&trace,sizeof(trace)));
        assert(api->reset()==PS1_BLOB_ARGUMENT&&api->frame(0,0)==PS1_BLOB_ARGUMENT&&!api->close(0));
        assert(!api->open_cd(v,"/roms/ps1/BOOT.ISO",m,av,pal,pal)&&!api->frame(0,0));
        assert(!api->snapshot_capture(record,r->snapshot_min,work,r->snapshot_work,&used));
        unchanged=trace;wr_before=writes;fail_body=1;boot_ram=(const uint8_t *)m->cpu+0x10000;
        assert(api->reset()==PS1_BLOB_ENGINE);fail_body=0;boot_ram=NULL;
        filled(m->cpu,r->cpu,0);assert(body_faults==pal+1&&writes==wr_before&&!memcmp(&unchanged,&trace,sizeof(trace)));
        assert(api->snapshot_restore()==PS1_BLOB_ARGUMENT&&api->frame(0,0)==PS1_BLOB_ARGUMENT&&!api->close(0));
        assert(!api->open_exe(v,"/roms/ps1/CARDA.EXE",&cm,av,pal,pal));
        assert(!api->card_save(0)&&!api->card_save(1));wr_before=writes;
        fail_card_lo=(uintptr_t)cm.card_work+PS1_BLOB_CARD_BYTES;
        assert(api->reset()==PS1_BLOB_IO);fail_card_lo=0;
        filled(m->cpu,r->cpu,0);filled(cm.card_work,r->card_work,0);
        assert(card_read_faults==pal+1&&writes==wr_before&&api->frame(0,0)==PS1_BLOB_ARGUMENT&&!api->close(0));
        cm.card_create=0;assert(!api->open_exe(v,"/roms/ps1/FLAT.EXE",&cm,av,pal,pal));
        assert(!api->frame(0,0)&&!api->card_dirty()&&!api->close(0));
        printf("PS1 overlay checked cold reset retained EXE/CUE/BIN timing/exact RAM-pixel-PCM, dirty-card refusal/reload, snapshot invalidation and failed-reopen recovery passed: PAL=%u\n",pal);
    }
    assert(reset_read_faults&&body_faults==2&&card_read_faults==2);
    assert(media_beats);
    free(boot);free(gold);free(cards);free(rr);free(wr);free(cr);
}
#ifndef PS1_BLOB_LINKED
volatile int g_genesis_aspect=3,g_genesis_filter=4;
volatile unsigned g_genesis_aspect_x1000=1777;
static unsigned hardware_closes,hardware_fps=59727,hardware_div=1,watchdog_ticks;
void mtk_wdt_restart(void) {worker_reentry();owner_excluded();++watchdog_ticks;}
void ayaneo_genesis_show_frame(const unsigned short *p,unsigned w,unsigned h,unsigned pitch)
{
    worker_reentry();owner_excluded();assert(p && w && h && w<=1024 && h<=512 && pitch==w);
    assert(g_genesis_aspect==1 && !g_genesis_filter && g_genesis_aspect_x1000==1333);
    ++videos;++trace.video_calls;const uint32_t meta[]={w,h};trace.video_hash=fold(trace.video_hash,meta,sizeof(meta));
    trace.video_hash=fold(trace.video_hash,p,w*h*2u);
    for(unsigned i=0;i<w*h;i++)green+=p[i]==0x07e0;
}
void ayaneo_snes_audio_submit(const short *p,unsigned n,unsigned rate)
{assert(rate==44100);audio(NULL,p,n);}
void ayaneo_menu_audio_silence(void) {worker_reentry();owner_excluded();}
void ayaneo_gbc_audio_pause(int on) {worker_reentry();owner_excluded();assert(!on);}
void ayaneo_snes_rsz_restore(void)
{
    worker_reentry();owner_excluded();++hardware_closes;
    assert(g_genesis_aspect==3 && g_genesis_filter==4 && g_genesis_aspect_x1000==1777);
}
unsigned ayaneo_dsi_vfp_for_fps(unsigned fps)
{worker_reentry();owner_excluded();assert(fps==50000 || fps==60000 || fps==49747 || fps==59817);hardware_fps=fps;hardware_div=fps<57692 ? 2 : 1;return 123;}
unsigned ayaneo_dsi_default_vfp(void) {worker_reentry();owner_excluded();hardware_fps=59727;hardware_div=1;return 456;}
void ayaneo_dsi_set_vfp(unsigned vfp) {worker_reentry();owner_excluded();assert(vfp==123 || vfp==456);}
void card_writer_flush(void) {worker_reentry();owner_excluded();assert(ps1_session_frame(0,0)==PS1_BLOB_BUSY);}
int card_writer_pending(void) {worker_reentry();owner_excluded();return writer_pending;}
static int case_begin(const struct ps1_session_request *q)
{
    if(!worker_mode)return ps1_kpa_begin(q);
    struct ps1_launch selected={q->volume,q->path,q->cd,q->region,q->fractional,q->card_enabled,q->card_create};
    return ps1_worker_begin(&selected);
}
#define CASE_ZERO(name) static int case_##name(void) {return worker_mode ? ps1_worker_##name() : ps1_session_##name();}
CASE_ZERO(retained) CASE_ZERO(reset) CASE_ZERO(card_dirty)
CASE_ZERO(snapshot_capture) CASE_ZERO(snapshot_restore) CASE_ZERO(snapshot_drop)
static int case_identity(struct ps1_blob_identity *id)
{return worker_mode?ps1_worker_identity(id):ps1_session_identity(id);}
static int case_snapshot_info(struct ps1_session_snapshot_info *info)
{return worker_mode?ps1_worker_snapshot_info(info):ps1_session_snapshot_info(info);}
static int case_snapshot_export(void)
{return worker_mode?ps1_worker_snapshot_export():ps1_session_snapshot_export();}
static int case_snapshot_save(uint32_t slot)
{return worker_mode?ps1_worker_snapshot_save(slot):ps1_session_snapshot_save(slot);}
static int case_snapshot_suspend(void)
{return worker_mode?ps1_worker_snapshot_suspend():ps1_session_snapshot_suspend();}
static int case_snapshot_load(uint32_t slot)
{return worker_mode?ps1_worker_snapshot_load(slot):ps1_session_snapshot_load(slot);}
static int case_snapshot_resume(void)
{return worker_mode?ps1_worker_snapshot_resume():ps1_session_snapshot_resume();}
/* Independent offline FAT inspection while the production worker is idle.
 * Detach only test reentry probes, never the real common admission/lease. */
static uint32_t check_state_file(fat_vol *v,const struct ps1_blob_identity *id,uint32_t record_bytes,
    const char *directory,const char *name,uint8_t hash[32])
{
    const struct ps1_blob_exports *saved_api=api;int saved_owner=owner_mode,saved_worker=worker_mode;
    api=NULL;owner_mode=worker_mode=0;
    char path[128];int n=snprintf(path,sizeof path,"%s/%s",directory,name);assert(n>0&&(unsigned)n<sizeof path);
    fat_file file;assert(!fat_open(v,path,&file));
    assert(file.size==PS1_STATE_FILE_HEADER+record_bytes);uint8_t *bytes=malloc(file.size);assert(bytes);
    assert(fat_read(&file,0,bytes,file.size)==file.size);
    api=saved_api;owner_mode=saved_owner;worker_mode=saved_worker;
    assert(!ps1_state_file_check(bytes,file.size,id,record_bytes));
    Ps1BlobHash h;ps1_blob_hash_init(&h);ps1_blob_hash_update(&h,bytes,file.size);
    memcpy(hash,ps1_blob_hash_final(&h),32);free(bytes);assert(file.first_clus);return file.first_clus;
}
static uint32_t check_export_file(fat_vol *v,const struct ps1_blob_identity *id,uint32_t record_bytes,uint8_t hash[32])
{return check_state_file(v,id,record_bytes,PS1_STATE_FILE_DIRECTORY,PS1_STATE_FILE_EXPORT_NAME,hash);}
/* Test-only cleanup keeps the existing 16 MiB FAT16 fixture and all timeouts.
 * Production never removes manual, suspend or recovery files automatically. */
static void remove_state_file(fat_vol *v,const char *directory,const char *name)
{
    const struct ps1_blob_exports *saved_api=api;int saved_owner=owner_mode,saved_worker=worker_mode;
    api=NULL;owner_mode=worker_mode=0;
    char path[128];int n=snprintf(path,sizeof path,"%s/%s",directory,name);assert(n>0&&(unsigned)n<sizeof path);
    fat_file file;assert(!fat_open(v,path,&file));
    assert(!fat_wr_delete(v,directory,name,file.first_clus));
    api=saved_api;owner_mode=saved_owner;worker_mode=saved_worker;
}
static void expected_state_directory(const struct ps1_blob_identity *id,char directory[96])
{
    int n=snprintf(directory,96,"%s",PS1_STATE_FILE_DIRECTORY);assert(n>0);
    /* Numeric groups independently check the production bytewise encoder. */
    for(unsigned i=0;i<32;i+=4) {
        uint32_t group=(uint32_t)id->media[i]<<24 | (uint32_t)id->media[i+1]<<16 |
            (uint32_t)id->media[i+2]<<8 | id->media[i+3];
        int used=snprintf(directory+n,96u-(unsigned)n,"/%08X",(unsigned)group);
        assert(used==9);n+=used;
    }
    int used=snprintf(directory+n,96u-(unsigned)n,"/P%u%u%u%u",
        id->cd,id->region,id->fractional,id->card_enabled);assert(used==6&&n+used==88);
}
static int case_frame(uint16_t a,uint16_t b) {return worker_mode ? ps1_worker_frame(a,b) : ps1_session_frame(a,b);}
static int case_end(uint32_t discard) {return worker_mode ? ps1_worker_end(discard) : ps1_session_end(discard);}
static int case_card_save(uint32_t slot) {return worker_mode ? ps1_worker_card_save(slot) : ps1_session_card_save(slot);}
static void owner_released(void)
{
    assert(!case_retained());
    if(worker_mode)assert(g_genesis_aspect==3 && g_genesis_filter==4 && g_genesis_aspect_x1000==1777 && hardware_fps==59727 && hardware_div==1);
    for(int id=EMU_CORE_GBA;id<EMU_CORE_COUNT;id++) {
        assert(emu_core_acquire((enum emu_core_id)id));emu_core_release((enum emu_core_id)id);
    }
}
static void owner_load_tests(fat_vol *v,void *reserved)
{
    /* Preserve all old owner/worker assertions before this independent stage.
     * Remove only the test's recovery archive to retain the 16 MiB fixture. */
    remove_state_file(v,PS1_STATE_FILE_DIRECTORY,PS1_STATE_FILE_EXPORT_NAME);
    struct ps1_session_request q={.volume=v,.path="/roms/ps1/BOOT.CUE",.cd=1,
        .host={sizeof(q.host),NULL,fatal,log_out,host_put,host_mkpath},
        .av={sizeof(q.av),NULL,video,audio}};
    uint8_t *gold=malloc(0x200000),*before=malloc(0x200000);assert(gold&&before);
    assert(!case_begin(&q));
    for(unsigned i=0;i<3;i++)assert(!case_frame(0x4018,0x2020));
    assert(!case_snapshot_capture()&&!case_snapshot_save(0)&&!case_snapshot_suspend());
    struct ps1_blob_identity id={.size=sizeof(id)};assert(!case_identity(&id));
    char directory[96];expected_state_directory(&id,directory);
    unsigned old_reads=reads,old_writes=writes;
    assert(case_snapshot_load(0)==PS1_BLOB_BUSY&&case_snapshot_resume()==PS1_BLOB_BUSY);
    assert(reads==old_reads&&writes==old_writes);
    trace=(struct output_trace){0};
    for(unsigned i=0;i<5;i++)assert(!case_frame(0x4018,0x2020));
    struct output_trace expected=trace;memcpy(gold,reserved,0x200000);
    assert(!case_reset());memcpy(before,reserved,0x200000);struct output_trace quiet=trace;
    old_reads=reads;old_writes=writes;
    assert(case_snapshot_load(10)==PS1_BLOB_ARGUMENT&&case_snapshot_load(UINT32_MAX)==PS1_BLOB_ARGUMENT);
    assert(reads==old_reads&&writes==old_writes);
    fail_reads=1;assert(case_snapshot_resume()==PS1_BLOB_IO);fail_reads=0;
    assert(case_snapshot_load(9)==PS1_BLOB_IO);
    /* An undersized manual file must reject while the separate suspend file
     * stays usable. Offline fixture write detaches only reentry probes. */
    int saved_owner=owner_mode,saved_worker=worker_mode;const struct ps1_blob_exports *saved_api=api;
    api=NULL;owner_mode=worker_mode=0;
    uint8_t short_file[16]={0};assert(!fat_wr_put(v,directory,"SLOT0.PS1",short_file,sizeof short_file));
    api=saved_api;owner_mode=saved_owner;worker_mode=saved_worker;
    old_writes=writes;
    assert(case_snapshot_load(0)==PS1_BLOB_CHANGED);
    assert(writes==old_writes&&case_retained()&&!case_card_dirty()&&
        !memcmp(before,reserved,0x200000)&&!memcmp(&quiet,&trace,sizeof trace));
    assert(!case_snapshot_resume()&&writes==old_writes&&!case_card_dirty());
    assert(!memcmp(&quiet,&trace,sizeof trace));
    trace=(struct output_trace){0};
    for(unsigned i=0;i<5;i++)assert(!case_frame(0x4018,0x2020));
    assert(!memcmp(gold,reserved,0x200000)&&!memcmp(&expected,&trace,sizeof trace));
    assert(!case_snapshot_drop()&&!case_snapshot_capture()&&!case_snapshot_save(0));
    memcpy(gold,reserved,0x200000);
    assert(!case_reset());quiet=trace;old_writes=writes;
    assert(!case_snapshot_load(0)&&writes==old_writes&&!memcmp(gold,reserved,0x200000)&&!memcmp(&quiet,&trace,sizeof trace));
    assert(!case_snapshot_drop()&&!case_end(0));owner_released();
    printf("PS1 actual KPA %s SD manual/suspend load after reset, read/missing/size failure retention and exact RAM-pixel-PCM replay passed\n",worker_mode?"worker":"owner");
    free(gold);free(before);
}
static void owner_tests(fat_vol *v)
{
    const uint32_t capacity=256u*1024u*1024u;
    void *reserved=mmap((void *)(uintptr_t)0x70000000u,capacity,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    assert(reserved==(void *)(uintptr_t)0x70000000u);owner_arena=reserved;
    uint8_t *canary=(uint8_t *)reserved+capacity-1;*canary=0x71;
    struct ps1_session_request q={.volume=v,.path="/roms/ps1/FLAT.EXE",
        .host={sizeof(q.host),NULL,fatal,log_out,host_put,host_mkpath},
        .av={sizeof(q.av),NULL,video,audio}};
    unsigned before_reads=reads,before_writes=writes;
    for(int id=EMU_CORE_GBA;id<EMU_CORE_COUNT;id++) {
        assert(emu_core_acquire((enum emu_core_id)id));assert(case_begin(&q)==PS1_BLOB_BUSY);
        emu_core_release((enum emu_core_id)id);
    }
    assert(!owner_reservations && reads==before_reads && writes==before_writes);
    owner_unavailable=1;assert(case_begin(&q)==PS1_BLOB_BUSY);owner_unavailable=0;owner_released();
    uint8_t *slot=(void *)(uintptr_t)PS1_BLOB_VMA;slot[31]=0xa6;
    const uintptr_t forbidden[]={PS1_BLOB_VMA,0x50000000u,0xbe000000u};
    for(unsigned i=0;i<sizeof(forbidden)/sizeof(forbidden[0]);i++) {
        owner_arena=(void *)forbidden[i];assert(case_begin(&q)==PS1_BLOB_ARGUMENT);owner_released();
        assert(slot[31]==0xa6 && reads==before_reads && writes==before_writes);
    }
    owner_arena=reserved;
    if(!worker_mode) {
        q.av.context=reserved;
        assert(case_begin(&q)==PS1_BLOB_ARGUMENT && slot[31]==0xa6 && reads==before_reads);
        q.av.context=NULL;owner_released();
    } else {
        writer_pending=1;
        assert(case_begin(&q)==PS1_BLOB_IO && slot[31]==0xa6 && reads==before_reads);
        writer_pending=0;owner_released();
    }
    fail_reads=1;assert(case_begin(&q)>0);fail_reads=0;owner_released();
    q.path="/roms/ps1/BOOT.ISO";q.cd=1;fail_body=1;boot_ram=(uint8_t *)reserved+0x10000;
    assert(case_begin(&q)==PS1_BLOB_ENGINE && body_faults==1);fail_body=0;boot_ram=NULL;owner_released();
    filled(reserved,0x200000,0);
    uint8_t *gold=malloc(0x200000);assert(gold);
    for(unsigned pal=0;pal<2;pal++) {
        q.path="/roms/ps1/FLAT.EXE";q.cd=0;q.region=q.fractional=pal;
        assert(!case_begin(&q));owner_excluded();
        struct ps1_blob_identity id={.size=sizeof(id)};
        unsigned query_reads=reads,query_writes=writes;
        assert(!case_identity(&id)&&id.cd==q.cd&&id.region==q.region&&id.fractional==q.fractional&&id.card_enabled==q.card_enabled);
        assert(reads==query_reads&&writes==query_writes);
        assert(case_identity(reserved)==PS1_BLOB_ARGUMENT&&case_identity((void *)v)==PS1_BLOB_ARGUMENT);
        for(unsigned i=0;i<3;i++)assert(!case_frame(0x4018,0x2020));
        if(worker_mode) {
            assert(hardware_fps==ps1_video_fps_milli(pal,pal));
            assert(hardware_div==(pal ? 2u : 1u));
            unsigned counter=word((uint8_t *)reserved+0x19000),sound=samples;
            assert(!ps1_worker_pause(1) && ps1_worker_frame(0,0)==PS1_BLOB_BUSY && !ps1_worker_present());
            assert(counter==word((uint8_t *)reserved+0x19000) && samples==sound && !ps1_worker_pause(0));
        }
        assert(!case_reset() && !case_frame(0,0));
        assert(!case_end(0));owner_released();filled(reserved,0x200000,0);
        q.path=pal ? "/roms/ps1/MODE2.BIN" : "/roms/ps1/BOOT.CUE";q.cd=1;
        q.card_enabled=q.card_create=3;
        assert(!case_begin(&q) && case_card_dirty()==3);owner_excluded();
        id=(struct ps1_blob_identity){.size=sizeof(id)};query_reads=reads;query_writes=writes;
        assert(!case_identity(&id)&&id.cd==q.cd&&id.region==q.region&&
            id.fractional==q.fractional&&id.card_enabled==q.card_enabled&&id.card_enabled==3);
        assert(reads==query_reads&&writes==query_writes);
        assert(case_end(0)==PS1_BLOB_DIRTY && case_retained());
        for(unsigned i=0;i<3;i++)assert(!case_frame(0x4018,0x2020));
        assert(!case_snapshot_capture() && case_reset()==PS1_BLOB_DIRTY);
        struct ps1_session_snapshot_info info={.size=sizeof(info)};
        query_reads=reads;query_writes=writes;
        assert(!case_snapshot_info(&info)&&info.format==PS1_SESSION_SNAPSHOT_INFO_FORMAT&&
            info.bytes>1024u*1024u&&info.bytes<info.capacity&&!memcmp(&info.identity,&id,sizeof id));
        assert(reads==query_reads&&writes==query_writes);
        assert(case_snapshot_info(reserved)==PS1_BLOB_ARGUMENT&&case_snapshot_info((void *)v)==PS1_BLOB_ARGUMENT);
        struct ps1_session_snapshot_info captured_info=info;
        printf("PS1 actual KPA %s captured extent/info no-I-O and alias checks passed: PAL=%u bytes=%u capacity=%u\n",worker_mode?"worker":"owner",pal,info.bytes,info.capacity);
        uint8_t exported_hash[32],retry_hash[32];struct output_trace export_trace=trace;
        assert(!case_snapshot_export()&&case_card_dirty()==3);
        check_export_file(v,&id,info.bytes,exported_hash);
        fail_export_write=1;unsigned old_export_faults=export_write_faults;
        assert(case_snapshot_export()==PS1_BLOB_IO&&export_write_faults==old_export_faults+1);fail_export_write=0;
        check_export_file(v,&id,info.bytes,retry_hash);assert(!memcmp(exported_hash,retry_hash,32));
        assert(!case_snapshot_export()&&case_card_dirty()==3&&case_retained());
        check_export_file(v,&id,info.bytes,retry_hash);
        assert(!memcmp(exported_hash,retry_hash,32)&&!memcmp(&trace,&export_trace,sizeof trace));
        assert(!case_snapshot_info(&info)&&!memcmp(&info,&captured_info,sizeof info));
        printf("PS1 actual KPA %s framed SD export/partial-write old-file preservation/retry/capture and dirty-card retention passed: PAL=%u bytes=%u\n",worker_mode?"worker":"owner",pal,PS1_STATE_FILE_HEADER+info.bytes);
        if(!pal) {
            query_reads=reads;query_writes=writes;
            assert(case_snapshot_save(10)==PS1_BLOB_ARGUMENT && case_snapshot_save(UINT32_MAX)==PS1_BLOB_ARGUMENT);
            assert(reads==query_reads&&writes==query_writes);
            char directory[96];expected_state_directory(&id,directory);
            assert(!case_snapshot_save(0));
            uint32_t manual_cluster=check_state_file(v,&id,info.bytes,directory,"SLOT0.PS1",retry_hash);
            assert(!memcmp(exported_hash,retry_hash,32));
            assert(check_export_file(v,&id,info.bytes,retry_hash)!=manual_cluster);
            assert(!memcmp(exported_hash,retry_hash,32));
            remove_state_file(v,PS1_STATE_FILE_DIRECTORY,PS1_STATE_FILE_EXPORT_NAME);
            fail_export_write=1;old_export_faults=export_write_faults;
            assert(case_snapshot_save(0)==PS1_BLOB_IO&&export_write_faults==old_export_faults+1);fail_export_write=0;
            check_state_file(v,&id,info.bytes,directory,"SLOT0.PS1",retry_hash);
            assert(!memcmp(exported_hash,retry_hash,32)&&!case_snapshot_save(0));
            assert(!case_snapshot_save(9));
            uint32_t other_cluster=check_state_file(v,&id,info.bytes,directory,"SLOT9.PS1",retry_hash);
            assert(!memcmp(exported_hash,retry_hash,32));
            manual_cluster=check_state_file(v,&id,info.bytes,directory,"SLOT0.PS1",retry_hash);
            assert(manual_cluster!=other_cluster);
            assert(!memcmp(exported_hash,retry_hash,32));remove_state_file(v,directory,"SLOT9.PS1");
            assert(!case_snapshot_suspend());
            other_cluster=check_state_file(v,&id,info.bytes,directory,"SUSPEND.PS1",retry_hash);
            assert(!memcmp(exported_hash,retry_hash,32));
            assert(check_state_file(v,&id,info.bytes,directory,"SLOT0.PS1",retry_hash)!=other_cluster);
            assert(!memcmp(exported_hash,retry_hash,32));
            remove_state_file(v,directory,"SUSPEND.PS1");remove_state_file(v,directory,"SLOT0.PS1");
            assert(!case_snapshot_export()&&case_card_dirty()==3&&case_retained());
            check_export_file(v,&id,info.bytes,retry_hash);
            assert(!memcmp(exported_hash,retry_hash,32)&&!memcmp(&trace,&export_trace,sizeof trace));
            assert(!case_snapshot_info(&info)&&!memcmp(&info,&captured_info,sizeof info));
            printf("PS1 actual KPA %s media/profile manual slots 0/9, separate suspend/recovery, invalid-slot no-I-O and partial-write preservation/retry passed\n",worker_mode?"worker":"owner");
        }
        assert(!case_snapshot_restore() && case_card_dirty()==3);
        assert(!case_card_save(0) && !case_card_save(1) && !case_reset());
        assert(case_snapshot_restore()==PS1_BLOB_ARGUMENT && !case_card_dirty());
        assert(case_snapshot_info(&info)==PS1_BLOB_ARGUMENT&&!memcmp(&info,&captured_info,sizeof info));
        for(unsigned i=0;i<3;i++)assert(!case_frame(0x4018,0x2020));
        assert(!case_snapshot_capture());trace=(struct output_trace){0};
        for(unsigned i=0;i<5;i++)assert(!case_frame(0x4018,0x2020));
        struct output_trace expected=trace;memcpy(gold,reserved,0x200000);
        assert(expected.video_calls && expected.audio_frames && expected.video_hash && expected.audio_hash);
        before_reads=reads;before_writes=writes;assert(!case_snapshot_restore());
        assert(reads==before_reads && writes==before_writes && case_card_dirty()==3);
        trace=(struct output_trace){0};
        for(unsigned i=0;i<5;i++)assert(!case_frame(0x4018,0x2020));
        assert(!memcmp(&expected,&trace,sizeof(trace)) && !memcmp(gold,reserved,0x200000));
        assert(!case_snapshot_drop() && case_end(0)==PS1_BLOB_DIRTY);owner_excluded();
        assert(!case_card_save(0) && !case_card_save(1) && !case_end(0));
        owner_released();filled(reserved,0x200000,0);assert(*canary==0x71);
        q.card_enabled=q.card_create=0;
        if(worker_mode)assert(watchdog_ticks);
        printf("PS1 actual flat KPA %s EXE/CD/reset/cards/dirty-retention/snapshot RAM-pixel-PCM replay/no-I-O restore passed: PAL=%u reservations=%u\n",worker_mode?"worker":"owner",pal,owner_reservations);
    }
    assert(videos && samples && green && nonzero && *canary==0x71);
    if(worker_mode)assert(ps1_test_thread_starts==1 && ps1_test_thread_attempts==1 && hardware_closes==4);
    else assert(forwarded_puts && forwarded_paths);
    owner_load_tests(v,reserved);
    assert(*canary==0x71);
    if(worker_mode)assert(ps1_test_thread_starts==1&&ps1_test_thread_attempts==1);
    free(gold);assert(!munmap(reserved,capacity));
}
#endif
int main(int argc,char **argv)
{
#ifdef PS1_BLOB_LINKED
    const int base_argc=2;
#else
    const int base_argc=3;
#endif
    assert(argc==base_argc||argc==base_argc+1);
    int snapshot_only=argc>base_argc&&!strcmp(argv[base_argc],"snapshot");
    int reset_only=argc>base_argc&&!strcmp(argv[base_argc],"reset");
    int import_only=argc>base_argc&&!strcmp(argv[base_argc],"import");
#ifndef PS1_BLOB_LINKED
    int owner_only=argc>base_argc&&!strcmp(argv[base_argc],"owner");
    int worker_only=argc>base_argc&&!strcmp(argv[base_argc],"worker");
    assert(argc==base_argc||snapshot_only||reset_only||import_only||owner_only||worker_only);
#else
    assert(argc==base_argc||snapshot_only||reset_only||import_only);
#endif
    FILE *disk=fopen(argv[1],"r+b");assert(disk);fat_vol v;assert(!fat_mount(&v,rd,disk));fat_set_writer(&v,wr);
    fixture(&v);
#ifdef PS1_BLOB_LINKED
    api=ps1_blob_entry();
#else
    /* Preserve the packager's actual name, not a harness-specific alias. */
    const char *delivered_name=strrchr(argv[2],'/');delivered_name=delivered_name?delivered_name+1:argv[2];
    assert(*delivered_name && strlen(delivered_name)<=240);
    FILE *f=fopen(argv[2],"rb");assert(f);assert(!fseek(f,0,SEEK_END));long bytes=ftell(f);assert(bytes>20);rewind(f);
    void *blob=malloc((size_t)bytes);assert(blob&&fread(blob,1,(size_t)bytes,f)==(size_t)bytes);assert(!fclose(f));
    assert(!fat_wr_mkpath(&v,"/cores"));
    /* Retain ABI 4 rejection; ABIs 5/6/7 lack the full identity/export/import table. */
    for(unsigned old=4;old<=7;old++) {
        put32((uint8_t *)blob+4,old);
        assert(!fat_wr_put(&v,"/cores",delivered_name,blob,(uint32_t)bytes));
        assert(ps1_core_check(&v)==CORE_FILE_HEADER);
    }
    put32((uint8_t *)blob+4,PS1_BLOB_VERSION);
    assert(!fat_wr_put(&v,"/cores",delivered_name,blob,(uint32_t)bytes));free(blob);
    assert(ps1_core_check(NULL)==CORE_FILE_NO_CARD);
    void *slot=mmap((void *)(uintptr_t)PS1_BLOB_VMA,PS1_BLOB_SLOT_BYTES,PROT_READ|PROT_WRITE|PROT_EXEC,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    assert(slot==(void *)(uintptr_t)PS1_BLOB_VMA);
    if(owner_only || worker_only) {owner_mode=1;worker_mode=worker_only;owner_tests(&v);assert(!fclose(disk));return 0;}
    int error=-1;
    api=ps1_core_load(&v,&error);assert(api&&error==0);
#endif
    assert(api->magic==PS1_BLOB_MAGIC&&api->version==PS1_BLOB_VERSION&&api->size==sizeof(*api)&&api->open_cd);
    struct ps1_blob_requirements r={.size=sizeof(r)};assert(!api->requirements(&r));
    void *heap_raw,*raw[4];void *heap=arena(2*1024*1024,&heap_raw);
    const struct ps1_blob_host host={sizeof(host),NULL,fatal,log_out,host_put,host_mkpath};
    assert(api->init((uint8_t *)heap+1,2*1024*1024,&host)==PS1_BLOB_ARGUMENT);
    assert(!api->init(heap,2*1024*1024,&host)&&api->init(heap,2*1024*1024,&host)==PS1_BLOB_BUSY);
    assert(api->requirements(heap)==PS1_BLOB_ARGUMENT);
    struct ps1_blob_memory m={.size=sizeof(m),.cpu_bytes=r.cpu,.spu_bytes=r.spu,.gpu_bytes=r.gpu,.font_bytes=r.font};
    m.cpu=arena(r.cpu,&raw[0]);m.spu=arena(r.spu,&raw[1]);m.gpu=arena(r.gpu,&raw[2]);m.font=arena(r.font,&raw[3]);
    const struct ps1_blob_av av={sizeof(av),NULL,video,audio};
    if(snapshot_only||reset_only||import_only) {
        if(snapshot_only)snapshot_tests(&v,&m,&av,&r);
        else if(import_only)import_tests(&v,&m,&av,&r);
        else reset_tests(&v,&m,&av,&r);
        for(unsigned i=0;i<4;i++) {free(raw[i]);}
        free(heap_raw);assert(!fclose(disk));return 0;
    }
    identity_tests(&v,&m,&av);
    assert(api->frame(0,0)==PS1_BLOB_ARGUMENT);
    struct ps1_blob_memory bad=m;bad.gpu=m.cpu;
    assert(api->open_exe(&v,"/roms/ps1/FLAT.EXE",&bad,&av,0,0)==PS1_BLOB_ARGUMENT);
    assert(api->open_exe(&v,"/roms/ps1/missing.exe",&m,&av,0,0)==PS1_BLOB_ARGUMENT);
    assert(api->open_exe(&v,"/roms/ps1/BAD.EXE",&m,&av,0,0)==PS1_BLOB_ENGINE);
    assert(api->open_cd(&v,"/roms/ps1/BOOT.ISO",&bad,&av,0,0)==PS1_BLOB_ARGUMENT);
    assert(api->open_cd(&v,"/roms/ps1/BOOT.ISO",&m,&av,2,0)==PS1_BLOB_ARGUMENT);
    assert(api->open_cd(&v,"/roms/ps1/missing.iso",&m,&av,0,0)==PS1_BLOB_ARGUMENT);
    unsigned frozen_writes=writes;
    for(unsigned pal=0;pal<2;pal++) {
        assert(!api->open_exe(&v,"/roms/ps1/FLAT.EXE",&m,&av,pal,pal));
        assert(api->open_exe(&v,"/roms/ps1/FLAT.EXE",&m,&av,pal,pal)==PS1_BLOB_BUSY);
        for(unsigned i=0;i<3;i++)assert(!api->frame(0x4018,0x2020));
        assert(!api->close(0)&&!api->close(0)&&api->frame(0,0)==PS1_BLOB_ARGUMENT);
        for(unsigned i=0;i<r.cpu;i++)assert(!((uint8_t *)m.cpu)[i]);
    }
    assert(videos>=6&&samples&&nonzero&&green&&writes==frozen_writes);
    printf("PS1 overlay HLE/EXE PAL/NTSC pixel/PCM/reentry/close/reopen passed: video=%u samples=%u nonzero=%u green=%u reads=%u\n",videos,samples,nonzero,green,reads);
    const char *selected[]={"BOOT.ISO","BOOT.CUE","MODE1.CUE","MODE2.BIN"};
    for(unsigned pal=0;pal<2;pal++) {
        assert(api->open_cd(&v,"/roms/ps1/BAD.ISO",&m,&av,pal,pal)==PS1_BLOB_ENGINE);
        assert(api->open_cd(&v,"/roms/ps1/MISSING.CUE",&m,&av,pal,pal)==PS1_BLOB_ENGINE);
        fail_body=1;boot_ram=(const uint8_t *)m.cpu+0x10000;
        assert(api->open_cd(&v,"/roms/ps1/BOOT.ISO",&m,&av,pal,pal)==PS1_BLOB_ENGINE);
        fail_body=0;boot_ram=NULL;
        assert(body_faults==pal+1 && api->frame(0,0)==PS1_BLOB_ARGUMENT && !api->close(0));
        for(unsigned i=0;i<r.cpu;i++)assert(!((uint8_t *)m.cpu)[i]);
        for(unsigned s=0;s<sizeof(selected)/sizeof(selected[0]);s++) {
            char path[64];assert(snprintf(path,sizeof(path),"/roms/ps1/%s",selected[s])>0);
            unsigned before_v=videos,before_s=samples,before_n=nonzero,before_g=green;
            assert(!api->open_cd(&v,path,&m,&av,pal,pal));
            assert(api->open_cd(&v,path,&m,&av,pal,pal)==PS1_BLOB_BUSY);
            assert(api->open_exe(&v,"/roms/ps1/FLAT.EXE",&m,&av,pal,pal)==PS1_BLOB_BUSY);
            for(unsigned i=0;i<3;i++)assert(!api->frame(0x4018,0x2020));
            assert(videos>before_v && samples>before_s && nonzero>before_n && green>before_g);
            assert(!api->close(0)&&!api->close(0)&&api->frame(0,0)==PS1_BLOB_ARGUMENT);
            for(unsigned i=0;i<r.cpu;i++)assert(!((uint8_t *)m.cpu)[i]);
        }
    }
    assert(writes==frozen_writes);
    printf("PS1 overlay selected ISO/cooked-CUE/raw1-CUE/raw2 PAL/NTSC ROM boot/frame/PCM/partial-read cold cleanup passed: boots=8 faults=%u video=%u samples=%u nonzero=%u green=%u reads=%u\n",body_faults,videos,samples,nonzero,green,reads);
    card_tests(&v,&m,&av,&r,heap);
    for(unsigned i=0;i<4;i++) { free(raw[i]); }
    free(heap_raw);assert(!fclose(disk));
    return 0;
}
