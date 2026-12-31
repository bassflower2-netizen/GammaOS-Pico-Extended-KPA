/* SPDX-License-Identifier: GPL-2.0-or-later
 * Native replay at a real frame boundary, with an outstanding SMPC command.
 * Original dual SH-2 fixture. No external BIOS, disc or game. */
#define _POSIX_C_SOURCE 200112L
#include "engine.h"
#include "yabause.h"
#include "memory.h"
#include "smpc.h"
#include "cs2.h"
#include "scu.h"
#include "state_envelope.h"
#include "state_crc.h"
#include "peripheral.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { STEPS=6 };
struct observation {
    uint32_t cpu[2],pixels,pcm,video_calls,samples,cd_cycles,sh2_frac,usec_frac;
    uint32_t ticks,noise,buttons,smpc,m68k,dsp;
};
static struct observation obs;
static unsigned step,inputs,delay_seen,phases;
static uint32_t digest(uint32_t hash,const void *src,size_t bytes)
{
    const uint8_t *p=src;
    while(bytes--)hash=(hash^*p++)*16777619u;
    return hash;
}
static void video(void *ctx,const uint16_t *p,unsigned w,unsigned h,size_t pitch)
{
    assert(ctx==&obs && w && h && pitch>=2u*w);
    assert(saturn_engine_restore_native(NULL,0)==SATURN_BUSY);
    for(unsigned y=0;y<h;y++)obs.pixels=digest(obs.pixels,(const uint8_t *)p+y*pitch,2u*w);
    obs.video_calls++;
}
static size_t sound(void *ctx,const int16_t *p,size_t n)
{
    assert(ctx==&obs && p && n);
    obs.samples+=(uint32_t)n;obs.pcm=digest(obs.pcm,p,4u*n);return n;
}
static int input(void *ctx,uint16_t pressed[2])
{
    assert(ctx==&obs);
    pressed[0]=1u<<(step%13u);pressed[1]=SATURN_PAD_START|(step&1u?SATURN_PAD_B:SATURN_PAD_A);
    ++inputs;return 0;
}
static void diagnostic(void *ctx,const struct saturn_diagnostic *msg)
{assert(ctx==&obs && msg);}
/* Small independent SCU program: write three markers to the circular
 * MC0 bank per loop. The final store occupies the jump delay slot. */
