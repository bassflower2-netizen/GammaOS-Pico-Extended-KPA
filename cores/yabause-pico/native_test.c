/* SPDX-License-Identifier: GPL-2.0-or-later; original SH-2 fixture, no BIOS/ROM. */
#define _POSIX_C_SOURCE 200112L
#include "engine.h"
#include "yabause.h"
#include "smpc.h"
#include "cs2.h"
#include "error.h"
#include "osdcore.h"
#include "scsp_tables.h"
#include <math.h>
#include "vdp2.h"
#include "peripheral.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned videos,audios,reentry;
static unsigned diagnostic_trigger,diagnostic_calls,inside_video;
static char diagnostic_source[512];
static struct saturn_diagnostic diagnostic_copy;
static void show(void *ctx,const uint16_t *p,unsigned w,unsigned h,size_t pitch)
{
    assert(saturn_stack_seed(UINT32_C(0x1234))==-1&&saturn_stack_ready());
    assert(ctx==&videos&&p&&w>=320&&h>=224&&pitch==(size_t)w*2u);++videos;
    assert(saturn_engine_frame()==SATURN_BUSY&&saturn_engine_end()==SATURN_BUSY);++reentry;
    if(diagnostic_trigger) {
        diagnostic_trigger=0;inside_video=1;unsigned calls=diagnostic_calls;
        YabSetError(YAB_ERR_OTHER,diagnostic_source);
        memset(diagnostic_source,'z',sizeof diagnostic_source);
        YabSetError(YAB_ERR_MEMORYALLOC,NULL);YabSetError(YAB_ERR_OTHER,"later error");
        assert(diagnostic_calls==calls);inside_video=0;
    }
}
static size_t sound(void *ctx,const int16_t *p,size_t n)
{assert(ctx==&videos&&p&&n&&n<=4096);audios+=(unsigned)n;return n;}
static void calendar_tests(void)
{
    static const struct {uint64_t seconds;uint8_t bytes[7];} cases[]={
        {0,{0x19,0x70,0x41,0x01,0,0,0}},
        {951868799,{0x20,0x00,0x22,0x29,0x23,0x59,0x59}},
        {951868800,{0x20,0x00,0x33,0x01,0,0,0}},
        {4107542399ULL,{0x21,0x00,0x02,0x28,0x23,0x59,0x59}},
        {4107542400ULL,{0x21,0x00,0x13,0x01,0,0,0}},
        {253402300799ULL,{0x99,0x99,0x5c,0x31,0x23,0x59,0x59}}
    };
    uint8_t out[7],expected[7];
    for(unsigned i=0;i<sizeof cases/sizeof(*cases);i++) {
        assert(!saturn_rtc_encode(cases[i].seconds,out));assert(!memcmp(out,cases[i].bytes,7));
    }
    memset(out,0xa5,7);assert(saturn_rtc_encode(SATURN_RTC_MAX+1,out)==-1);
    for(unsigned i=0;i<7;i++)assert(out[i]==0xa5);
    assert(saturn_rtc_encode(0,0)==-1);
    for(unsigned pal=0;pal<2;pal++) {
        saturn_rtc_begin(951868799);
        unsigned frames=pal?50:60;
        for(unsigned i=1;i<frames;i++)saturn_rtc_frame(pal);
        SaturnOwnedRtc(out);assert(!memcmp(out,cases[1].bytes,7));
        saturn_rtc_frame(pal);SaturnOwnedRtc(out);assert(!memcmp(out,cases[2].bytes,7));
    }
    saturn_rtc_begin(0);
    for(unsigned i=0;i<60000;i++)saturn_rtc_frame(0);
    assert(!saturn_rtc_encode(1001,expected));SaturnOwnedRtc(out);assert(!memcmp(out,expected,7));
    /* Changing video format retains the common fractional second. */
    saturn_rtc_begin(0);for(unsigned i=0;i<30;i++)saturn_rtc_frame(0);
    for(unsigned i=0;i<25;i++)saturn_rtc_frame(1);
    assert(!saturn_rtc_encode(1,expected));SaturnOwnedRtc(out);assert(!memcmp(out,expected,7));
    saturn_rtc_begin(SATURN_RTC_MAX);for(unsigned i=0;i<120;i++)saturn_rtc_frame(0);
    SaturnOwnedRtc(out);assert(!memcmp(out,cases[5].bytes,7));
    saturn_rtc_release();SaturnOwnedRtc(out);assert(!memcmp(out,cases[0].bytes,7));
    puts("Saturn owned UTC calendar leap/century/9999 bounds, PAL50/NTSC60000-1001 cadence, format switch and release passed");
}
static void rtc_status(uint64_t expected_seconds)
{
    uint8_t expected[7];assert(!saturn_rtc_encode(expected_seconds,expected));
    SmpcWriteByte(MSH2,0x01,1);SmpcWriteByte(MSH2,0x03,0);
    SmpcWriteByte(MSH2,0x1f,0x10);SmpcExec(100000);
    assert(SmpcRegs->OREG[31]==0x10);
    assert(!memcmp(&SmpcRegs->OREG[1],expected,7));
}
struct tick_source {uint64_t value;unsigned reads,av;int fail;};
static int read_ticks(void *context,uint64_t *out)
{
    struct tick_source *s=context;++s->reads;
    assert(saturn_engine_frame()==SATURN_BUSY&&saturn_engine_end()==SATURN_BUSY);
    if(s->fail)return -1;
    *out=s->value;return 0;
}
static void tick_video(void *context,const uint16_t *p,unsigned w,unsigned h,size_t pitch)
{struct tick_source *s=context;assert(p&&w&&h&&pitch);++s->av;}
static size_t tick_audio(void *context,const int16_t *p,size_t n)
{struct tick_source *s=context;assert(p&&n);++s->av;return n;}
static void tick_tests(void *memory,size_t bytes)
{
    const uint8_t loop[]={0xd1,0x03,0xe0,0x00,0x70,0x01,0x21,0x02,0xaf,0xfc,0x00,0x09,
        0x00,0x09,0x00,0x09,0x06,0x00,0x80,0x00};
    for(unsigned pal=0;pal<2;pal++)for(unsigned fault=0;fault<2;fault++) {
        struct tick_source source={.value=UINT64_MAX-1};
        struct saturn_engine_config cfg={.size=sizeof cfg,.bootstrap=1,.pal=pal,
            .context=&source,.video=tick_video,.audio=tick_audio,.monotonic_us=read_ticks};
        source.fail=1;
        assert(saturn_engine_begin(memory,bytes,&cfg)==SATURN_ENGINE&&!saturn_engine_retained());
        assert(source.reads==1&&!source.av&&SaturnOwnedTicks()==0);
        source.fail=0;assert(!saturn_engine_begin(memory,bytes,&cfg));
        assert(yabsys.tickfreq==1000000&&YabauseGetTicks()==UINT64_MAX-1&&source.reads==2);
        assert(!saturn_engine_bootstrap(0,loop,sizeof loop,0x06001000u,0x06001000u));
        /* Even stale native frontend pacing flags cannot spin on this snapshot. */
        EnableAutoFrameSkip();SpeedThrottleEnable();
        assert(!saturn_engine_frame()&&source.reads==3&&source.av);
        assert(YabauseGetTicks()==UINT64_MAX-1&&source.reads==3); /* getter is pure */
        source.value=UINT64_MAX;assert(!saturn_engine_frame()&&source.reads==4);
        assert(YabauseGetTicks()==UINT64_MAX);
        uint32_t before=0,after=0;assert(!saturn_engine_read32(0x06008000u,&before)&&before);
        unsigned av=source.av;source.value=0;source.fail=(int)fault;
        assert(saturn_engine_frame()==SATURN_ENGINE&&source.reads==5&&source.av==av);
        /* The guest did not execute on a failed/backward sample. */
        after=MappedMemoryReadLongNocache(MSH2,0x06008000u);assert(after==before);
        assert(YabauseGetTicks()==UINT64_MAX&&source.reads==5);
        assert(saturn_engine_frame()==SATURN_ENGINE&&source.reads==5&&source.av==av);
        assert(!saturn_engine_end()&&!saturn_engine_retained()&&SaturnOwnedTicks()==0);
        source.fail=0;source.value=17;
        assert(!saturn_engine_begin(memory,bytes,&cfg)&&YabauseGetTicks()==17);
        assert(!saturn_engine_bootstrap(0,loop,sizeof loop,0x06001000u,0x06001000u));
        assert(!saturn_engine_frame()&&!saturn_engine_end());
    }
    puts("Saturn real scheduler owned microsecond callback, 64-bit/equal samples, reentry refusal, failed/backward no-guest/no-AV park, pacing isolation and reopen passed");
}
struct pad_source {uint16_t masks[2];unsigned reads,av,guarded;int fail;};
static int read_pads(void *context,uint16_t out[2])
{
    struct pad_source *s=context;++s->reads;
    if(s->guarded)assert(saturn_engine_frame()==SATURN_BUSY&&saturn_engine_end()==SATURN_BUSY);
    out[0]=s->masks[0];out[1]=s->masks[1];return s->fail;
}
static void pad_video(void *context,const uint16_t *p,unsigned w,unsigned h,size_t pitch)
{struct pad_source *s=context;assert(p&&w&&h&&pitch);++s->av;}
static size_t pad_audio(void *context,const int16_t *p,size_t n)
{struct pad_source *s=context;assert(p&&n);++s->av;return n;}
static void pad_status(unsigned ports,const uint16_t masks[2])
{
    /* Independent wire-byte expectations from the standard digital pad map. */
    const uint8_t low[]={0x10,0x20,0x40,0x80,0x08,0x04,0x01,0x02,0,0,0,0,0};
    const uint8_t high[]={0,0,0,0,0,0,0,0,0x40,0x20,0x10,0x08,0x80};
    uint8_t expected[8];unsigned count=0;
    for(unsigned port=0;port<2;port++) {
        expected[count++]=(ports&(1u<<port))?0xf1:0xf0;
        if(ports&(1u<<port)) {
            uint8_t a=0xff,b=0xff;
            for(unsigned bit=0;bit<13;bit++)if(masks[port]&(1u<<bit)){a&=(uint8_t)~low[bit];b&=(uint8_t)~high[bit];}
            expected[count++]=0x02;expected[count++]=a;expected[count++]=b;
        }
    }
    SmpcWriteByte(MSH2,0x01,0);SmpcWriteByte(MSH2,0x03,0x08);
    SmpcWriteByte(MSH2,0x1f,0x10);
    int line=yabsys.LineCount;yabsys.LineCount=207;SmpcExec(16001);yabsys.LineCount=line;
    assert(SmpcRegs->OREG[31]==0x10&&!memcmp(SmpcRegs->OREG,expected,count));
    SmpcWriteByte(MSH2,0x01,0x40); /* End peripheral continuation. */
}
static void pad_tests(void *memory,size_t bytes)
{
    const uint8_t loop[]={0xd1,0x03,0xe0,0x00,0x70,0x01,0x21,0x02,0xaf,0xfc,0x00,0x09,
        0x00,0x09,0x00,0x09,0x06,0x00,0x80,0x00};
    for(unsigned pal=0;pal<2;pal++)for(unsigned ports=0;ports<4;ports++) {
        struct pad_source source={.guarded=1};
        struct saturn_engine_config cfg={.size=sizeof cfg,.bootstrap=1,.pal=pal,.pad_ports=ports,
            .context=&source,.video=pad_video,.audio=pad_audio,.digital_input=read_pads};
        cfg.pad_ports=4;assert(saturn_engine_begin(memory,bytes,&cfg)==SATURN_ARGUMENT&&!source.reads);
        cfg.pad_ports=ports;assert(!saturn_engine_begin(memory,bytes,&cfg)&&!source.reads);
        assert(PERCore&&PERCore->id==SATURN_PERCORE_OWNED);
        assert(!saturn_engine_bootstrap(0,loop,sizeof loop,0x06001000u,0x06001000u));
        uint16_t released[2]={0,0};pad_status(ports,released);
        for(unsigned sample=0;sample<16;sample++) {
            uint16_t a=sample<13?(uint16_t)(1u<<sample):sample==13?SATURN_PAD_ALL:sample==14?0x1555:0;
            uint16_t b=sample<13?(uint16_t)(1u<<(12u-sample)):sample==13?SATURN_PAD_ALL:sample==14?0x0aaa:0;
            source.masks[0]=(ports&1u)?a:0;source.masks[1]=(ports&2u)?b:0;
            unsigned reads=source.reads,av=source.av;
            assert(!saturn_engine_frame()&&source.reads==reads+1&&source.av>av);
            uint16_t snapshot[2]={source.masks[0],source.masks[1]};
            source.masks[0]=source.masks[1]=0; /* Callback storage is never borrowed. */
            pad_status(ports,snapshot);pad_status(ports,snapshot);assert(source.reads==reads+1);
        }
        /* Isolate input sampling from renderer/SMPC interrupt allocations. */
        struct saturn_arena_stats before,after;saturn_arena_stats(&before);
        source.guarded=0;assert(!saturn_pad_sample());source.guarded=1;
        saturn_arena_stats(&after);
        assert(before.used==after.used&&before.live==after.live&&!after.failed);
        /* Fail after one output is valid: neither port may be partially published. */
        for(unsigned fault=0;fault<3;fault++) {
            PortData_struct p1=PORTDATA1,p2=PORTDATA2;
            uint32_t guest=MappedMemoryReadLongNocache(MSH2,0x06008000u);
            uint8_t rtc[7],parked[7];SaturnOwnedRtc(rtc);
            unsigned reads=source.reads,av=source.av;
            source.masks[0]=(ports&1u)?SATURN_PAD_A:0;
            source.masks[1]=fault==0?0:0x8000;source.fail=fault==0?-1:0;
            if(fault==2) { /* Valid buttons on an explicitly disconnected port. */
                source.masks[1]=0;
                if(ports==3)source.masks[1]=0x8000;
                else if(!(ports&1u))source.masks[0]=SATURN_PAD_A;
                else source.masks[1]=SATURN_PAD_B;
            }
            assert(saturn_engine_frame()==SATURN_ENGINE&&source.reads==reads+1&&source.av==av);
            assert(!memcmp(&PORTDATA1,&p1,sizeof p1)&&!memcmp(&PORTDATA2,&p2,sizeof p2));
            assert(MappedMemoryReadLongNocache(MSH2,0x06008000u)==guest);
            SaturnOwnedRtc(parked);assert(!memcmp(rtc,parked,7));
            assert(saturn_engine_frame()==SATURN_ENGINE&&source.reads==reads+1);
            assert(!saturn_engine_end()&&!saturn_engine_retained());
            assert(PORTDATA1.size==1&&PORTDATA1.data[0]==0xf0&&PORTDATA2.size==1&&PORTDATA2.data[0]==0xf0);
            source.fail=0;source.masks[0]=source.masks[1]=0;
            assert(!saturn_engine_begin(memory,bytes,&cfg));pad_status(ports,released);
            assert(!saturn_engine_bootstrap(0,loop,sizeof loop,0x06001000u,0x06001000u));
            assert(!saturn_engine_frame());
        }
        assert(!saturn_engine_end());
        cfg.digital_input=0;source.masks[0]=source.masks[1]=SATURN_PAD_ALL;
        unsigned reads=source.reads;assert(!saturn_engine_begin(memory,bytes,&cfg));
        assert(!saturn_engine_bootstrap(0,loop,sizeof loop,0x06001000u,0x06001000u));
        assert(!saturn_engine_frame()&&source.reads==reads);pad_status(ports,released);
        assert(!saturn_engine_end());
    }
    puts("Saturn real owned digital pads -> SMPC INTBACK all 13 buttons, both ports, disconnected/released/chords, atomic snapshots, allocation-free sampling, callback reentry/error/invalid masks, no-guest/no-AV park and reopen passed");
}
struct backup_sink {uint8_t *saved;void *arena;unsigned writes,av;int fail;};
static int save_backup(void *context,const uint8_t *data,size_t bytes)
{
    struct backup_sink *s=context;++s->writes;
    assert(bytes==SATURN_BACKUP_BYTES&&(uintptr_t)data>=(uintptr_t)s->arena&&
        (uintptr_t)data-(uintptr_t)s->arena<=SATURN_ENGINE_ARENA_MIN-bytes);
    assert(saturn_engine_frame()==SATURN_BUSY&&saturn_engine_end()==SATURN_BUSY&&
        saturn_engine_end_discard_backup()==SATURN_BUSY&&saturn_engine_backup_flush()==SATURN_BUSY);
    assert(saturn_engine_backup_dirty()==SATURN_BUSY&&saturn_engine_backup_copy(s->saved,bytes)==SATURN_BUSY);
    if(s->fail)return -1;
    memcpy(s->saved,data,bytes);return 0;
}
static void backup_video(void *context,const uint16_t *p,unsigned w,unsigned h,size_t pitch)
{struct backup_sink *s=context;assert(p&&w&&h&&pitch);++s->av;}
static size_t backup_audio(void *context,const int16_t *p,size_t n)
{struct backup_sink *s=context;assert(p&&n);++s->av;return n;}
static void backup_tests(void *memory,size_t bytes)
{
    /* Actual SH-2 MOV.B through the backup bus: even address writes odd lane. */
    const uint8_t program[]={0xd1,0x03,0xe0,0x5a,0x21,0x00,0xaf,0xfe,0x00,0x09,
        0x00,0x09,0x00,0x09,0x00,0x09,0x00,0x18,0x00,0x00};
    uint8_t *seed=malloc(SATURN_BACKUP_BYTES),*expected=malloc(SATURN_BACKUP_BYTES);
    uint8_t *copy=malloc(SATURN_BACKUP_BYTES+64),*saved=malloc(SATURN_BACKUP_BYTES);
    assert(seed&&expected&&copy&&saved);
    for(unsigned pal=0;pal<2;pal++)for(unsigned seeded=0;seeded<2;seeded++)for(unsigned writer=0;writer<2;writer++) {
        for(unsigned i=0;i<SATURN_BACKUP_BYTES;i++)seed[i]=(uint8_t)(i*31u+17u);
        struct backup_sink sink={.saved=saved,.arena=memory};
        struct saturn_engine_config cfg={.size=sizeof cfg,.bootstrap=1,.pal=pal,
            .context=&sink,.video=backup_video,.audio=backup_audio,.save_backup=writer?save_backup:0};
        cfg.backup_ram=seed;cfg.backup_bytes=SATURN_BACKUP_BYTES-1;
        assert(saturn_engine_begin(memory,bytes,&cfg)==SATURN_ARGUMENT&&!saturn_engine_retained());
        cfg.backup_ram=memory;cfg.backup_bytes=SATURN_BACKUP_BYTES;
        assert(saturn_engine_begin(memory,bytes,&cfg)==SATURN_ARGUMENT&&!saturn_engine_retained());
        cfg.backup_ram=(void *)(UINTPTR_MAX-31u);
        assert(saturn_engine_begin(memory,bytes,&cfg)==SATURN_ARGUMENT&&!saturn_engine_retained());
        cfg.backup_ram=0;cfg.backup_bytes=1;
        assert(saturn_engine_begin(memory,bytes,&cfg)==SATURN_ARGUMENT&&!saturn_engine_retained());
        cfg.backup_ram=seeded?seed:0;cfg.backup_bytes=seeded?SATURN_BACKUP_BYTES:0;
        assert(!saturn_engine_begin(memory,bytes,&cfg)&&!saturn_engine_backup_dirty()&&!sink.writes);
        if(seeded)memcpy(expected,seed,SATURN_BACKUP_BYTES);
        else {
            const uint8_t text[]="BackUpRam Format";
            for(unsigned i=0;i<SATURN_BACKUP_BYTES;i++)expected[i]=(i&1u)?0:0xff;
            for(unsigned repeat=0;repeat<4;repeat++)for(unsigned i=0;i<16;i++)expected[repeat*32u+i*2u+1u]=text[i];
        }
        memset(seed,0,SATURN_BACKUP_BYTES); /* Source withdrawn after begin. */
        memset(copy,0xa5,SATURN_BACKUP_BYTES+64);
        assert(saturn_engine_backup_copy(copy+32,SATURN_BACKUP_BYTES-1)==SATURN_ARGUMENT);
        assert(saturn_engine_backup_copy(memory,SATURN_BACKUP_BYTES)==SATURN_ARGUMENT);
        for(unsigned i=0;i<SATURN_BACKUP_BYTES+64;i++)assert(copy[i]==0xa5);
        assert(!saturn_engine_backup_copy(copy+32,SATURN_BACKUP_BYTES)&&!memcmp(copy+32,expected,SATURN_BACKUP_BYTES));
        assert(!saturn_engine_backup_flush()&&!sink.writes);
        assert(!saturn_engine_bootstrap(0,program,sizeof program,0x06001000u,0x06001000u));
        assert(!saturn_engine_frame()&&sink.av&&saturn_engine_backup_dirty()==1);
        expected[1]=0x5a;assert(BupRamMemoryReadByte(1)==0x5a&&BupRamMemoryReadByte(0)==expected[0]);
        assert(!saturn_engine_backup_copy(copy+32,SATURN_BACKUP_BYTES)&&!memcmp(copy+32,expected,SATURN_BACKUP_BYTES));
        assert(saturn_engine_backup_dirty()==1); /* Copy is not persistence acknowledgement. */
        YabFlushBackups();assert(!sink.writes&&saturn_engine_backup_dirty()==1);
        if(writer) {
            sink.fail=1;
            assert(saturn_engine_backup_flush()==SATURN_IO&&sink.writes==1&&saturn_engine_backup_dirty()==1);
            assert(saturn_engine_end()==SATURN_IO&&sink.writes==2&&saturn_engine_retained());
            assert(!saturn_engine_frame());sink.fail=0;
            assert(!saturn_engine_backup_flush()&&sink.writes==3&&!saturn_engine_backup_dirty());
            assert(!memcmp(saved,expected,SATURN_BACKUP_BYTES));
            MappedMemoryWriteByteNocache(MSH2,0x00180100u,0x6b);expected[0x101]=0x6b;
            sink.fail=1;assert(saturn_engine_end()==SATURN_IO&&sink.writes==4&&saturn_engine_retained());
            assert(!saturn_engine_backup_copy(copy+32,SATURN_BACKUP_BYTES)&&!memcmp(copy+32,expected,SATURN_BACKUP_BYTES));
            sink.fail=0;assert(!saturn_engine_end()&&sink.writes==5&&!saturn_engine_retained());
            assert(!memcmp(saved,expected,SATURN_BACKUP_BYTES));
        } else {
            assert(saturn_engine_backup_flush()==SATURN_DIRTY&&saturn_engine_end()==SATURN_DIRTY&&saturn_engine_retained());
            assert(!saturn_engine_frame()&&saturn_engine_backup_dirty()==1);
            assert(!saturn_engine_end_discard_backup()&&!saturn_engine_retained()&&!sink.writes);
            memcpy(saved,copy+32,SATURN_BACKUP_BYTES);
        }
        cfg.backup_ram=saved;cfg.backup_bytes=SATURN_BACKUP_BYTES;
        assert(!saturn_engine_begin(memory,bytes,&cfg)&&!saturn_engine_backup_dirty());
        assert(!saturn_engine_backup_copy(copy+32,SATURN_BACKUP_BYTES)&&!memcmp(copy+32,expected,SATURN_BACKUP_BYTES));
        assert(!saturn_engine_end());
        for(unsigned i=0;i<32;i++)assert(copy[i]==0xa5&&copy[SATURN_BACKUP_BYTES+32+i]==0xa5);
    }
    free(seed);free(expected);free(copy);free(saved);
    puts("Saturn owned exact backup RAM load/default format, source withdrawal, SH-2 odd-lane write/dirty flag, guarded export, writer reentry/failure retention/retry, dirty-close refusal, explicit discard and exact reopen passed");
}
static void cartridge_tests(void *memory,size_t bytes)
{
    const unsigned sizes[]={0,1,4};
    struct saturn_engine_config cfg={.size=sizeof cfg,.bootstrap=1,.context=&videos,.video=show,.audio=sound};
    cfg.cart_ram_mib=2;assert(saturn_engine_begin(memory,bytes,&cfg)==SATURN_ARGUMENT&&!saturn_engine_retained());
    cfg.cart_ram_mib=UINT32_MAX;assert(saturn_engine_begin(memory,bytes,&cfg)==SATURN_ARGUMENT&&!saturn_engine_retained());
    for(unsigned pal=0;pal<2;pal++)for(unsigned profile=0;profile<3;profile++)for(unsigned reopen=0;reopen<2;reopen++) {
        cfg.pal=pal;cfg.cart_ram_mib=sizes[profile];
        assert(!saturn_engine_begin(memory,bytes,&cfg));
        unsigned id=profile==1?0x5a:profile==2?0x5c:0xff;
        assert(MSH2->MappedMemoryReadByte(MSH2,0x04ffffffu)==id);
        assert(MSH2->MappedMemoryReadWord(MSH2,0x04fffffeu)==(0xff00u|id));
        assert(MSH2->MappedMemoryReadLong(MSH2,0x04fffffcu)==(0xff00ff00u|(id<<16)|id));
        for(unsigned bank=0;bank<4;bank++) {
            uint32_t base=0x02400000u+bank*0x100000u;
            int mapped=profile==2||(profile==1&&!(bank&1u));
            for(unsigned page=0;page<16;page++) {
                uint32_t a=base+page*0x8000u;
                assert(MSH2->MappedMemoryReadLong(MSH2,a)==(mapped?0u:UINT32_MAX));
                MSH2->MappedMemoryWriteLong(MSH2,a,0x12340000u+bank*256u+page);
                assert(MSH2->MappedMemoryReadLong(MSH2,a)==(mapped?0x12340000u+bank*256u+page:UINT32_MAX));
                if(profile==1&&mapped)assert(MSH2->MappedMemoryReadLong(MSH2,a+0x80000u)==0x12340000u+bank*256u+page);
            }
            uint32_t end=base+(profile==1?0x7fffcu:0xffffcu);
            MSH2->MappedMemoryWriteLong(MSH2,end,0x89abcdefu);
            assert(MSH2->MappedMemoryReadLong(MSH2,end)==(mapped?0x89abcdefu:UINT32_MAX));
            MSH2->MappedMemoryWriteByte(MSH2,base+8,0x42);
            MSH2->MappedMemoryWriteWord(MSH2,base+10,0x7162);
            assert(MSH2->MappedMemoryReadByte(MSH2,base+8)==(mapped?0x42:0xff));
            assert(MSH2->MappedMemoryReadWord(MSH2,base+10)==(mapped?0x7162:0xffff));
        }
        /* Independent banks must retain their own first longword. */
        for(unsigned bank=0;bank<4;bank++) {
            int mapped=profile==2||(profile==1&&!(bank&1u));
            assert(MSH2->MappedMemoryReadLong(MSH2,0x02400000u+bank*0x100000u)==(mapped?0x12340000u+bank*256u:UINT32_MAX));
        }
        MSH2->MappedMemoryWriteLong(MSH2,0x023ffffcu,0);
        assert(MSH2->MappedMemoryReadLong(MSH2,0x023ffffcu)==UINT32_MAX);
        /* Original fixture: SH-2 writes cartridge, reads it, publishes to WRAM. */
        static const uint8_t program[]={0xd1,0x05,0xd2,0x06,0x21,0x22,0xd3,0x06,0x60,0x12,0x23,0x02,0xaf,0xfe,0,9,
            0,9,0,9,0,9,0,9,0x02,0x40,0,0,0x12,0x34,0x56,0x78,0x06,0,0x80,0};
        assert(!saturn_engine_bootstrap(0,program,sizeof program,0x06001000u,0x06001000u));
        assert(!saturn_engine_frame());uint32_t value=0;
        assert(!saturn_engine_read32(0x06008000u,&value)&&value==(profile?0x12345678u:UINT32_MAX));
        struct saturn_arena_stats stats;saturn_arena_stats(&stats);
        assert(!stats.failed&&stats.used>sizes[profile]*1024u*1024u);
        assert(!saturn_engine_end()&&!saturn_engine_retained());
    }
    puts("Saturn owned volatile 0/1/4 MiB RAM cartridge IDs, zeroed reopen, byte/word/long SH-2 bus, bank independence, 1 MiB mirrors/holes and actual interpreter writes passed for PAL/NTSC");
}
static void absent_mpeg_tests(void *memory,size_t bytes)
{
    struct saturn_engine_config cfg={.size=sizeof cfg,.bootstrap=1,.context=&videos,.video=show,.audio=sound};
    const uint8_t loop[]={0xaf,0xfe,0,9};
    enum { CDB_HIRQ_CMOK=0x0001, CDB_HIRQ_CSCT=0x0004, CDB_HIRQ_MPED=0x0800 };
    for(unsigned pal=0;pal<2;pal++) {
        cfg.pal=pal;assert(!saturn_engine_begin(memory,bytes,&cfg));
        assert(!saturn_engine_bootstrap(0,loop,sizeof loop,0x06001000u,0x06001000u));
        assert(!Cs2Area->mpegpath&&!Cs2Area->isonesectorstored);
        Cs2Area->mpegpath=(char *)(uintptr_t)1; /* No filename may be dereferenced. */
        MappedMemoryWriteWordNocache(MSH2,0x05890008u,0); /* acknowledge old IRQ */
        MappedMemoryWriteWordNocache(MSH2,0x05890018u,0xe200u);
        MappedMemoryWriteWordNocache(MSH2,0x0589001cu,0);
        MappedMemoryWriteWordNocache(MSH2,0x05890020u,0);
        MappedMemoryWriteWordNocache(MSH2,0x05890024u,1);
        assert(!saturn_engine_frame());
        assert((Cs2Area->reg.HIRQ&(CDB_HIRQ_CMOK|CDB_HIRQ_MPED))==(CDB_HIRQ_CMOK|CDB_HIRQ_MPED));
        assert(!(Cs2Area->reg.HIRQ&CDB_HIRQ_CSCT)&&!Cs2Area->isonesectorstored);
        assert(Cs2Area->outconmpegrom==Cs2Area->filter&&Cs2Area->outconmpegromnum==0);
        Cs2Area->mpegpath=NULL;assert(!saturn_engine_end());
    }
    puts("Saturn actual HLE MPEG ROM command preserves absent-ROM completion/IRQ without file access or sector allocation on PAL/NTSC");
}
static void native_rom_rejection_tests(void)
{
    yabauseinit_struct cfg;memset(&cfg,0,sizeof cfg);
    /* Sentinel globals make a missing early guard observable even when the
     * deliberately invalid SH-2 core would independently reject later. */
    cfg.usethreads=1;cfg.numthreads=37;cfg.sh2coretype=0x7fffffff;
    struct saturn_arena_stats before,after;saturn_arena_stats(&before);
    unsigned old_video=videos,old_audio=audios;
    unsigned char snapshot[sizeof yabsys];memcpy(snapshot,&yabsys,sizeof yabsys);
    assert(YabauseInit(NULL)==-1);
    for(unsigned profile=0;profile<4;profile++) {
        /* Non-dereferenceable paths verify rejection without filename access. */
        cfg.use_cd_block_lle=profile==0?1:profile==3?-1:0;
        cfg.sh1rompath=profile==1?(char *)(uintptr_t)1:NULL;
        cfg.mpegpath=profile==2?(char *)(uintptr_t)1:NULL;
        assert(YabauseInit(&cfg)==-1);
        saturn_arena_stats(&after);assert(before.capacity==after.capacity&&before.used==after.used&&before.live==after.live&&before.failed==after.failed);
        assert(!memcmp(snapshot,&yabsys,sizeof yabsys));
        assert(videos==old_video&&audios==old_audio&&!saturn_engine_retained());
    }
    puts("Saturn native SH1/MPEG filename and LLE configurations reject before global mutation, heap or AV; owned HLE profile preserved");
}
static void noise_service_tests(void)
{
    const uint32_t expected[2][5]={{0x42021u,0x4080601u,0x9dcca8c5u,0x1255994fu,0x8ef917d1u},
        {0x1c00b744u,0x57ee7430u,0xb46f2804u,0x7c9f96d3u,0x46f38fd1u}};
    for(unsigned profile=0;profile<2;profile++) {
        saturn_noise_begin(profile?0:1);
        for(unsigned n=0;n<5;n++)assert(SaturnOwnedNoise()==expected[profile][n]);
        saturn_noise_release();assert(!SaturnOwnedNoise());
    }
}
static void noise_tests(void *memory,size_t bytes)
{
    const uint32_t seeds[]={0,1,UINT32_MAX,0x80000000u};
    uint32_t digest[4]={0};
    const uint32_t expected[]={0x0526666fu,0xde23cdd9u,0x55e177c3u,0x4a816f03u};
    const uint8_t loop[]={0xaf,0xfe,0,9};
    struct saturn_engine_config cfg={.size=sizeof cfg,.bootstrap=1,.context=&videos,.video=show,.audio=sound};
    /* Unbound service is inert and close must release its state. */
    assert(SaturnOwnedNoise()==0);
    for(unsigned pal=0;pal<2;pal++)for(unsigned seed=0;seed<4;seed++)for(unsigned reopen=0;reopen<2;reopen++) {
        cfg.pal=pal;cfg.noise_seed=seeds[seed];
        srand(17u+pal*97u+reopen*53u+seed);for(unsigned n=0;n<11;n++)(void)rand();
        assert(!saturn_engine_begin(memory,bytes,&cfg));
        uint32_t current=SaturnOwnedNoiseDigest();assert(current==expected[seed]);
        if(!pal&&!reopen)digest[seed]=current;else assert(current==digest[seed]);
        assert(saturn_engine_begin(memory,bytes,&cfg)==SATURN_BUSY);
        assert(current==SaturnOwnedNoiseDigest());
        assert(!saturn_engine_bootstrap(0,loop,sizeof loop,0x06001000u,0x06001000u));
        assert(!saturn_engine_frame()&&current==SaturnOwnedNoiseDigest());
        assert(!saturn_engine_end()&&!saturn_engine_retained()&&SaturnOwnedNoise()==0);
    }
    for(unsigned i=0;i<4;i++)for(unsigned j=i+1;j<4;j++)assert(digest[i]!=digest[j]);
    printf("Saturn owned SCSP noise table digests: %08x %08x %08x %08x; seed/default, libc isolation, PAL/NTSC, actual frame, repeat-open and release passed\n",digest[0],digest[1],digest[2],digest[3]);
}
static void diagnostic_sink(void *context,const struct saturn_diagnostic *record)
{
    assert(context==&videos&&!inside_video&&record&&record->size==sizeof *record);
    assert(record->length==255&&record->text[255]==0&&record->truncated&&record->dropped==2);
    for(unsigned i=0;i<255;i++)assert(record->text[i]=='a');
    diagnostic_copy=*record;++diagnostic_calls;
    assert(saturn_engine_frame()==SATURN_BUSY&&saturn_engine_end()==SATURN_BUSY);
    assert(saturn_engine_end_discard_backup()==SATURN_BUSY&&saturn_engine_backup_flush()==SATURN_BUSY);
    uint32_t value=0;assert(saturn_engine_read32(0x06008000u,&value)==SATURN_BUSY&&!value);
    YabSetError(YAB_ERR_OTHER,"recursive callback diagnostic");
    saturn_diagnostic_flush(); /* callback recursion cannot dispatch again */
}
static unsigned unit_diagnostic_calls;
static struct saturn_diagnostic unit_diagnostic;
static void diagnostic_unit_sink(void *context,const struct saturn_diagnostic *record)
{
    assert(context==&unit_diagnostic_calls);unit_diagnostic=*record;++unit_diagnostic_calls;
    SaturnOwnedDiagnostic("recursive");saturn_diagnostic_flush();
}
static void diagnostic_tests(void *memory,size_t bytes)
{
    unsigned char input[256];memset(input,'q',sizeof input);
    saturn_diagnostic_bind(&unit_diagnostic_calls,diagnostic_unit_sink);
    SaturnOwnedDiagnostic(NULL);saturn_diagnostic_flush();assert(!unit_diagnostic_calls);
    SaturnOwnedDiagnostic("");saturn_diagnostic_flush();assert(unit_diagnostic_calls==1&&!unit_diagnostic.length&&!unit_diagnostic.truncated&&!unit_diagnostic.dropped);
    input[255]=0;SaturnOwnedDiagnostic((char *)input);saturn_diagnostic_flush();
    assert(unit_diagnostic_calls==2&&unit_diagnostic.length==255&&!unit_diagnostic.truncated);
    input[255]='q';SaturnOwnedDiagnostic((char *)input);memset(input,0,sizeof input);
    SaturnOwnedDiagnostic("dropped");saturn_diagnostic_flush();
    assert(unit_diagnostic_calls==3&&unit_diagnostic.length==255&&unit_diagnostic.truncated&&unit_diagnostic.dropped==1);
    for(unsigned i=0;i<255;i++)assert(unit_diagnostic.text[i]=='q');
    saturn_diagnostic_release();SaturnOwnedDiagnostic("stale");saturn_diagnostic_flush();assert(unit_diagnostic_calls==3);
    const uint8_t loop[]={0xaf,0xfe,0,9};
    struct saturn_engine_config cfg={.size=sizeof cfg,.bootstrap=1,.context=&videos,.video=show,.audio=sound,.diagnostic=diagnostic_sink};
    for(unsigned profile=0;profile<4;profile++) {
        cfg.pal=profile&1u;cfg.diagnostic=profile<3?diagnostic_sink:NULL;
        unsigned before=diagnostic_calls;
        assert(!saturn_engine_begin(memory,bytes,&cfg));
        assert(!saturn_engine_bootstrap(0,loop,sizeof loop,0x06001000u,0x06001000u));
        memset(diagnostic_source,'a',sizeof diagnostic_source);diagnostic_source[511]=0;
        diagnostic_trigger=1;assert(!saturn_engine_frame()&&!diagnostic_trigger);
        assert(diagnostic_calls==before+(profile<3));
        assert(!saturn_engine_frame()&&diagnostic_calls==before+(profile<3));
        assert(!saturn_engine_end());
        YabSetError(YAB_ERR_OTHER,"after close");saturn_diagnostic_flush();
        assert(diagnostic_calls==before+(profile<3));
    }
    assert(diagnostic_copy.size==sizeof diagnostic_copy);
    puts("Saturn actual YabSetError/YuiErrorMsg -> owned first-error snapshot -> guarded callback passed: bounded text, source withdrawal, truncation/drop counts, deferred real-frame delivery, recursion, BUSY reentry, NULL sink and release/reopen");
}
static void expect_error_text(const char *text,unsigned previous)
{
    saturn_diagnostic_flush();assert(unit_diagnostic_calls==previous+1);
    assert(!strcmp(unit_diagnostic.text,text)&&!unit_diagnostic.truncated&&!unit_diagnostic.dropped);
}
static void error_tests(void *memory,size_t bytes)
{
    struct {int type;const char *expected;} cases[]={
        {YAB_ERR_FILENOTFOUND,"File not found: VDP%08X%n\n"},
        {YAB_ERR_FILEREAD,"Error reading file: VDP%08X%n\n"},
        {YAB_ERR_FILEWRITE,"Error writing file: VDP%08X%n\n"},
        {YAB_ERR_CANNOTINIT,"Cannot initialize VDP%08X%n\n"},
        {YAB_ERR_SDL,"SDL Error: VDP%08X%n\n"},
        {YAB_ERR_MEMORYALLOC,"Error allocating memory\n"},
        {YAB_ERR_SH2READ,"SH2 read error\n"},{YAB_ERR_SH2WRITE,"SH2 write error\n"},
        {YAB_ERR_UNKNOWN,"Unknown error occurred\n"},{-1,"Unknown error occurred\n"}};
    unit_diagnostic_calls=0;saturn_diagnostic_bind(&unit_diagnostic_calls,diagnostic_unit_sink);
    assert(!saturn_arena_fail_after(1)&&!saturn_arena_begin(memory,bytes));
    for(unsigned i=0;i<sizeof cases/sizeof cases[0];i++) {
        unsigned before=unit_diagnostic_calls;
        YabSetError(cases[i].type,"VDP%08X%n");expect_error_text(cases[i].expected,before);
    }
    unsigned before=unit_diagnostic_calls;YabSetError(YAB_ERR_CANNOTINIT,NULL);
    expect_error_text("Cannot initialize (none)\n",before);
    before=unit_diagnostic_calls;YabSetError(YAB_ERR_OTHER,NULL);saturn_diagnostic_flush();assert(unit_diagnostic_calls==before);
    char large[256];memset(large,'k',sizeof large);YabSetError(YAB_ERR_FILENOTFOUND,large);
    memset(large,0,sizeof large);saturn_diagnostic_flush();
    assert(unit_diagnostic_calls==before+1&&unit_diagnostic.length==255&&unit_diagnostic.truncated);
    assert(!memcmp(unit_diagnostic.text,"File not found: ",16));
    for(unsigned j=16;j<255;j++)assert(unit_diagnostic.text[j]=='k');
    before=unit_diagnostic_calls;
    YabErrorMsg("hex=%08X signed=%lld max=%llu size=%zu %% %c %s",0x89abcdefu,(-9223372036854775807LL-1),18446744073709551615ULL,(size_t)123,'A',"done");
    expect_error_text("hex=89ABCDEF signed=-9223372036854775808 max=18446744073709551615 size=123 % A done",before);
    before=unit_diagnostic_calls;YabErrorMsg("%06d|%6u|%lx",-17,42u,0x1234ul);
    expect_error_text("-00017|    42|1234",before);
    int sentinel=123;before=unit_diagnostic_calls;YabErrorMsg("unsafe %n",&sentinel);
    expect_error_text("Unsupported Saturn diagnostic format",before);assert(sentinel==123);
    before=unit_diagnostic_calls;YabErrorMsg("bad %");expect_error_text("Unsupported Saturn diagnostic format",before);
    before=unit_diagnostic_calls;YabErrorMsg("%99u",1u);expect_error_text("Unsupported Saturn diagnostic format",before);
    before=unit_diagnostic_calls;YabErrorMsg(NULL);expect_error_text("Missing Saturn diagnostic format",before);
    before=unit_diagnostic_calls;memset(large,'f',sizeof large);YabErrorMsg(large);
    expect_error_text("Saturn diagnostic format too long",before);
    struct saturn_arena_stats stats;saturn_arena_stats(&stats);
    assert(!stats.used&&!stats.live&&!stats.failed&&stats.capacity==bytes);
    saturn_diagnostic_release();saturn_arena_release();assert(!saturn_arena_fail_after(0));
    struct saturn_engine_config cfg={.size=sizeof cfg,.bootstrap=1,.context=&unit_diagnostic_calls,.diagnostic=diagnostic_unit_sink};
    for(unsigned pal=0;pal<2;pal++) {
        cfg.pal=pal;assert(!saturn_engine_begin(memory,bytes,&cfg));
        for(unsigned cpu=0;cpu<2;cpu++) {
            SH2_struct *sh=cpu?SSH2:MSH2;sh2regs_struct regs,after;
            SH2GetRegisters(sh,&regs);regs.PC=0x12345678;regs.SR.all=0xf0;
            for(unsigned r=0;r<16;r++)regs.R[r]=0x80000000u+r;
            SH2SetRegisters(sh,&regs);unsigned prior=unit_diagnostic_calls;
            YabSetError(YAB_ERR_SH2INVALIDOPCODE,sh);
            uint32_t value=0;assert(!saturn_engine_read32(0x06008000u,&value));
            assert(unit_diagnostic_calls==prior+1&&!unit_diagnostic.truncated);
            assert(strstr(unit_diagnostic.text,cpu?"Slave SH2 invalid opcode":"Master SH2 invalid opcode"));
            assert(strstr(unit_diagnostic.text,"PC=12345678 SR=000000F0"));
            assert(strstr(unit_diagnostic.text,"R0=80000000")&&strstr(unit_diagnostic.text,"R15=8000000F"));
            SH2GetRegisters(sh,&after);assert(!memcmp(regs.R,after.R,sizeof regs.R)&&regs.PC==after.PC&&regs.SR.all==after.SR.all);
        }
        unsigned prior=unit_diagnostic_calls;YabSetError(YAB_ERR_SH2INVALIDOPCODE,(void *)(uintptr_t)1);
        uint32_t value=0;assert(!saturn_engine_read32(0x06008000u,&value));
        assert(unit_diagnostic_calls==prior+1&&!strcmp(unit_diagnostic.text,"SH2 invalid opcode (missing context)\n"));
        assert(!saturn_engine_end());
    }
    puts("Saturn actual error entries -> bounded owned construction passed: all categories, literal percent paths, NULL/long text, 64-bit limits, rejected writes/unsupported formats, no allocation under first-allocation failure and exact dual SH-2 register snapshots on PAL/NTSC");
}
static void osd_tests(void *memory,size_t bytes)
{
    const uint8_t loop[]={0xaf,0xfe,0,9};
    struct saturn_engine_config cfg={.size=sizeof cfg,.bootstrap=1,.context=&unit_diagnostic_calls,.diagnostic=diagnostic_unit_sink};
    for(unsigned profile=0;profile<4;profile++) {
        cfg.pal=profile&1u;cfg.diagnostic=profile<3?diagnostic_unit_sink:NULL;
        assert(!saturn_engine_begin(memory,bytes,&cfg));
        assert(!saturn_engine_bootstrap(0,loop,sizeof loop,0x06001000u,0x06001000u));
        OSDSetVisible(OSDMSG_FPS,0);OSDSetVisible(OSDMSG_DEBUG,0);OSDSetVisible(OSDMSG_STATUS,1);
        unsigned before=unit_diagnostic_calls;uint32_t value=0;
        OSDPushMessage(-1,1,(const char *)(uintptr_t)1);
        OSDPushMessage(OSDMSG_COUNT,1,(const char *)(uintptr_t)1);
        OSDPushMessage(OSDMSG_STATUS,0,(const char *)(uintptr_t)1);
        OSDPushMessage(OSDMSG_STATUS,-1,(const char *)(uintptr_t)1);
        OSDPushMessage(OSDMSG_FPS,1,(const char *)(uintptr_t)1);
        OSDPushMessage(OSDMSG_DEBUG,1,(const char *)(uintptr_t)1);
        assert(!saturn_engine_read32(0x06008000u,&value)&&unit_diagnostic_calls==before);
        struct saturn_arena_stats first,last;saturn_arena_stats(&first);
        char source[]="slot%1";OSDPushMessage(OSDMSG_STATUS,120,"STATE %s %02u",source,3u);
        memset(source,'z',sizeof source);OSDPushMessage(OSDMSG_STATUS,120,"second status");
        assert(unit_diagnostic_calls==before);assert(!saturn_engine_read32(0x06008000u,&value));
        assert(unit_diagnostic_calls==before+(profile<3));
        if(profile<3)assert(!strcmp(unit_diagnostic.text,"STATE slot%1 03")&&!unit_diagnostic.truncated&&unit_diagnostic.dropped==1);
        uint32_t raster[16];memset(raster,0xa5,sizeof raster);
        assert(!OSDDisplayMessages((pixel_t *)raster,4,4));
        for(unsigned n=0;n<16;n++)assert(raster[n]==0xa5a5a5a5u);
        saturn_arena_stats(&last);assert(first.used==last.used&&first.live==last.live&&first.failed==last.failed);
        OSDSetVisible(OSDMSG_FPS,1);before=unit_diagnostic_calls;
        OSDPushMessage(OSDMSG_FPS,1,"%02d/%02d FPS",50,50);
        assert(!saturn_engine_read32(0x06008000u,&value)&&unit_diagnostic_calls==before+(profile<3));
        if(profile<3)assert(!strcmp(unit_diagnostic.text,"50/50 FPS"));
        OSDSetVisible(OSDMSG_FPS,0);OSDSetVisible(OSDMSG_DEBUG,1);before=unit_diagnostic_calls;
        char long_text[256];memset(long_text,'w',sizeof long_text);
        OSDPushMessage(OSDMSG_DEBUG,1,"%s",long_text);memset(long_text,0,sizeof long_text);
        assert(!saturn_engine_read32(0x06008000u,&value)&&unit_diagnostic_calls==before+(profile<3));
        if(profile<3) {
            assert(unit_diagnostic.length==255&&unit_diagnostic.truncated);
            for(unsigned n=0;n<255;n++)assert(unit_diagnostic.text[n]=='w');
        }
        OSDSetVisible(OSDMSG_DEBUG,0);before=unit_diagnostic_calls;
        assert(!saturn_engine_frame()&&unit_diagnostic_calls==before);
        assert(!saturn_engine_end());
        OSDPushMessage(OSDMSG_STATUS,1,"after close");saturn_diagnostic_flush();assert(unit_diagnostic_calls==before);
    }
    puts("Saturn actual OSD status -> bounded owned diagnostics passed: visibility/TTL/type guards, literal source withdrawal, first/drop metadata, long text, no queue heap or raster writes, real PAL/NTSC frames, NULL sink and reopen");
}
static void scsp_table_tests(void *memory,size_t bytes)
{
    const uint8_t loop[]={0xaf,0xfe,0,9};
    struct saturn_engine_config cfg={.size=sizeof cfg,.bootstrap=1,.context=&videos,.video=show,.audio=sound};
    for(unsigned profile=0;profile<4;profile++) {
        cfg.pal=profile&1u;assert(!saturn_engine_begin(memory,bytes,&cfg));
        for(unsigned i=0;i<1024;i++) {
            double attack=pow((double)(1023-i)/1024.0,7.0)*1024.0;
            double decay=pow((double)i/1024.0,1.0)*1024.0;
            assert(SaturnOwnedSCSPTable(0,i)==1023u-(uint32_t)attack);
            assert(SaturnOwnedSCSPTable(0,i+1024)==1023u-(uint32_t)decay);
        }
        for(unsigned i=0;i<256;i++) {
            double level=pow(10.0,((double)i * -0.3762)/20.0)*1024.0;
            assert(SaturnOwnedSCSPTable(1,i)==(uint32_t)(level+0.5));
        }
        assert(SaturnOwnedSCSPTable(0,2048)==UINT32_MAX&&SaturnOwnedSCSPTable(1,256)==UINT32_MAX&&SaturnOwnedSCSPTable(2,0)==UINT32_MAX);
        uint32_t first=SaturnOwnedSCSPTable(0,0),last=SaturnOwnedSCSPTable(1,255);
        assert(!saturn_engine_bootstrap(0,loop,sizeof loop,0x06001000u,0x06001000u)&&!saturn_engine_frame());
        assert(SaturnOwnedSCSPTable(0,0)==first&&SaturnOwnedSCSPTable(1,255)==last);
        assert(!saturn_engine_end());
    }
    puts("Saturn actual 2048 envelope and 256 total-level entries exactly match original libm equations: PAL/NTSC, repeat-open, real frames and probe boundaries; engine has no transcendental math import");
}
int main(void)
{
    const size_t bytes=SATURN_ENGINE_ARENA_MIN;
    unsigned char *storage;assert(!posix_memalign((void **)&storage,32,bytes+64));
    unsigned char *memory=storage+32;
    struct saturn_engine_config unseeded={.size=sizeof unseeded,.bootstrap=1};
    assert(!saturn_stack_ready()&&saturn_engine_begin(memory,bytes,&unseeded)==SATURN_ARGUMENT&&!saturn_engine_retained());
    assert(saturn_stack_seed(0)==-1&&!saturn_stack_ready());
    assert(!saturn_stack_seed(UINT32_C(0x6ba79100))&&saturn_stack_ready());
    native_rom_rejection_tests();
    noise_service_tests();
    calendar_tests();
    for(unsigned profile=0;profile<4;profile++) {
        memset(storage,0xa5,32);memset(memory+bytes,0x5a,32);
        struct saturn_engine_config config={.size=sizeof config,.pal=profile&1u,.bootstrap=1,
            .context=&videos,.video=show,.audio=sound,
            .rtc_unix_seconds=profile<2?951868799ULL:4107542399ULL};
        uint64_t epoch=config.rtc_unix_seconds;config.rtc_unix_seconds=SATURN_RTC_MAX+1;
        assert(saturn_engine_begin(memory,bytes,&config)==SATURN_ARGUMENT&&!saturn_engine_retained());
        config.rtc_unix_seconds=epoch;
        config.pal=2;assert(saturn_engine_begin(memory,bytes,&config)==SATURN_ARGUMENT&&!saturn_engine_retained());
        config.pal=profile&1u;
        config.bootstrap=0;assert(saturn_engine_begin(memory,bytes,&config)==SATURN_ARGUMENT);
        config.bootstrap=1;config.disc="unvalidated.cue";
        assert(saturn_engine_begin(memory,bytes,&config)==SATURN_ARGUMENT);config.disc=0;
        config.bios="unvalidated.bin";assert(saturn_engine_begin(memory,bytes,&config)==SATURN_ARGUMENT);config.bios=0;
        assert(saturn_engine_begin(memory+1,bytes-1,&config)==SATURN_ARGUMENT);
        assert(!saturn_engine_begin(memory,bytes,&config));assert(saturn_engine_retained());
        assert(saturn_engine_begin(memory,bytes,&config)==SATURN_BUSY);
        rtc_status(epoch);
        assert(yabsys.tickfreq==1000000&&YabauseGetTicks()==0);
        /* mov.l @(3,PC),r1; mov #0,r0; add #1,r0; mov.l r0,@r1;
         * bra add; nop; padding; 0x06008000. Delay slot included. */
        uint8_t program[]={0xd1,0x03,0xe0,0x00,0x70,0x01,0x21,0x02,0xaf,0xfc,0x00,0x09,
            0x00,0x09,0x00,0x09,0x06,0x00,0x80,0x00};
        assert(saturn_engine_bootstrap(2,program,sizeof program,0x06001000u,0x06001000u)==SATURN_ARGUMENT);
        assert(saturn_engine_bootstrap(0,program,sizeof program-1,0x06001000u,0x06001000u)==SATURN_ARGUMENT);
        assert(saturn_engine_bootstrap(0,program,sizeof program,0x060ffff0u,0x060ffff0u)==SATURN_ARGUMENT);
        assert(!saturn_engine_bootstrap(0,program,sizeof program,0x06001000u,0x06001000u));
        program[19]=4;
        assert(!saturn_engine_bootstrap(1,program,sizeof program,0x06002000u,0x06002000u));
        uint32_t previous[2]={0};unsigned first_video=videos,first_audio=audios;
        unsigned frame_count=config.pal?50:60;
        for(unsigned frame=0;frame<frame_count;frame++) {
            assert(!saturn_engine_frame());
            assert(YabauseGetTicks()==(uint64_t)(frame+1u)*(config.pal?20000u:1001000u)/(config.pal?1u:60u));
            rtc_status(epoch+(uint64_t)(frame+1u)*(config.pal?1200u:1001u)/60000u);
            for(unsigned cpu=0;cpu<2;cpu++) {
                uint32_t n=0;assert(!saturn_engine_read32(0x06008000u+cpu*4u,&n));
                if(n<=previous[cpu])fprintf(stderr,"profile=%u frame=%u cpu=%u value=%u old=%u\n",profile,frame,cpu,n,previous[cpu]);
                assert(n>previous[cpu]);previous[cpu]=n;
            }
        }
        assert(videos>first_video&&audios>first_audio&&reentry);
        assert(saturn_engine_bootstrap(0,program,sizeof program,0x06001000u,0x06001000u)==SATURN_ARGUMENT);
        uint32_t out=123;assert(saturn_engine_read32(0x060ffffdu,&out)==SATURN_ARGUMENT&&out==123);
        uint8_t unaligned[8] __attribute__((aligned(4)));memset(unaligned,0xa5,sizeof unaligned);
        assert(saturn_engine_read32(0x06008000u,(uint32_t *)(unaligned+1))==SATURN_ARGUMENT);
        for(unsigned i=0;i<sizeof unaligned;i++)assert(unaligned[i]==0xa5);
        struct saturn_arena_stats stats;saturn_arena_stats(&stats);
        assert(stats.used>0&&!stats.failed&&stats.used<=bytes);
        printf("Saturn native dual SH-2 + software VDP + SCSP callbacks passed: PAL=%u RAM=%u/%u video=%u audio=%u arena=%zu\n",
            profile&1u,previous[0],previous[1],videos-first_video,audios-first_audio,stats.used);
        assert(!saturn_engine_end()&&!saturn_engine_retained());
        assert(saturn_engine_frame()==SATURN_ENGINE);
        uint8_t reset[7],zero[7];SaturnOwnedRtc(reset);assert(!saturn_rtc_encode(0,zero)&&!memcmp(reset,zero,7));
        for(unsigned i=0;i<32;i++)assert(storage[i]==0xa5&&memory[bytes+i]==0x5a);
    }
    tick_tests(memory,bytes);
    pad_tests(memory,bytes);
    backup_tests(memory,bytes);
    cartridge_tests(memory,bytes);
    absent_mpeg_tests(memory,bytes);
    noise_tests(memory,bytes);
    diagnostic_tests(memory,bytes);
    error_tests(memory,bytes);
    osd_tests(memory,bytes);
    scsp_table_tests(memory,bytes);
    for(unsigned i=0;i<32;i++)assert(storage[i]==0xa5&&memory[bytes+i]==0x5a);
    puts("Saturn actual SMPC INTBACK UTC BCD registers, leap/century rollover, real PAL/NTSC frames, repeated opens and clock release passed");
    native_rom_rejection_tests();
    free(storage);return 0;
}