static void dsp_start(void)
{
    /* Fill a complete data page through the host port, including index
     * 63. Both directions must leave the next access in the same page. */
    MappedMemoryWriteLongNocache(MSH2,0x05fe0088u,3u<<6);
    for(unsigned i=0;i<64;i++)
        MappedMemoryWriteLongNocache(MSH2,0x05fe008cu,i+123u);
    for(unsigned i=0;i<64;i++)
        assert(MappedMemoryReadLongNocache(MSH2,0x05fe008cu)==i+123u);
    scudspregs_struct regs;
    ScuDspGetRegisters(&regs);
    assert(regs.DataRamPage==3 && !regs.DataRamReadAddress);
    static const uint32_t code[]={0x80001111u,0x80002222u,0xd0000000u,0x80003333u};
    MappedMemoryWriteLongNocache(MSH2,0x05fe0080u,0x8000u);
    for(unsigned i=0;i<sizeof code/sizeof *code;i++)
        MappedMemoryWriteLongNocache(MSH2,0x05fe0084u,code[i]);
    MappedMemoryWriteLongNocache(MSH2,0x05fe0080u,0x18000u);
}
static uint32_t dsp_observation(void)
{
    scudspregs_struct regs;
    memset(&regs,0,sizeof regs);
    ScuDspGetRegisters(&regs);
    assert(regs.ProgControlPort.part.EX && regs.PC<4 && regs.CT[0]<64);
    assert(regs.jmpaddr==(regs.PC==3?0:-1));
    for(unsigned i=0;i<64;i++)
        assert(regs.MD[0][i]==0x1111 || regs.MD[0][i]==0x2222 || regs.MD[0][i]==0x3333);
    return digest(1,&regs,sizeof regs);
}
static void run(unsigned i,struct observation *out)
{
    unsigned reads=inputs;
    memset(&obs,0,sizeof obs);
    obs.pixels=obs.pcm=2166136261u;
    step=i;
    assert(!saturn_engine_frame() && inputs==reads+1);
    assert(!saturn_engine_read32(0x06008000u,&obs.cpu[0]));
    assert(!saturn_engine_read32(0x06008004u,&obs.cpu[1]));
    obs.m68k=MappedMemoryReadLongNocache(MSH2,0x05a00400u);
    obs.cd_cycles=Cs2Area->_periodiccycles;
    obs.sh2_frac=yabsys.SH2CycleFrac;obs.usec_frac=yabsys.UsecFrac;
    obs.ticks=(uint32_t)SaturnOwnedTicks();obs.noise=SaturnOwnedNoiseDigest();
    obs.buttons=digest(digest(1,PORTDATA1.data,4),PORTDATA2.data,4);
    obs.smpc=digest(1,SmpcRegs->OREG,32);
    obs.dsp=dsp_observation();
    if(out)*out=obs;
}
static void replay(const struct observation want[STEPS])
{
    for(unsigned i=0;i<STEPS;i++) {
        run(i,NULL);
        if(memcmp(&obs,&want[i],sizeof obs)) {
            fprintf(stderr,"replay mismatch step %u\n",i);
            for(size_t j=0;j<sizeof obs;j+=4) {
                uint32_t a,b;memcpy(&a,(uint8_t *)&obs+j,4);memcpy(&b,(const uint8_t *)&want[i]+j,4);
                if(a!=b)fprintf(stderr,"observation byte %zu: %u != %u\n",j,a,b);
            }
            abort();
        }
    }
}
static void boot(void)
{
    /* Both CPUs increment independent RAM counters. Master also stores
     * the counter in VDP2 back-screen VRAM, so video varies with cycles. */
    uint8_t program[]={
        0xd1,0x04,0xd2,0x05,0xe0,0x00,0x70,0x01,0x21,0x02,0x22,0x01,
        0xaf,0xfb,0x00,0x09,0x00,0x09,0x00,0x09,0x06,0x00,0x80,0x00,
        0x05,0xe0,0x00,0x00};
    assert(!saturn_engine_bootstrap(0,program,sizeof program,0x06001000u,0x06001000u));
    program[10]=0;program[11]=9;program[23]=4;
    assert(!saturn_engine_bootstrap(1,program,sizeof program,0x06002000u,0x06002000u));
    MappedMemoryWriteWordNocache(MSH2,0x05f80000u,0x8100);
}
static uint32_t word(const uint8_t *p)
{uint32_t n;memcpy(&n,p,4);return n;}
static size_t payload(const uint8_t *data,size_t bytes,const char tag[4])
{
    for(size_t pos=16;pos+12<=bytes;) {
        uint32_t len=word(data+pos+8);
        assert(len<=bytes-pos-12);
        if(!memcmp(data+pos,tag,4))return pos+12;
        pos+=12+len;
    }
    abort();
}
static void rejection_tests(uint8_t *p,size_t n,void *memory)
{
    uint8_t *before=malloc(n),*after=malloc(n);
    assert(before && after && saturn_engine_capture(before,n)==(int)n);
    unsigned reads=inputs;
    assert(saturn_engine_restore_native(NULL,n)==SATURN_ARGUMENT);
    assert(saturn_engine_restore_native(p,n-1)==SATURN_ARGUMENT);
    assert(saturn_engine_restore_native(memory,n)==SATURN_ARGUMENT);
    /* Corruption of unrestricted bytes still has to fail before any
     * change to live RAM, sound, video or services. */
    const size_t bitrot[]={payload(p,n,"WRAM")+43,payload(p,n,"SCSP")+0x4000,
                           payload(p,n,"OVID")+68,payload(p,n,"OTIT")+40,n-17,n-1};
    for(unsigned i=0;i<sizeof bitrot/sizeof *bitrot;i++) {
        p[bitrot[i]]^=1;
        assert(saturn_engine_restore_native(p,n)==SATURN_ARGUMENT);
        p[bitrot[i]]^=1;
    }
    const size_t cpu=payload(p,n,"MSH2");
    const size_t sys=payload(p,n,"OSYS");
    const size_t voice=payload(p,n,"SCSP")+1u+18u*4u+0x1000u+0x80000u;
    const size_t globals=voice+32u*30u;
    const size_t dsp=payload(p,n,"SCU ")+sizeof(Scu);
    const size_t offsets[]={
        voice,voice+4,voice+8,voice+9,voice+16,voice+17,voice+21,voice+31*30+21,
        globals,globals+4,globals+16,globals+44,globals+45,globals+51,globals+59,globals+67,
        payload(p,n,"ODSP")+127,dsp+offsetof(scudspregs_struct,jmpaddr)+3,
        dsp+offsetof(scudspregs_struct,delayed),dsp+offsetof(scudspregs_struct,DataRamPage),
        dsp+offsetof(scudspregs_struct,DataRamReadAddress),dsp+offsetof(scudspregs_struct,CT)+3,
        12u,28u,36u,40u,payload(p,n,"CART"),payload(p,n,"CS2 "),
        cpu+word(p+cpu-4)-21u, /* master cannot identify as slave */
        cpu+word(p+cpu-4)-20u, /* invalid idle */
        cpu+word(p+cpu-4)-1u, /* invalid sleep flag */
        cpu+word(p+cpu-4)-5u, /* invalid WDT shift */
        cpu+word(p+cpu-4)-9u+2u, /* invalid WDT remainder */
        payload(p,n,"SSH2"),payload(p,n,"OPAD")+267u,
        sys+SYS_CLOCK*4u,sys+SYS_SH2_FRAC*4u+2u,sys+SYS_CD_PARTITION*4u,
        payload(p,n,"OVID"),payload(p,n,"OVID")+16,
        payload(p,n,"OTIT"),payload(p,n,"OTIT")+4,payload(p,n,"OTIT")+8,payload(p,n,"OAUD")+4u,
        payload(p,n,"OM68")+9u*4u,payload(p,n,"OM68")+7u*4u
    };
    for(unsigned i=0;i<sizeof offsets/sizeof *offsets;i++) {
        p[offsets[i]]^=0x80;
        saturn_state_seal(p,n);
        assert(saturn_engine_restore_native(p,n)==SATURN_ARGUMENT);
        p[offsets[i]]^=0x80;
    }
    /* A structurally sound envelope can still steal one payload byte
     * from the next CPU. The pin-specific COUNT pass must reject it. */
    size_t slave=payload(p,n,"SSH2");
    uint32_t a=word(p+cpu-4),b=word(p+slave-4);uint8_t saved=p[slave];
    memmove(p+slave-11,p+slave-12,12);
    ++a;--b;memcpy(p+cpu-4,&a,4);memcpy(p+slave-3,&b,4);
    saturn_state_seal(p,n);
    assert(saturn_engine_restore_native(p,n)==SATURN_ARGUMENT);
    memmove(p+slave-12,p+slave-11,12);p[slave]=saved;
    --a;++b;memcpy(p+cpu-4,&a,4);memcpy(p+slave-4,&b,4);
    saturn_state_seal(p,n);
    assert(saturn_engine_capture(after,n)==(int)n && !memcmp(before,after,n));
    assert(inputs==reads && !saturn_engine_backup_dirty());
    free(before);free(after);
    puts("Saturn CRC damage and resealed invalid component rejection passed");
}
/* Exercise the selected Musashi backend through guest-visible sound RAM.
 * SNDON resets from vectors 0 and 4. An intervening STOP must not survive
 * restoring the earlier running snapshot (and vice versa). */
static void sound_cpu(unsigned stop)
{
    static const uint16_t vectors[]={0x0007,0xff00,0x0000,0x0100};
    /* MOVEQ #1,D0 / ADDQ.L #1,D0 / MOVE.L D0,$0400.W / BRA.S $102 */
    static const uint16_t run_code[]={0x7001,0x5280,0x21c0,0x0400,0x60f8};
    static const uint16_t stop_code[]={0x4e72,0x2700};
    for(size_t i=0;i<4;i++)MappedMemoryWriteWordNocache(MSH2,0x05a00000u+2u*i,vectors[i]);
    for(size_t i=0;i<(stop?2u:5u);i++)
        MappedMemoryWriteWordNocache(MSH2,0x05a00100u+2u*i,stop?stop_code[i]:run_code[i]);
    SmpcWriteByte(MSH2,0x1f,6);SmpcExec(100000);
    assert(SmpcRegs->OREG[31]==6);
}
/* Non-musical test data with an odd loop length. A silent mixer or
 * restarting the voice at sample zero cannot pass the PCM comparisons. */
static void sound_slot(void)
{
    uint32_t x=0x5ca10001u;
    for(unsigned i=0;i<1733;i++) {
        x=x*1664525u+1013904223u;
        MappedMemoryWriteWordNocache(MSH2,0x05a01000u+i*2u,(uint16_t)(x>>16));
    }
    /* Slot 31 has its own sample position, loop, pitch, LFO and level.
     * Sharing the derived registers of slot zero audibly changes replay. */
    const uint16_t last[][2]={
        {0x02,0x1400},{0x04,31},{0x06,701},{0x08,0x001f},{0x0a,0x0007},
        {0x0c,0x001b},{0x0e,0},{0x10,0x00c5},{0x12,0x2963},
        {0x16,0xc500},{0x00,0x0820}
    };
    for(unsigned i=0;i<sizeof last/sizeof *last;i++)
        MappedMemoryWriteWordNocache(MSH2,0x05b003e0u+last[i][0],last[i][1]);
    const uint16_t setup[][2]={
        {0x400,0x020f},{0x02,0x1000},{0x04,0},{0x06,1733},
        {0x08,0x000e},{0x0a,0x0009},{0x0c,0x0000},{0x0e,0},
        {0x10,0x0013},{0x12,0x54a5},{0x16,0xe000},{0x00,0x1820}
    };
    for(unsigned i=0;i<sizeof setup/sizeof *setup;i++)
        MappedMemoryWriteWordNocache(MSH2,0x05b00000u+setup[i][0],setup[i][1]);
}
/* Guest-readable sound DSP registers are separate from the SCU program
 * and from the SCSP register shadow serialized in the pin. */
static void sound_banks(unsigned write,unsigned clear)
{
    const unsigned start[]={0x700,0x780,0x800},count[]={64,16,512};
    for(unsigned b=0;b<3;b++)
        for(unsigned j=0;j<count[b];j++) {
            uint32_t address=0x05b00000u+start[b]+j*2u;
            uint16_t value=clear?0:(uint16_t)(0x4539u+j*257u+b*331u);
            if(!b)value&=0xfff8u;
            if(write)MappedMemoryWriteWordNocache(MSH2,address,value);
            assert(MappedMemoryReadWordNocache(MSH2,address)==value);
            if(b==1)assert(MappedMemoryReadWordNocache(MSH2,address+32)==value);
        }
}
static void late_failure(const uint8_t *p,size_t n)
{
    uint8_t *saved=malloc(SATURN_BACKUP_BYTES),*actual=malloc(SATURN_BACKUP_BYTES);
    unsigned reads=inputs;
    struct observation last=obs;
    assert(saved && actual);
    MappedMemoryWriteByteNocache(MSH2,0x00180100u,BupRam[0x101]^0x55u);
    assert(saturn_engine_backup_dirty()==1);
    assert(!saturn_engine_backup_copy(saved,SATURN_BACKUP_BYTES));
    assert(saturn_engine_restore_short_read_test(p,n)==SATURN_ENGINE);
    assert(saturn_engine_retained() && saturn_engine_frame()==SATURN_ENGINE);
    assert(saturn_engine_capture_size()==SATURN_ENGINE);
    assert(saturn_engine_restore_native(p,n)==SATURN_ENGINE);
    assert(inputs==reads && !memcmp(&obs,&last,sizeof obs));
    assert(saturn_engine_end()==SATURN_DIRTY && saturn_engine_retained());
    assert(saturn_engine_backup_dirty()==1);
    assert(!saturn_engine_backup_copy(actual,SATURN_BACKUP_BYTES));
    assert(!memcmp(saved,actual,SATURN_BACKUP_BYTES));
    assert(!saturn_engine_end_discard_backup() && !saturn_engine_retained());
    free(saved);free(actual);
}
/* Like the KPA GPT4 adapter, this clock restarts at zero on admission.
 * Its absolute value is never the epoch of a previously saved session. */
static uint64_t host_us;
static unsigned clock_calls;
static int monotonic(void *ctx,uint64_t *value)
{
    assert(ctx==&obs && value);
    ++clock_calls;
    *value=host_us;
    host_us+=16683u;
    return 0;
}
static void profile(unsigned pal,unsigned cart,void *memory,void *other)
{
    struct saturn_engine_config cfg={.size=sizeof cfg,.bootstrap=1,.pal=pal,.cart_ram_mib=cart,
        .video=video,.audio=sound,.context=&obs,.pad_ports=3,.digital_input=input,
        .diagnostic=diagnostic,.noise_seed=0x9b21a501u,.rtc_unix_seconds=951868799u};
    if(cart==4){cfg.monotonic_us=monotonic;host_us=0;}
    assert(!saturn_engine_begin(memory,SATURN_ENGINE_ARENA_MIN,&cfg));
    boot();sound_cpu(0);sound_slot();sound_banks(1,0);dsp_start();run(7,NULL);run(8,NULL);
    assert(obs.m68k>0);
    if(cart==1){sound_cpu(1);run(9,NULL);}
    if(cart==4) {
        MappedMemoryWriteWordNocache(MSH2,0x05b00000u,0x1020u);
        run(9,NULL);
    }
    uint32_t previous=obs.m68k;
    /* Issue INTBACK but let the scheduler finish it after capture. */
    SmpcWriteByte(MSH2,0x01,1);SmpcWriteByte(MSH2,0x03,0);SmpcWriteByte(MSH2,0x1f,0x10);
    assert(SmpcRegs->OREG[31]!=0x10);
    int n=saturn_engine_capture_size();assert(n>0);
    uint8_t *raw=malloc((size_t)n+2u);assert(raw);uint8_t *p=raw+1;
    raw[0]=raw[n+1]=0xcb;
    assert(saturn_engine_capture(p,n)==n);
    assert(word(p+36)==cfg.noise_seed && !word(p+40));
    const uint8_t *voice=p+payload(p,n,"SCSP")+1u+18u*4u+0x1000u+0x80000u;
    /* Attack on short NTSC capture, sustain after attack, or an active
     * key release. All profiles have a moving phase-modulated voice. */
    unsigned phase=word(voice+17);
    assert(word(voice+22) && word(voice+26) && word(voice+5)<0x1fffffu);
    assert(voice[0]==(cart!=4) && (cart==4?phase==3u:phase<=2u));
    phases|=1u<<phase;
    assert(voice[31*30]==1u && word(voice+31*30+26)!=word(voice+26));
    for(unsigned i=1;i<31;i++)assert(!voice[i*30+21]);
    assert(word(voice+9)==phase && voice[21]==4u-phase);
    const uint8_t *dsp=p+payload(p,n,"SCU ")+sizeof(Scu);
    if(dsp[offsetof(scudspregs_struct,PC)]==3) {
        assert(word(dsp+offsetof(scudspregs_struct,jmpaddr))==0);
        assert(word(dsp+offsetof(scudspregs_struct,delayed))==1);
        ++delay_seen;
    }
    struct observation want[STEPS];
    for(unsigned i=0;i<STEPS;i++) {
        run(i,&want[i]);
        assert(SmpcRegs->OREG[31]==0x10);
        if(cart==1)assert(want[i].m68k==previous);
        else assert(want[i].m68k>previous);
        previous=want[i].m68k;
        assert(want[i].video_calls && want[i].samples);
        if(i)assert(want[i].cpu[0]>want[i-1].cpu[0] && want[i].cpu[1]>want[i-1].cpu[1]);
    }
    assert(want[0].dsp!=want[1].dsp);
    assert(want[0].pixels!=want[1].pixels);
    assert(want[0].pcm!=want[1].pcm);
    if(!cart)rejection_tests(p,n,memory);
    sound_banks(1,1);
    sound_cpu(cart!=1);
    MappedMemoryWriteWordNocache(MSH2,0x05b00000u,0x1000); /* Key off before restore. */
    run(10,NULL);
    MappedMemoryWriteLongNocache(MSH2,0x05fe0080u,0x8000u);
    MappedMemoryWriteLongNocache(MSH2,0x05fe0084u,0xf0000000u); /* END */
    MappedMemoryWriteByteNocache(MSH2,0x00180100u,BupRam[0x101]^0x55u);
    assert(saturn_engine_backup_dirty()==1);
    unsigned reads=inputs;
    unsigned samples=clock_calls;
    int rc=saturn_engine_restore_native(p,n);
    assert(clock_calls==samples);
    if(rc)fprintf(stderr,"restore failed %d, pal=%u cart=%u\n",rc,pal,cart);
    assert(!rc && inputs==reads && SmpcRegs->OREG[31]!=0x10);
    assert(saturn_engine_backup_dirty()==1);
    assert(!memcmp(BupRam,p+payload(p,n,"WRAM"),SATURN_BACKUP_BYTES));
    sound_banks(0,0);
    replay(want);
    assert(saturn_engine_end()==SATURN_DIRTY);
    assert(!saturn_engine_end_discard_backup());
    host_us=0;
    assert(!saturn_engine_begin(other,SATURN_ENGINE_ARENA_MIN,&cfg));
    samples=clock_calls;
    assert(!saturn_engine_restore_native(p,n) && clock_calls==samples);
    assert(!saturn_engine_backup_dirty());
    sound_banks(0,0);
    replay(want);
    if(cart==4) {
        assert(SaturnOwnedTicks()==want[STEPS-1].ticks);
        host_us=0;
        assert(saturn_engine_frame()==SATURN_ENGINE); /* true source regression */
        assert(saturn_engine_frame()==SATURN_ENGINE);
        puts("Saturn external clock replay, zero-origin reopen and backward sample parking passed");
    }
    if(!cart) {
        late_failure(p,n);
        assert(!saturn_engine_begin(other,SATURN_ENGINE_ARENA_MIN,&cfg));
        assert(!saturn_engine_restore_native(p,n));
        replay(want);
        puts("Saturn short VDP2 read parked guest, preserved backup and allowed clean reopen");
    }
    assert(!saturn_engine_end());
    assert(raw[0]==0xcb && raw[n+1]==0xcb);free(raw);
    printf("Saturn dual SH-2 + M68K STOP + active SCSP replay in-session and relocated arena passed: PAL=%u cart=%u MiB bytes=%d\n",pal,cart,n);
}
/* All 32 SCSP voices at once, each with its own pitch, envelope rates
 * and LFO. Restoring any voice's derived state from another slot (or a
 * stale phase) changes the mixed PCM, so byte-exact replay in-session
 * and in a relocated arena proves per-voice restore fidelity. */
static void voices_all(void *first,void *second)
{
    struct saturn_engine_config cfg={.size=sizeof cfg,.bootstrap=1,
        .video=video,.audio=sound,.context=&obs,.pad_ports=3,
        .digital_input=input,.diagnostic=diagnostic,.noise_seed=0x9b21a501u};
    assert(!saturn_engine_begin(first,SATURN_ENGINE_ARENA_MIN,&cfg));
    boot();dsp_start();
    uint32_t x=0x5ca10001u;
    for(unsigned i=0;i<1733;i++) {
        x=x*1664525u+1013904223u;
        MappedMemoryWriteWordNocache(MSH2,0x05a01000u+i*2u,(uint16_t)(x>>16));
    }
    /* Global SCSP control, then one register block per voice. The
     * template mirrors the proven slot-0 setup; only pitch, envelope
     * rates and LFO vary, so every voice stays in a valid active state. */
    MappedMemoryWriteWordNocache(MSH2,0x05b00400u,0x020f);
    /* Register window stride is 0x20 bytes per voice (31*0x20 = 0x3e0);
     * the serialized struct stride of 30 below is a different layout. */
    for(unsigned v=0;v<32;v++) {
        uint32_t base=0x05b00000u+v*0x20u;
        const uint16_t regs[][2]={
            {0x02,0x1000},{0x04,0},{0x06,(uint16_t)(301u+v*47u)},
            {0x08,1733},{0x0a,(uint16_t)(5u+v%5u)},{0x0c,(uint16_t)((v%4u)*4u)},
            {0x0e,0},{0x10,(uint16_t)(0x13u+v*3u)},{0x12,0x54a5},
            {0x16,0xe000},{0x00,0x1820}
        };
        for(unsigned i=0;i<sizeof regs/sizeof *regs;i++)
            MappedMemoryWriteWordNocache(MSH2,base+regs[i][0],regs[i][1]);
    }
    run(0,NULL);run(1,NULL);
    int n=saturn_engine_capture_size();assert(n>0);
    uint8_t *state=malloc((size_t)n);assert(state);
    assert(saturn_engine_capture(state,n)==n);
    /* Every voice must be captured mid-envelope: byte +21 is the
     * activity flag profile() checks for the inactive slots. */
    const uint8_t *voice=state+payload(state,(size_t)n,"SCSP")
        +1u+18u*4u+0x1000u+0x80000u;
    for(unsigned v=0;v<32;v++)assert(voice[v*30u+21u]!=0);
    struct observation want[STEPS];
    for(unsigned i=0;i<STEPS;i++)run(i,&want[i]);
    assert(!saturn_engine_restore_native(state,n));
    replay(want);
    assert(!saturn_engine_end());
    assert(!saturn_engine_begin(second,SATURN_ENGINE_ARENA_MIN,&cfg));
    assert(!saturn_engine_restore_native(state,n));
    replay(want);
    assert(!saturn_engine_end());
    free(state);
    puts("Saturn all 32 SCSP voices with distinct pitch/envelope/LFO replay passed in-session and relocated");
}
/* A 16-bit VDP1 sprite and a manual framebuffer change. Alternating
 * fields in double-density mode retain half of the previous picture. */
struct picture { uint32_t hash,width,height,lit; };
static struct picture actual;
static unsigned draws;
static void picture_out(void *ctx,const uint16_t *p,unsigned w,unsigned h,size_t pitch)
{
    assert(ctx==&actual && p && pitch==2u*w);
    actual=(struct picture){digest(1,p,h*pitch),w,h,0};
    for(size_t i=0;i<(size_t)h*w;i++)actual.lit+=p[i]!=p[0];
    ++draws;
}
static struct picture next_picture(void)
{
    unsigned n=draws;
    assert(!saturn_engine_frame() && draws==n+1);
    return actual;
}
static void sprite(unsigned x,uint16_t color)
{
    const uint16_t commands[]={
        9,0,0,0,0,0,0,0,0,0,319,223,0,0,0,0, /* system clip */
        0,0,0x00e8,0,0x80,0x0108,x,36,0,0,0,0,0,0,0,0, /* RGB sprite */
        0x8000
    };
    for(unsigned i=0;i<sizeof commands/sizeof *commands;i++)
        MappedMemoryWriteWordNocache(MSH2,0x05c00000u+2u*i,commands[i]);
    for(unsigned i=0;i<64;i++)
        MappedMemoryWriteWordNocache(MSH2,0x05c00400u+2u*i,color);
    MappedMemoryWriteWordNocache(MSH2,0x05d00004u,1); /* immediate draw */
    MappedMemoryWriteWordNocache(MSH2,0x05d00002u,3); /* pending swap */
}
static void picture_test(unsigned fields,void *memory,void *other)
{
    struct saturn_engine_config cfg={.size=sizeof cfg,.bootstrap=1,.pal=fields,
        .video=picture_out,.context=&actual};
    assert(!saturn_engine_begin(memory,SATURN_ENGINE_ARENA_MIN,&cfg));
    static const uint8_t loop[]={0xaf,0xfe,0,9};
    assert(!saturn_engine_bootstrap(0,loop,sizeof loop,0x06001000u,0x06001000u));
    MappedMemoryWriteWordNocache(MSH2,0x05f80000u,fields?0x81c0:0x8100);
    MappedMemoryWriteWordNocache(MSH2,0x05f800e0u,0x0020);
    MappedMemoryWriteWordNocache(MSH2,0x05f800f0u,0x0707);
    sprite(48,0x801f);
    next_picture();next_picture();next_picture();
    sprite(92,0x83e0);
    /* TVMR now requests 8-bit for the next draw, but the pending data
     * is still 16-bit. A mode guessed from TVMR would lose the sprite. */
    MappedMemoryWriteWordNocache(MSH2,0x05d00000u,1);
    int n=saturn_engine_capture_size();
    assert(n>0);
    uint8_t *state=malloc(n);
    assert(state && saturn_engine_capture(state,n)==n);
    assert(word(state+payload(state,n,"OVID")+8)==1);
    struct picture want[4];
    for(unsigned i=0;i<4;i++) {
        want[i]=next_picture();
        assert(actual.width==320u && actual.height==(fields?448u:224u));
        assert(actual.lit==(fields?128u:64u));
    }
    assert(want[0].hash!=want[1].hash && want[2].hash==want[3].hash);
    assert((want[1].hash!=want[2].hash)==fields);
    /* Change the backend's pixel format and clear the previous picture. */
    MappedMemoryWriteWordNocache(MSH2,0x05c00000u,0x8000);
    MappedMemoryWriteWordNocache(MSH2,0x05d00000u,1);
    MappedMemoryWriteWordNocache(MSH2,0x05d00004u,1);
    MappedMemoryWriteWordNocache(MSH2,0x05f80000u,0x8100);
    next_picture();next_picture();
    for(unsigned reopen=0;reopen<2;reopen++) {
        if(reopen)assert(!saturn_engine_begin(other,SATURN_ENGINE_ARENA_MIN,&cfg));
        unsigned saved=draws;
        assert(!saturn_engine_restore_native(state,n) && saved==draws);
        for(unsigned i=0;i<4;i++) {
            struct picture got=next_picture();
            if(memcmp(&got,&want[i],sizeof got)) {
                fprintf(stderr,"VDP mismatch fields=%u reopen=%u frame=%u hash %08x/%08x lit %u/%u\n",
                        fields,reopen,i,got.hash,want[i].hash,got.lit,want[i].lit);
                abort();
            }
        }
        assert(!saturn_engine_end());
    }
    free(state);
    printf("Saturn VDP1 RGB sprite and pending manual swap replay passed: fields=%u\n",fields);
}
/* A mid-game VDP1 mode switch: 16-bit normal geometry is drawn first,
 * then the guest switches TVMR to 8-bit and draws again. Capture
 * happens after the switch, before any expected frames are sampled.
 * Restore must bring back the latched geometry AND the layers already
 * prepared before the draw, not recompute the previous field from the
 * new geometry. The original replay had 64 pixels at the right locations
 * but composed them with the wrong palette. The
 * 8-bit picture is palette-driven, so CRAM is programmed first: with
 * an empty color RAM every lookup yields black and a geometry fault
 * would be invisible. */
static void vdp_mode_switch(void *first,void *second)
{
    struct saturn_engine_config cfg={.size=sizeof cfg,.bootstrap=1,.pal=0,
        .video=picture_out,.context=&actual};
    assert(!saturn_engine_begin(first,SATURN_ENGINE_ARENA_MIN,&cfg));
    static const uint8_t loop[]={0xaf,0xfe,0,9};
    assert(!saturn_engine_bootstrap(0,loop,sizeof loop,0x06001000u,0x06001000u));
    MappedMemoryWriteWordNocache(MSH2,0x05f80000u,0x8100);
    MappedMemoryWriteWordNocache(MSH2,0x05f800e0u,0x0020);
    MappedMemoryWriteWordNocache(MSH2,0x05f800f0u,0x0707);
    /* Distinct nonzero color per CRAM entry so the 8-bit sprite
     * composites visibly and each buffer byte maps to a unique
     * picture value. No entry uses bit 15 (direct-RGB marker). */
    for(unsigned i=0;i<1024u;i++)
        MappedMemoryWriteWordNocache(MSH2,0x05f00000u+2u*i,
            (uint16_t)(((i*0x111u)&0x7fffu)|1u));
    sprite(48,0x801f);
    struct picture pre[3];
    for(unsigned i=0;i<3;i++) {
        pre[i]=next_picture();
        assert(actual.width==320u && actual.height==224u);
    }
    /* Switch TVMR to 8-bit normal (1024x256, pixel size 1) and draw
     * again: the next VDP1 draw start latches the new geometry. */
    MappedMemoryWriteWordNocache(MSH2,0x05d00000u,1);
    sprite(160,0x83e0);
    /* Capture before sampling expectations, like picture_test: the
     * captured dispbuffer is then exactly what frame 0 re-renders. */
    int n=saturn_engine_capture_size();assert(n>0);
    uint8_t *state=malloc((size_t)n);assert(state);
    assert(saturn_engine_capture(state,(size_t)n)==n);
    /* OVID word 4 is the latched VDP1 mode; bit 0 set means 8-bit. */
    unsigned mode=word(state+payload(state,(size_t)n,"OVID")+16u);
    assert((mode&1u)==1u && (mode&3u)!=2u);
    struct picture want[4];
    for(unsigned i=0;i<4;i++) {
        want[i]=next_picture();
        assert(actual.width==320u && actual.height==224u);
    }
    /* Frame 0 is the lagged 16-bit picture (64 lit pixels); frames
     * 1..3 show the 8-bit sprite through CRAM and must be identical,
     * non-black, and different from the pre-switch picture. */
    assert(want[0].lit==64u && want[0].hash!=pre[0].hash);
    assert(want[1].lit>0u && want[1].hash==want[2].hash && want[2].hash==want[3].hash);
    /* Destroy the latched geometry and the retained buffers, then
     * require restore to reproduce all four frames byte for byte. */
    MappedMemoryWriteWordNocache(MSH2,0x05c00000u,0x8000);
    MappedMemoryWriteWordNocache(MSH2,0x05d00000u,0);
    MappedMemoryWriteWordNocache(MSH2,0x05d00004u,1);
    next_picture();next_picture();
    for(unsigned reopen=0;reopen<2;reopen++) {
        if(reopen)assert(!saturn_engine_begin(second,SATURN_ENGINE_ARENA_MIN,&cfg));
        unsigned saved=draws;
        assert(!saturn_engine_restore_native(state,(size_t)n) && saved==draws);
        for(unsigned i=0;i<4;i++) {
            struct picture got=next_picture();
            if(memcmp(&got,&want[i],sizeof got)) {
                fprintf(stderr,"mode-switch mismatch reopen=%u frame=%u hash %08x/%08x lit %u/%u\n",
                        reopen,i,got.hash,want[i].hash,got.lit,want[i].lit);
                abort();
            }
        }
        assert(!saturn_engine_end());
    }
    free(state);
    puts("Saturn VDP1 mid-game mode switch 16-bit to 8-bit replay passed in-session and relocated");
}
/* VDP2 mode and live CRAM/backscreen change after a picture is prepared.
 * Frame zero must preserve the old pending layers at the old resolution,
 * while subsequent frames use the newly requested high-resolution field.
 * Exercise the full compositor, not only the opaque sprite fast path. */
static void vdp2_pending_switch(void *first,void *second)
{
    struct saturn_engine_config cfg={.size=sizeof cfg,.bootstrap=1,.pal=1,
        .video=picture_out,.context=&actual,.cart_ram_mib=4};
    assert(!saturn_engine_begin(first,SATURN_ENGINE_ARENA_MIN,&cfg));
    static const uint8_t loop[]={0xaf,0xfe,0,9};
    assert(!saturn_engine_bootstrap(0,loop,sizeof loop,0x06001000u,0x06001000u));
    MappedMemoryWriteWordNocache(MSH2,0x05f80000u,0x8100);
    MappedMemoryWriteWordNocache(MSH2,0x05f800e0u,0x0020);
    MappedMemoryWriteWordNocache(MSH2,0x05f800f0u,0x0707);
    MappedMemoryWriteWordNocache(MSH2,0x05f800ecu,0x0040); /* CCCTL sprite colour calculation */
    MappedMemoryWriteWordNocache(MSH2,0x05f800aeu,0x2000); /* back screen word address */
    MappedMemoryWriteWordNocache(MSH2,0x05e04000u,0x03e0);
    sprite(48,0x801f);
    next_picture();next_picture();next_picture();
    /* The backing word and blend selection are no longer the values used
     * during preparation; the next prepared field uses the new geometry. */
    MappedMemoryWriteWordNocache(MSH2,0x05f80000u,0x81e3);
    MappedMemoryWriteWordNocache(MSH2,0x05f800ecu,0x0140);
    MappedMemoryWriteWordNocache(MSH2,0x05e04000u,0x7c00);
    int n=saturn_engine_capture_size();
    assert(n>0 && (unsigned)n<=16u*1024u*1024u);
    uint8_t *state=malloc(n);assert(state && saturn_engine_capture(state,n)==n);
    size_t titan=payload(state,n,"OTIT");
    assert(word(state+titan)==0 && (word(state+titan+8)&32u));
    /* Reject a syntactically valid CRC with the reserved shadow type
     * before changing even one byte in the healthy live state. */
    unsigned off=titan+SATURN_TITAN_FIXED_BYTES+4u;
    uint8_t old=state[off];state[off]=(old&0x9fu)|0x60u;
    saturn_state_seal(state,n);
    assert(saturn_engine_restore_native(state,n)==SATURN_ARGUMENT);
    state[off]=old;saturn_state_seal(state,n);
    uint8_t *unchanged=malloc(n);assert(unchanged);
    assert(saturn_engine_capture(unchanged,n)==n && !memcmp(state,unchanged,n));
    free(unchanged);
    struct picture want[5];
    for(unsigned i=0;i<5;i++) {
        want[i]=next_picture();
        assert(actual.width==(i?704u:320u) && actual.height==(i?512u:224u));
    }
    assert(want[0].hash!=want[1].hash);
    /* Confirm ACTUAL high-resolution pending state is below the bound,
     * not merely a large request whose previous picture was still small. */
    int high=saturn_engine_capture_size();
    assert(high>0 && (unsigned)high<=16u*1024u*1024u);
    uint8_t *high_state=malloc(high);
    assert(high_state && saturn_engine_capture(high_state,high)==high);
    size_t high_titan=payload(high_state,high,"OTIT");
    assert(word(high_state+high_titan)==0xe3u);
    /* Worst-size stress record: fill all six serialized layer planes at
     * the largest field extent with genuine pixel data from one plane.
     * This is a format/capacity roundtrip, not a graphics-mode claim.
     * The real compositor transition above remains an independent test. */
    uint32_t high_len=word(high_state+high_titan-4u),all_len=SATURN_TITAN_MAX_BYTES;
    assert(high_len>SATURN_TITAN_FIXED_BYTES&&high_len<=all_len);
    assert((high_len-SATURN_TITAN_FIXED_BYTES)%SATURN_TITAN_LAYER_MAX_BYTES==0);
    size_t max_n=(size_t)high-high_len+all_len;
    assert(max_n<=16u*1024u*1024u);
    uint8_t *max_state=malloc(max_n),*again=malloc(max_n);assert(max_state&&again);
    memcpy(max_state,high_state,high_titan+SATURN_TITAN_FIXED_BYTES);
    memcpy(max_state+high_titan-4,&all_len,4);
    uint32_t mask=63;memcpy(max_state+high_titan+8,&mask,4);
    for(unsigned layer=0;layer<6;layer++)
        memcpy(max_state+high_titan+SATURN_TITAN_FIXED_BYTES+(size_t)layer*SATURN_TITAN_LAYER_MAX_BYTES,
               high_state+high_titan+SATURN_TITAN_FIXED_BYTES,SATURN_TITAN_LAYER_MAX_BYTES);
    memcpy(max_state+high_titan+all_len,high_state+high_titan+high_len,(size_t)high-high_titan-high_len);
    saturn_state_seal(max_state,max_n);
    assert(!saturn_engine_restore_native(max_state,max_n));
    assert(saturn_engine_capture_size()==(int)max_n&&saturn_engine_capture(again,max_n)==(int)max_n);
    assert(!memcmp(max_state,again,max_n));
    printf("Saturn all six full Titan layer planes and 4 MiB cartridge exact capacity roundtrip: %zu bytes\n",max_n);
    free(max_state);free(again);free(high_state);
    for(unsigned reopen=0;reopen<2;reopen++) {
        if(reopen)assert(!saturn_engine_begin(second,SATURN_ENGINE_ARENA_MIN,&cfg));
        unsigned saved=draws;
        assert(!saturn_engine_restore_native(state,n) && saved==draws);
        for(unsigned i=0;i<5;i++) {
            struct picture got=next_picture();
            if(memcmp(&got,&want[i],sizeof got)) {
                fprintf(stderr,"VDP2 pending switch reopen=%u frame=%u hash %08x/%08x dimensions %ux%u/%ux%u\n",
                        reopen,i,got.hash,want[i].hash,got.width,got.height,want[i].width,want[i].height);
                abort();
            }
        }
        assert(!saturn_engine_end());
    }
    free(state);
    printf("Saturn VDP2 pending layers, full compositor, 320x224 -> 704x512 interlace replay passed; captures %d/%d bytes\n",n,high);
}
/* Program actual SH-2 interval-timer registers on both CPUs. A
 * disabled/mis-divided timer after restore fails both the exact counter
 * sequence and the independently queued masked interrupt. */
struct watchdog_observation {
    uint32_t counter[2],status[2],leftover[2],irq[2],ram[2];
};
static void watchdog_observe(struct watchdog_observation *o)
{
    memset(o,0,sizeof *o);
    for(unsigned i=0;i<2;i++) {
        const SH2_struct *sh=i?SSH2:MSH2;
        o->counter[i]=sh->onchip.WTCNT;o->status[i]=sh->onchip.WTCSR;
        o->leftover[i]=sh->wdt.leftover;
        for(unsigned j=0;j<sh->NumberOfInterrupts;j++)
            if(sh->interrupts[j].vector==0x50u+i) {
                assert(sh->interrupts[j].level==4);o->irq[i]++;
            }
        assert(!saturn_engine_read32(0x06008000u+i*4u,&o->ram[i]));
    }
}
static void watchdog_replay(void *first,void *second)
{
    struct saturn_engine_config cfg={.size=sizeof cfg,.bootstrap=1};
    assert(!saturn_engine_begin(first,SATURN_ENGINE_ARENA_MIN,&cfg));boot();
    for(unsigned i=0;i<2;i++) {
        SH2_struct *sh=i?SSH2:MSH2;
        MappedMemoryWriteWordNocache(sh,0xfffffee2u,0x0040u);
        MappedMemoryWriteWordNocache(sh,0xfffffee4u,(uint16_t)((0x50u+i)<<8));
        MappedMemoryWriteWordNocache(sh,0xfffffe80u,(uint16_t)(0x5a00u+(i*30u)));
        MappedMemoryWriteWordNocache(sh,0xfffffe80u,0xa527u);
        assert(sh->wdt.isenable==0x20 && sh->wdt.shift==13);
    }
    assert(!saturn_engine_frame());
    struct watchdog_observation initial,want[6],got;
    watchdog_observe(&initial);
    assert(initial.counter[0] && initial.counter[1]>initial.counter[0] &&
           !(initial.status[0]&0x80) && !(initial.status[1]&0x80));
    assert(initial.leftover[0] || initial.leftover[1]);
    int n=saturn_engine_capture_size();
    uint8_t *state=malloc(n);assert(state && saturn_engine_capture(state,n)==n);
    for(unsigned f=0;f<6;f++) {
        assert(!saturn_engine_frame());watchdog_observe(&want[f]);
    }
    assert(want[5].irq[0]==1 && want[5].irq[1]==1);
    assert((want[5].status[0]&0x80) && (want[5].status[1]&0x80));
    for(unsigned reopen=0;reopen<2;reopen++) {
        if(reopen)assert(!saturn_engine_begin(second,SATURN_ENGINE_ARENA_MIN,&cfg));
        else {
            MappedMemoryWriteWordNocache(MSH2,0xfffffe80u,0xa500u);
            MappedMemoryWriteWordNocache(SSH2,0xfffffe80u,0xa562u);
        }
        assert(!saturn_engine_restore_native(state,n));watchdog_observe(&got);
        assert(!memcmp(&got,&initial,sizeof got));
        for(unsigned f=0;f<6;f++) {
            assert(!saturn_engine_frame());watchdog_observe(&got);
            assert(!memcmp(&got,&want[f],sizeof got));
        }
        assert(!saturn_engine_end());
    }
    free(state);puts("Saturn dual SH-2 watchdog divider, fractional counter and pending IRQ replay passed");
}
int main(void)
{
    void *first,*second;
    assert(!saturn_stack_seed(0x6ba79100u));
    assert(!posix_memalign(&first,32,SATURN_ENGINE_ARENA_MIN));
    assert(!posix_memalign(&second,32,SATURN_ENGINE_ARENA_MIN));
    for(unsigned pal=0;pal<2;pal++)
        for(unsigned cart=0;cart<3;cart++)profile(pal,cart==2?4:cart,first,second);
    for(unsigned fields=0;fields<2;fields++)picture_test(fields,first,second);
    voices_all(first,second);
    vdp_mode_switch(first,second);
    vdp2_pending_switch(first,second);
    watchdog_replay(first,second);
    assert(delay_seen && (phases&13u)==13u);
    puts("Saturn SCU DSP delayed jump and SCSP banks, slots 0/31, attack/sustain/release replay passed");
    free(first);free(second);
    return 0;
}
