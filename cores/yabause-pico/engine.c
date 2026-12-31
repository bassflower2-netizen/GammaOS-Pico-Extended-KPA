/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "engine.h"
#include "yabause.h"
#include "sh2int.h"
#include "m68kcore.h"
#include "cdbase.h"
#include "cs2.h"
#include "memory.h"
#include "vidsoft.h"
#include "scsp.h"
#include "scspdsp.h"
#include "vdp2.h"
#include "cs0.h"
#include "scu.h"
#include "smpc.h"
#include "vdp1.h"
#include "state_io.h"
#include "state_envelope.h"
#include "state_crc.h"
#include "state_restore.h"
#include "state_cd.h"
#include "peripheral.h"
#include "libretro.h"
#include <string.h>
static struct saturn_engine_config host;
static unsigned admitted,busy,failed,frames;
static unsigned char *arena;
static size_t arena_bytes;
static int overlaps(const void *p,size_t n,const void *q,size_t m)
{
    uintptr_t a=(uintptr_t)p,b=(uintptr_t)q;
    return n>UINTPTR_MAX-a || m>UINTPTR_MAX-b || (a<b+m && b<a+n);
}
static int inside(const void *p,size_t n)
{
    uintptr_t a=(uintptr_t)p,b=(uintptr_t)arena;
    return a>=b && a-b<=arena_bytes && n<=arena_bytes-(a-b);
}
static bool environment(unsigned cmd,void *data)
{
    if(cmd==RETRO_ENVIRONMENT_SET_PIXEL_FORMAT)return data&&*(enum retro_pixel_format *)data==RETRO_PIXEL_FORMAT_RGB565;
    return false;
}
static void video(const void *pixels,unsigned w,unsigned h,size_t pitch)
{
    if(!admitted || saturn_bios_fault() || saturn_fat_cd_fault() || !pixels || !w || !h || w>704 || h>576 || pitch<(size_t)w*2u || pitch>1408u ||
       !inside(pixels,(size_t)h*pitch)) {failed=1;return;}
    if(host.video)host.video(host.context,pixels,w,h,pitch);
}
static size_t audio(const int16_t *samples,size_t n)
{
    if(!admitted || saturn_bios_fault() || saturn_fat_cd_fault() || !samples || n>4096 || !inside(samples,n*4u)){failed=1;return 0;}
    return host.audio?host.audio(host.context,samples,n):n;
}
static void poll(void) {}
static int16_t input(unsigned p,unsigned d,unsigned i,unsigned k)
{(void)p;(void)d;(void)i;(void)k;return 0;}
int saturn_engine_retained(void) {return (int)admitted;}
static int ready(void)
{
    if(!admitted || failed)return SATURN_ENGINE;
    struct saturn_arena_stats stats;saturn_arena_stats(&stats);
    if(stats.failed || saturn_bios_fault() || saturn_fat_cd_fault() || saturn_ticks_fault() || saturn_pad_fault() || saturn_backup_fault()){failed=1;return SATURN_ENGINE;}
    return 0;
}
/* No threads or native I/O handles exist in the admitted bootstrap profile.
 * Prepared backend destructors tolerate every partial allocation boundary.
 * OOM is recoverable; a broken allocation handle keeps admission parked. */
static int close_owned(void)
{
    struct saturn_arena_stats before;saturn_arena_stats(&before);
    if(before.failed&~SATURN_ARENA_OOM){failed=1;saturn_diagnostic_flush();busy=0;return SATURN_ENGINE;}
    YabauseDeInit();retro_deinit();
    struct saturn_arena_stats stats;saturn_arena_stats(&stats);
    if(stats.failed&~SATURN_ARENA_OOM){failed=1;saturn_diagnostic_flush();busy=0;return SATURN_ENGINE;}
    saturn_diagnostic_flush();saturn_diagnostic_release();
    saturn_noise_release();saturn_backup_release();saturn_pad_release();saturn_ticks_release();saturn_rtc_release();saturn_bios_release();saturn_fat_cd_release();saturn_arena_release();admitted=busy=failed=frames=0;
    arena=0;arena_bytes=0;memset(&host,0,sizeof host);return 0;
}
int saturn_engine_begin(void *memory,size_t bytes,const struct saturn_engine_config *cfg)
{
    if(admitted || busy)return SATURN_BUSY;
    if(!saturn_stack_ready())return SATURN_ARGUMENT;
    if(!memory || ((uintptr_t)memory&31u) || bytes<SATURN_ENGINE_ARENA_MIN || bytes>256u*1024u*1024u ||
       bytes>UINTPTR_MAX-(uintptr_t)memory || !cfg || cfg->size!=sizeof(*cfg) || cfg->pal>1 || cfg->bootstrap>1 ||
       (!cfg->bootstrap && !cfg->boot_rom) || cfg->rtc_unix_seconds>SATURN_RTC_MAX || cfg->pad_ports>3 ||
       (cfg->cart_ram_mib!=0 && cfg->cart_ram_mib!=1 && cfg->cart_ram_mib!=4) ||
       overlaps(memory,bytes,cfg,sizeof(*cfg)) || overlaps(memory,bytes,&host,sizeof(host)) ||
       (cfg->context && overlaps(memory,bytes,cfg->context,1)) ||
       cfg->disc || cfg->bios || (cfg->cd &&
       (((uintptr_t)cfg->cd%__alignof__(*cfg->cd)) ||
        overlaps(memory,bytes,cfg->cd,sizeof(*cfg->cd)) || !cfg->cd->media.data.file.v ||
        overlaps(memory,bytes,cfg->cd->media.data.file.v,sizeof(*cfg->cd->media.data.file.v)) ||
        (cfg->cd->media.data.file.v->ctx && overlaps(memory,bytes,cfg->cd->media.data.file.v->ctx,1)))))return SATURN_ARGUMENT;
    host=*cfg;
    if(saturn_arena_begin(memory,bytes))return SATURN_BUSY;
    admitted=busy=1;failed=frames=0;arena=memory;arena_bytes=bytes;
    if(saturn_fat_cd_bind(cfg->cd)) {
        saturn_arena_release();admitted=busy=0;arena=0;arena_bytes=0;
        memset(&host,0,sizeof host);return SATURN_ARGUMENT;
    }
    if(saturn_bios_bind(cfg->boot_rom,memory,bytes)) {
        saturn_fat_cd_release();saturn_arena_release();admitted=busy=0;arena=0;arena_bytes=0;
        memset(&host,0,sizeof host);return SATURN_ARGUMENT;
    }
    if(saturn_backup_bind(host.backup_ram,host.backup_bytes,memory,bytes)) {
        saturn_bios_release();saturn_fat_cd_release();saturn_arena_release();admitted=busy=0;arena=0;arena_bytes=0;
        memset(&host,0,sizeof host);return SATURN_ARGUMENT;
    }
    host.cd=0;host.boot_rom=0;host.backup_ram=0;host.backup_bytes=0; /* copied selections */
    saturn_rtc_begin(host.rtc_unix_seconds);
    saturn_pad_bind(host.context,host.digital_input,host.pad_ports);
    saturn_ticks_bind(host.context,host.monotonic_us);
    if(saturn_ticks_sample()) {
        /* No backend initialization has happened: release only our services. */
        saturn_backup_release();saturn_pad_release();saturn_ticks_release();saturn_rtc_release();saturn_bios_release();saturn_fat_cd_release();saturn_arena_release();
        admitted=busy=0;arena=0;arena_bytes=0;memset(&host,0,sizeof host);return SATURN_ENGINE;
    }
    retro_set_environment(environment);retro_set_video_refresh(video);
    retro_set_audio_sample_batch(audio);retro_set_input_poll(poll);retro_set_input_state(input);retro_init();
    yabauseinit_struct init;memset(&init,0,sizeof init);
    init.sh2coretype=SH2CORE_INTERPRETER;init.vidcoretype=VIDCORE_SOFT;
    init.percoretype=SATURN_PERCORE_OWNED;
    init.carttype=host.cart_ram_mib==1?CART_DRAM8MBIT:host.cart_ram_mib==4?CART_DRAM32MBIT:CART_NONE;
    init.sndcoretype=11; /* pinned frontend's actual SCSP PCM backend */
    init.m68kcoretype=M68KCORE_MUSASHI;init.cdcoretype=saturn_fat_cd_present()?SATURN_CDCORE_FAT:CDCORE_DUMMY;
    init.regionid=host.pal?12:1;init.videoformattype=(int)host.pal;
    init.clocksync=1;init.basetime=946684800u;
    init.biospath=saturn_bios_present()?SATURN_BIOS_TOKEN:0;init.cdpath=host.disc;
    init.buppath=saturn_backup_present()?SATURN_BACKUP_TOKEN:0;
    init.skip_load=(int)host.bootstrap;
    saturn_diagnostic_bind(host.context,host.diagnostic);
    saturn_noise_begin(host.noise_seed);
    int rc=YabauseInit(&init);
    /* Pacing belongs to the caller; native spin-waits cannot consume a
     * frame-entry clock snapshot. Disable both paths on every admission. */
    DisableAutoFrameSkip();SpeedThrottleDisable();
    /* skip_load intentionally returns before upstream's final renderer policy. */
    if(!rc && host.bootstrap) {
        VIDSoftSetVdp1ThreadEnable(0);VIDSoftSetNumLayerThreads(0);VIDSoftSetNumPriorityThreads(0);
        scsp_set_use_new(0);
    }
    struct saturn_arena_stats stats;saturn_arena_stats(&stats);
    if(rc || stats.failed || failed || saturn_bios_fault() || saturn_fat_cd_fault() || saturn_ticks_fault() || saturn_backup_fault()) {
        SaturnOwnedDiagnostic("Saturn core initialization failed");
        failed=1;(void)close_owned();return SATURN_ENGINE;
    }
    saturn_diagnostic_flush();busy=0;return 0;
}
int saturn_engine_bootstrap(unsigned cpu,const void *image,size_t bytes,uint32_t address,uint32_t pc)
{
    if(busy)return SATURN_BUSY;
    if(ready())return SATURN_ENGINE;
    if(!host.bootstrap || frames || cpu>1 || !image || !bytes || (bytes&1u) || (address&1u) || (pc&1u) ||
       address<0x06000000u || address>=0x06100000u || bytes>0x06100000u-address ||
       pc<address || pc-address>=bytes || overlaps(image,bytes,arena,arena_bytes))return SATURN_ARGUMENT;
    busy=1;const uint8_t *p=image;SH2_struct *sh=cpu?SSH2:MSH2;
    for(size_t i=0;i<bytes;i+=2)MappedMemoryWriteWordNocache(sh,address+(uint32_t)i,(uint16_t)((uint16_t)p[i]<<8|p[i+1]));
    SH2WriteNotify(address,(u32)bytes);
    sh2regs_struct regs;memset(&regs,0,sizeof regs);regs.PC=pc;regs.R[15]=0x060ff000u-(cpu*0x1000u);regs.SR.all=0xf0;
    SH2SetRegisters(sh,&regs);if(cpu)yabsys.IsSSH2Running=1;
    saturn_diagnostic_flush();busy=0;return 0;
}
int saturn_engine_read32(uint32_t address,uint32_t *out)
{
    if(busy)return SATURN_BUSY;
    if(ready())return SATURN_ENGINE;
    if(!out || ((uintptr_t)out&3u) || (address&3u) || address<0x06000000u || address>0x060ffffcu ||
       overlaps(out,sizeof(*out),arena,arena_bytes))return SATURN_ARGUMENT;
    busy=1;*out=MappedMemoryReadLongNocache(MSH2,address);saturn_diagnostic_flush();busy=0;return 0;
}
int saturn_engine_frame(void)
{
    if(busy)return SATURN_BUSY;
    if(ready())return SATURN_ENGINE;
    busy=1;
    if(saturn_ticks_sample()){failed=1;saturn_diagnostic_flush();busy=0;return SATURN_ENGINE;}
    if(saturn_pad_sample()){failed=1;saturn_diagnostic_flush();busy=0;return SATURN_ENGINE;}
    DisableAutoFrameSkip();SpeedThrottleDisable();
    int rc=YabauseExec();++frames;
    struct saturn_arena_stats stats;saturn_arena_stats(&stats);if(rc || stats.failed || saturn_bios_fault() || saturn_fat_cd_fault())failed=1;
    if(!failed){saturn_rtc_frame(yabsys.IsPal!=0);saturn_ticks_frame(yabsys.IsPal!=0);}
    saturn_diagnostic_flush();busy=0;return failed?SATURN_ENGINE:0;
}
/* Hardware reset from the already owned BIOS. No rebind, arena recycling,
 * quickload, stack re-seed or implicit backup publication is authorized. */
int saturn_engine_reset(void)
{
    if(busy)return SATURN_BUSY;
    if(ready())return SATURN_ENGINE;
    if(host.bootstrap||!saturn_bios_present())return SATURN_ARGUMENT;
    busy=1;
    struct saturn_arena_stats before,after;saturn_arena_stats(&before);
    uint8_t *backup=BupRam;int dirty=BupRamWritten;
    YabauseResetNoLoad();DisableAutoFrameSkip();SpeedThrottleDisable();
    saturn_arena_stats(&after);
    if(after.failed||after.used!=before.used||after.live!=before.live||BupRam!=backup||BupRamWritten!=dirty||
       saturn_bios_fault()||saturn_fat_cd_fault()||saturn_ticks_fault()||saturn_pad_fault()||saturn_backup_fault()) {
        failed=1;SaturnOwnedDiagnostic("Saturn retained reset failed");
    }
    saturn_diagnostic_flush();busy=0;return failed?SATURN_ENGINE:0;
}
/* These two globals belong to the selected non-threaded SCSP path in
 * the pinned core. Never copy the ScspInternal breakpoint callbacks. */
extern int saved_centicycles;
extern CDInterface SaturnFatCD;
extern u8 *vdp1frontframebuffer,*vdp1backframebuffer;
extern int SaturnTitanCapture(void **);
extern int SaturnTitanRestore(const void *);
extern unsigned SaturnVdp1Mode(void);
extern void SaturnVdp1RestoreMode(unsigned);
extern int SaturnAudioCapture(void **);
extern int SaturnAudioRestore(const void *);
extern void SaturnMusashiCapture(uint32_t *);
extern void SaturnMusashiRestore(const uint32_t *);
#define FB_BYTES 0x40000u
extern ScspInternal *ScspInternalVars;

static int machine_identity(struct saturn_state_restore_identity *id)
{
    uint32_t mib=host.cart_ram_mib,ram_bytes=mib*1024u*1024u;
    int type=mib==1?CART_DRAM8MBIT:mib==4?CART_DRAM32MBIT:CART_NONE;
    if(!inside(CartridgeArea,sizeof *CartridgeArea)||CartridgeArea->carttype!=type||
       (ram_bytes?!inside(CartridgeArea->dram,ram_bytes):CartridgeArea->dram!=0)||
       !inside(BupRam,SATURN_BACKUP_BYTES)||!inside(HighWram,0x100000)||
       !inside(LowWram,0x100000)||!inside(Cs2Area,sizeof *Cs2Area)||
       !inside(vdp1frontframebuffer,FB_BYTES)||!inside(vdp1backframebuffer,FB_BYTES)||
       !inside(dispbuffer,SATURN_DISPLAY_BYTES)||!inside(ScspInternalVars,sizeof *ScspInternalVars))return -1;
    *id=(struct saturn_state_restore_identity){
        .build_id=SATURN_STATE_BUILD_ID,.pal=host.pal,.cart_ram_mib=mib,
        .media_present=saturn_fat_cd_present(),.bios_present=saturn_bios_present(),
        .noise_seed=host.noise_seed,.bootstrap=host.bootstrap
    };
    if(id->media_present && (Cs2Area->cdi!=&SaturnFatCD ||
       saturn_fat_cd_identity(&id->media_fingerprint)))return -1;
    /* Bind the actual resident ROM, including after withdrawal of its
     * source volume. FNV-1a is a compatibility check, not authentication. */
    if(id->bios_present) {
        if(!inside(BiosRom,SATURN_BIOS_BYTES))return -1;
        uint64_t hash=UINT64_C(14695981039346656037);
        for(unsigned i=0;i<SATURN_BIOS_BYTES;i++)
            hash=(hash^BiosRom[i])*UINT64_C(1099511628211);
        id->bios_fingerprint=hash;
    }
    return 0;
}

/* Return each complete writer length, including its 12-byte header.
 * COUNT permits preflight against this build's actual ABI and options. */
static void save_components(void **target,int lengths[SATURN_STATE_CORE_CHUNKS])
{
    lengths[0]=CartSaveState(target);
    lengths[1]=Cs2SaveState(target);
    lengths[2]=SH2SaveState(MSH2,target);
    lengths[3]=SH2SaveState(SSH2,target);
    lengths[4]=SoundSaveState(target);
    lengths[5]=ScuSaveState(target);
    lengths[6]=SmpcSaveState(target);
    lengths[7]=Vdp1SaveState(target);
    lengths[8]=Vdp2SaveState(target);
}
/* In the selected legacy mixer the guest can program the SCSP DSP banks
 * through its 16-bit ports, but the newer effects pipeline does not run.
 * Capture register contents only, never the dsp_inf function table. */
static void capture_dsp(void **target)
{
    int off=MemStateWriteHeader(target,"ODSP",1);
    for(unsigned i=0;i<64;i++) {
        uint16_t v=dsp_inf.get_coef(i);
        MemStateWrite(&v,2,1,target);
    }
    for(unsigned i=0;i<32;i++) {
        uint16_t v=dsp_inf.get_madrs(i);
        MemStateWrite(&v,2,1,target);
    }
    for(unsigned i=0;i<128;i++) {
        uint64_t v=dsp_inf.get_mpro(i);
        MemStateWrite(&v,8,1,target);
    }
    MemStateFinishHeader(target,off);
}
static int capture(void *out,size_t cap)
{
    struct saturn_state_restore_identity id;
    if(machine_identity(&id))return SATURN_ENGINE;
    uint32_t mib=id.cart_ram_mib,ram_bytes=mib*1024u*1024u;
    uint32_t partition=255u;
    if(Cs2Area->datatranspartition) {
        for(unsigned i=0;i<MAX_SELECTORS;i++)
            if(Cs2Area->datatranspartition==&Cs2Area->partition[i])partition=i;
        if(partition==255u)return SATURN_ENGINE;
    }
    unsigned mode=out?SATURN_STATE_WRITE:SATURN_STATE_COUNT;
    if(saturn_state_begin(mode,out,cap))return SATURN_ARGUMENT;
    void *stream=out;void **target=out?&stream:0;
    static const char magic[8]="SATCAP04";uint32_t version=4,bits=sizeof(void *)*8u;
    MemStateWrite((void *)magic,1,8,target);MemStateWrite(&version,4,1,target);MemStateWrite(&bits,4,1,target);
    /* IDNT v1 payload: u32 build_id, u8 pal, u8 cart_ram_mib, u8 media_present,
     * u8 bios_present, u64 noise_seed @8, u64 fingerprint @16. No pointers. */
    int idnt_offset=MemStateWriteHeader(target,"IDNT",1);
    uint32_t build_id=SATURN_STATE_BUILD_ID,pal=host.pal;
    uint8_t flags[4]={(uint8_t)pal,(uint8_t)mib,(uint8_t)id.media_present,(uint8_t)id.bios_present};
    MemStateWrite(&build_id,4,1,target);MemStateWrite(flags,1,4,target);
    /* The host seed is only 32 bits. Write the widened value, never the
     * adjacent diagnostic callback or struct padding. */
    MemStateWrite(&id.noise_seed,8,1,target);MemStateWrite(&id.media_fingerprint,8,1,target);
    MemStateFinishHeader(target,idnt_offset);
    int lengths[SATURN_STATE_CORE_CHUNKS];
    save_components(target,lengths);
    /* Upstream CART stores type alone. Preserve the actual admitted native
     * RAM backing separately, with explicit selected size and no allocation. */
    int offset=MemStateWriteHeader(target,"CRAM",1);
    MemStateWrite(&mib,4,1,target);MemStateWrite(&ram_bytes,4,1,target);
    MemStateWrite(CartridgeArea->dram,1,ram_bytes,target);MemStateFinishHeader(target,offset);
    /* Owned service state is read without sampling callbacks, advancing clocks
     * or consuming noise. Never serialize host callback/context pointers. */
    uint64_t rtc_seconds,monotonic;uint32_t rtc_fraction,timing[3];
    saturn_rtc_capture(&rtc_seconds,&rtc_fraction);saturn_ticks_capture(&monotonic,timing);
    uint32_t noise=saturn_noise_capture(),ports=host.pad_ports;
    offset=MemStateWriteHeader(target,"ORTC",1);
    MemStateWrite(&rtc_seconds,8,1,target);MemStateWrite(&rtc_fraction,4,1,target);MemStateFinishHeader(target,offset);
    offset=MemStateWriteHeader(target,"OTIM",1);
    MemStateWrite(&monotonic,8,1,target);MemStateWrite(timing,4,3,target);MemStateFinishHeader(target,offset);
    offset=MemStateWriteHeader(target,"ONOI",1);
    MemStateWrite(&noise,4,1,target);MemStateFinishHeader(target,offset);
    offset=MemStateWriteHeader(target,"OPAD",1);
    MemStateWrite(&ports,4,1,target);
    PortData_struct *pad[]={&PORTDATA1,&PORTDATA2};
    for(unsigned i=0;i<2;i++) {
        MemStateWrite(&pad[i]->offset,4,1,target);MemStateWrite(&pad[i]->size,4,1,target);
        MemStateWrite(pad[i]->data,1,256,target);
    }
    MemStateFinishHeader(target,offset);
    uint32_t sys[SATURN_SYSTEM_WORDS]={
        [SYS_FRAMES]=frames,[SYS_BOOTSTRAP]=host.bootstrap,
        [SYS_CLOCK]=yabsys.CurSH2FreqType,[SYS_SH2_FRAC]=yabsys.SH2CycleFrac,
        [SYS_USEC_FRAC]=yabsys.UsecFrac,[SYS_VBLANK]=yabsys.VBlankLineCount,
        [SYS_CENTICYCLES]=saved_centicycles,[SYS_SCSP_LINE]=ScspInternalVars->scsptiming1,
        [SYS_SCSP_FRAC]=ScspInternalVars->scsptiming2,[SYS_CD_CYCLES]=Cs2Area->_periodiccycles,
        [SYS_DRIVE]=id.media_present?(unsigned)SaturnFatCD.GetStatus():0u,
        [SYS_CD_PARTITION]=partition,[SYS_BIOS_LO]=(uint32_t)id.bios_fingerprint,
        [SYS_MEDIA_MEASURED]=(uint32_t)saturn_fat_cd_measured(),
        [SYS_BIOS_HI]=(uint32_t)(id.bios_fingerprint>>32)
    };
    offset=MemStateWriteHeader(target,"OSYS",2);
    MemStateWrite(sys,4,SATURN_SYSTEM_WORDS,target);MemStateFinishHeader(target,offset);
    uint32_t video_flags[]={Vdp1External.disptoggle,Vdp1External.manualerase,
                            Vdp1External.manualchange,vdp2_is_odd_frame,SaturnVdp1Mode()};
    offset=MemStateWriteHeader(target,"OVID",2);
    MemStateWrite(video_flags,4,5,target);
    MemStateWrite(vdp1frontframebuffer,1,FB_BYTES,target);
    MemStateWrite(vdp1backframebuffer,1,FB_BYTES,target);
    MemStateWrite(Vdp2Lines,1,sizeof Vdp2Lines,target);
    MemStateWrite(cell_scroll_data,1,sizeof cell_scroll_data,target);
    MemStateWrite(dispbuffer,1,SATURN_DISPLAY_BYTES,target);
    MemStateFinishHeader(target,offset);
    offset=MemStateWriteHeader(target,"OTIT",1);
    if(SaturnTitanCapture(target)){saturn_state_end();return SATURN_ENGINE;}
    MemStateFinishHeader(target,offset);
    if(SaturnAudioCapture(target)<0){saturn_state_end();return SATURN_ENGINE;}
    uint32_t musashi[SATURN_MUSASHI_WORDS];
    SaturnMusashiCapture(musashi);
    offset=MemStateWriteHeader(target,"OM68",1);
    MemStateWrite(musashi,4,SATURN_MUSASHI_WORDS,target);MemStateFinishHeader(target,offset);
    if(saturn_cd_capture(target)){saturn_state_end();return SATURN_ENGINE;}
    capture_dsp(target);
    offset=MemStateWriteHeader(target,"WRAM",1);
    MemStateWrite(BupRam,1,SATURN_BACKUP_BYTES,target);MemStateWrite(HighWram,1,0x100000,target);MemStateWrite(LowWram,1,0x100000,target);
    MemStateFinishHeader(target,offset);
    uint32_t checksum=0;
    offset=MemStateWriteHeader(target,"ICRC",1);
    MemStateWrite(&checksum,4,1,target);MemStateFinishHeader(target,offset);
    int end=saturn_state_end();
    if(out && end>0 && (size_t)end==cap)saturn_state_seal(out,cap);
    return end;
}
int saturn_engine_capture_size(void)
{
    if(busy)return SATURN_BUSY;
    if(ready())return SATURN_ENGINE;
    busy=1;struct saturn_arena_stats before,after;saturn_arena_stats(&before);
    int bytes=capture(0,0);saturn_arena_stats(&after);
    if(after.failed||after.used!=before.used||after.live!=before.live||bytes<0){failed=1;bytes=SATURN_ENGINE;}
    saturn_diagnostic_flush();busy=0;return bytes;
}
int saturn_engine_capture(void *out,size_t cap)
{
    if(busy)return SATURN_BUSY;
    if(ready())return SATURN_ENGINE;
    if(!out||!cap||cap>SATURN_STATE_MAX||overlaps(out,cap,arena,arena_bytes)||overlaps(out,cap,&host,sizeof host))return SATURN_ARGUMENT;
    busy=1;struct saturn_arena_stats before,after;saturn_arena_stats(&before);
    int bytes=capture(0,0);
    saturn_arena_stats(&after);
    if(after.failed||after.used!=before.used||after.live!=before.live){failed=1;bytes=SATURN_ENGINE;}
    if(bytes>0&&(size_t)bytes>cap){saturn_diagnostic_flush();busy=0;return SATURN_ARGUMENT;}
    int written=bytes>0?capture(out,(size_t)bytes):-1;saturn_arena_stats(&after);
    if(bytes<0||written!=bytes||after.failed||after.used!=before.used||after.live!=before.live) {
        if(bytes>0)memset(out,0,(size_t)bytes);
        failed=1;written=SATURN_ENGINE;
    }
    saturn_diagnostic_flush();busy=0;return written;
}
int saturn_engine_measure_media(void)
{
    if(busy)return SATURN_BUSY;
    if(ready())return SATURN_ENGINE;
    if(!saturn_fat_cd_present())return SATURN_OK;
    busy=1;
    int rc=saturn_fat_cd_measure()?SATURN_IO:SATURN_OK;
    busy=0;return rc;
}
/* Internal same-build restore. The session worker supplies an immutable
 * capture from its reserved staging area. No external file is routed here. */
static uint32_t state_word(const uint8_t *p)
{
    uint32_t v;memcpy(&v,p,sizeof v);return v;
}
static int check_cpu(const uint8_t *p,size_t n,unsigned slave)
{
    size_t timer=slave+sizeof(sh2regs_struct)+sizeof(Onchip_struct);
    size_t count=timer+sizeof(MSH2->frc)+MAX_INTERRUPTS*sizeof(interrupt_struct);
    if(n<count+4u+21u || (slave && p[0]>1u) || p[n-21u]!=slave ||
       p[n-20u]>1u || p[n-1u]>1u || state_word(p+timer)>127u)return -1;
    unsigned irqs=state_word(p+count);
    if(irqs>MAX_INTERRUPTS)return -1;
    uint8_t seen[256]={0};
    unsigned previous=0;
    for(unsigned i=0;i<irqs;i++) {
        const uint8_t *e=p+timer+sizeof(MSH2->frc)+i*sizeof(interrupt_struct);
        unsigned vector=e[offsetof(interrupt_struct,vector)],level=e[offsetof(interrupt_struct,level)];
        if(seen[vector] || level>16u || level<previous)return -1;
        seen[vector]=1;previous=level;
    }
    const uint8_t *wdt=p+n-17u;
    uint32_t enabled=state_word(wdt),interval=state_word(wdt+4u),shift=state_word(wdt+12u);
    /* Register writes use raw masks 0x20/0x40, reset uses interval=1.
     * A later guest divider change need not clear an older remainder. */
    if((enabled!=0u && enabled!=0x20u) || (interval!=0u && interval!=1u && interval!=0x40u) ||
       state_word(wdt+8u)>8191u ||
       (shift!=1u && (shift<6u || shift>13u || shift==11u)))return -1;
    uint32_t divisor=state_word(p+timer+4u);
    return divisor==8u||divisor==32u||divisor==128u?0:-1;
}
static void restore_dsp(const uint8_t *p)
{
    for(unsigned i=0;i<64;i++,p+=2) {
        uint16_t v;memcpy(&v,p,2);dsp_inf.set_coef(v,i);
    }
    for(unsigned i=0;i<32;i++,p+=2) {
        uint16_t v;memcpy(&v,p,2);dsp_inf.set_madrs(v,i);
    }
    for(unsigned i=0;i<128;i++,p+=8) {
        uint64_t v;memcpy(&v,p,8);dsp_inf.set_mpro(v,i);
    }
}
static int check_scu(const uint8_t *p,size_t n)
{
    if(n!=sizeof(Scu)+sizeof(scudspregs_struct) ||
       state_word(p+offsetof(Scu,NumberOfInterrupts))>30u)return -1;
    /* The dispatch loop trusts the table blindly: duplicate vectors
     * would fire twice, and levels are 4-bit SH-2 IPR values (all
     * upstream senders use 0xC..0xF). DMA registers are deliberately
     * not bounded here: ScuDMA masks every field before use in the
     * pinned upstream, so raw register captures round-trip faithfully. */
    uint32_t NumberOfInterrupts=state_word(p+offsetof(Scu,NumberOfInterrupts));
    const uint8_t *ints=p+offsetof(Scu,interrupts);
    for(unsigned i=0;i<NumberOfInterrupts;i++) {
        const uint8_t *e=ints+i*sizeof(scuinterrupt_struct);
        if(e[offsetof(scuinterrupt_struct,level)]>15u)return -1;
        for(unsigned j=i+1;j<NumberOfInterrupts;j++)
            if(e[offsetof(scuinterrupt_struct,vector)]==
               ints[j*sizeof(scuinterrupt_struct)+
                    offsetof(scuinterrupt_struct,vector)])return -1;
    }
    const uint8_t *dsp=p+sizeof(Scu);
    uint32_t jump=state_word(dsp+offsetof(scudspregs_struct,jmpaddr));
    if((jump!=UINT32_MAX && jump>255u) ||
       state_word(dsp+offsetof(scudspregs_struct,delayed))>1u ||
       dsp[offsetof(scudspregs_struct,DataRamPage)]>=4u ||
       dsp[offsetof(scudspregs_struct,DataRamReadAddress)]>=64u)return -1;
    for(unsigned i=0;i<4;i++)
        if(dsp[offsetof(scudspregs_struct,CT)+i]>=64u)return -1;
    return 0;
}
static int check_sound(const uint8_t *p,size_t n)
{
    /* SCSP v2 without IMPROVED_SAVESTATES. 18 M68K words, registers,
     * RAM, 32 slots, then 9 global words, MIDI, timers, IRQ and stack. */
    const size_t regs=1u+18u*4u,slots=regs+0x1000u+0x80000u,global=slots+32u*30u;
    if(n!=global+9u*4u+11u+6u*4u+7u*4u+64u*4u ||
       p[0]>1u || state_word(p+1+16*4)>65535u)return -1;
    for(unsigned i=0;i<32;i++) {
        const uint8_t *v=p+slots+i*30u;
        /* ecnt indexes the 2048-entry envelope table with 10 fractional
         * bits. ecmp also admits the sentinel immediately past the end. */
        if(v[0]>1u || state_word(v+5)>=0x200000u || state_word(v+9)>4u ||
           state_word(v+13)>0x200000u || state_word(v+17)>3u || v[21]>4u)return -1;
        if(state_word(v+5)<0x1fffffu) {
            /* The little-endian port stores word A at (A xor 2). The
             * mixer fetches the current sample before advancing phase. */
            uint32_t mode=state_word(p+regs+i*32u),start=mode&0x7ffffu;
            uint32_t pos=state_word(v+1)>>10,loop=state_word(p+regs+i*32u+4u)>>16;
            if(mode&0x100000u) {
                if((pos^1u)>=0x80000u-start ||
                   ((mode&0x600000u) && ((loop|1u)>=0x80000u-start)))return -1;
            } else {
                uint32_t capacity=(0x80000u-(start&~1u))/2u;
                if(pos>=capacity || ((mode&0x600000u) && loop>=capacity))return -1;
            }
        }
    }
    const uint8_t *g=p+global;
    if(state_word(g)>1u || state_word(g+4)>15u || state_word(g+16)>=32u ||
       g[44]>4 || g[45]>4)return -1;
    for(unsigned i=0;i<3;i++)
        if(state_word(g+47u+8u*i+4u)>7u)return -1;
    return 0;
}
static int check_core(const uint8_t *data,const struct saturn_state_envelope *env)
{
    if(env->media_present && (!env->system[SYS_MEDIA_MEASURED] || !saturn_fat_cd_measured()))return -1;
    int lengths[SATURN_STATE_CORE_CHUNKS];
    if(saturn_state_begin(SATURN_STATE_COUNT,0,0))return -1;
    save_components(0,lengths);
    int total=saturn_state_end();
    if(total<0)return -1;
    for(unsigned i=0;i<SATURN_STATE_CORE_CHUNKS;i++)
        if(lengths[i]<12 || env->core[i].bytes!=(uint32_t)(lengths[i]-12))return -1;
    const struct saturn_core_chunk *c=env->core;
    if(env->video.bytes!=SATURN_VIDEO_MIN_BYTES+sizeof Vdp2Lines+sizeof cell_scroll_data ||
       (size_t)total!=env->cram_offset-c[0].offset ||
       state_word(data+c[0].offset)!=(uint32_t)CartridgeArea->carttype ||
       saturn_cd_check(data,env) ||
       check_cpu(data+c[2].offset,c[2].bytes,0) ||
       check_cpu(data+c[3].offset,c[3].bytes,1) ||
       check_sound(data+c[4].offset,c[4].bytes) ||
       check_scu(data+c[5].offset,c[5].bytes))return -1;
    const uint8_t *vdp=data+c[8].offset;
    uint32_t colormode=state_word(vdp+sizeof(Vdp2)+0x80000u+0x1000u);
    uint16_t ramctl;memcpy(&ramctl,vdp+offsetof(Vdp2,RAMCTL),2);
    if(colormode!=((ramctl>>12)&3u))return -1;
    /* SMPC v3 writes 48 register bytes before its internal pad caches. */
    const uint8_t *smpc=data+c[6].offset+48u;
    for(unsigned i=0;i<2;i++) {
        const uint8_t *rec=smpc+(i?offsetof(SmpcInternal,port2):offsetof(SmpcInternal,port1));
        uint32_t size=state_word(rec+4);
        if(size>256u || state_word(rec)>size)return -1;
    }
    return 0;
}
static int apply_core(const uint8_t *data,const struct saturn_state_envelope *env,int short_vdp2)
{
    for(unsigned i=0;i<SATURN_STATE_CORE_CHUNKS;i++) {
        const struct saturn_core_chunk *c=&env->core[i];
        const void *p=data+c->offset;
        int n=(int)c->bytes,v=(int)c->version,rc=-1;
        /* Give each reader only its own payload. A short read can never
         * consume the next header, even if a future pinned loader changes. */
        /* Native fault probe: truncate the *reader*, after preflight and
         * earlier component writes, without changing the saved bytes. */
        size_t limit=c->bytes-(short_vdp2 && i==8);
        if(saturn_state_begin(SATURN_STATE_READ,(void *)p,limit))return -1;
        switch(i) {
        case 0:rc=CartLoadState(p,v,n);break;
        case 1:rc=Cs2LoadState(p,v,n);break;
        case 2:rc=SH2LoadState(MSH2,p,v,n);break;
        case 3:rc=SH2LoadState(SSH2,p,v,n);break;
        case 4:rc=SoundLoadState(p,v,n);break;
        case 5:rc=ScuLoadState(p,v,n);break;
        case 6:rc=SmpcLoadState(p,v,n);break;
        case 7:rc=Vdp1LoadState(p,v,n);break;
        case 8:rc=Vdp2LoadState(p,v,n);break;
        }
        if(saturn_state_end()!=n || rc!=n)return -1;
    }
    const uint32_t *s=env->system;
    SaturnMusashiRestore(env->musashi);
    YabauseChangeTiming((int)s[SYS_CLOCK]);
    yabsys.SH2CycleFrac=s[SYS_SH2_FRAC];yabsys.UsecFrac=s[SYS_USEC_FRAC];
    yabsys.VBlankLineCount=(int)s[SYS_VBLANK];saved_centicycles=(int)s[SYS_CENTICYCLES];
    ScspInternalVars->scsptiming1=s[SYS_SCSP_LINE];ScspInternalVars->scsptiming2=s[SYS_SCSP_FRAC];
    if(env->media_present)SaturnFatCD.SetStatus((int)s[SYS_DRIVE]);
    saturn_cd_apply(data,env);
    restore_dsp(data+env->dsp_offset);
    frames=s[SYS_FRAMES];
    const uint8_t *audio=data+env->audio.offset;
    if(saturn_state_begin(SATURN_STATE_READ,(void *)audio,env->audio.bytes))return -1;
    int rc=SaturnAudioRestore(audio);
    if(saturn_state_end()!=(int)env->audio.bytes || rc)return -1;
    const uint8_t *video=data+env->video.offset;
    Vdp1External.disptoggle=state_word(video);
    Vdp1External.manualerase=state_word(video+4);
    Vdp1External.manualchange=state_word(video+8);
    vdp2_is_odd_frame=state_word(video+12);
    SaturnVdp1RestoreMode(state_word(video+16));video+=20;
    memcpy(vdp1frontframebuffer,video,FB_BYTES);video+=FB_BYTES;
    memcpy(vdp1backframebuffer,video,FB_BYTES);video+=FB_BYTES;
    memcpy(Vdp2Lines,video,sizeof Vdp2Lines);video+=sizeof Vdp2Lines;
    memcpy(cell_scroll_data,video,sizeof cell_scroll_data);video+=sizeof cell_scroll_data;
    /* Titan only redraws the current field in double-density mode. */
    memcpy(dispbuffer,video,SATURN_DISPLAY_BYTES);
    /* Restore the exact pending layers instead of deriving them from
     * newer VDP registers, RAM and latched mode. TitanRender will still
     * use live compositing registers normally at the next VBlankIN. */
    const uint8_t *titan=data+env->titan.offset;
    if(saturn_state_begin(SATURN_STATE_READ,(void *)titan,env->titan.bytes))return -1;
    rc=SaturnTitanRestore(titan);
    if(saturn_state_end()!=(int)env->titan.bytes || rc)return -1;
    const uint8_t *ram=data+env->wram_offset;
    if(env->cram_mib)memcpy(CartridgeArea->dram,data+env->cram_offset+8u,env->cram_mib*0x100000u);
    /* Preserve pending writes. Changed backup bytes require explicit flush
     * through the existing owner. No persistence callback during import. */
    if(memcmp(BupRam,ram,SATURN_BACKUP_BYTES))BupRamWritten=1;
    memcpy(BupRam,ram,SATURN_BACKUP_BYTES);
    memcpy(HighWram,ram+SATURN_BACKUP_BYTES,0x100000);
    memcpy(LowWram,ram+SATURN_BACKUP_BYTES+0x100000,0x100000);
    SH2WriteNotify(0x06000000u,0x100000);SH2WriteNotify(0x00200000u,0x100000);
    DisableAutoFrameSkip();SpeedThrottleDisable();
    return 0;
}
static int restore_native(const uint8_t *data,size_t size,int short_vdp2)
{
    if(busy)return SATURN_BUSY;
    if(ready())return SATURN_ENGINE;
    if(!data||!size||size>SATURN_STATE_MAX||overlaps(data,size,arena,arena_bytes)||
       overlaps(data,size,&host,sizeof host))return SATURN_ARGUMENT;
    busy=1;
    struct saturn_arena_stats before,after;saturn_arena_stats(&before);
    struct saturn_state_envelope env;
    struct saturn_state_restore_identity id;
    int result=SATURN_ARGUMENT;
    if(!machine_identity(&id) &&
       !saturn_state_envelope_validate(data,size,&env) && !check_core(data,&env)) {
        /* The owned service call checks all bindings before its first
         * setter. From that boundary on, any error parks the guest. */
        int rc=saturn_state_restore(data,size,&id);
        if(rc==SATURN_RESTORE_SERVICE)failed=1;
        if(!rc) {
            if(apply_core(data,&env,short_vdp2))failed=1;
            else result=SATURN_OK;
        }
    }
    saturn_arena_stats(&after);
    if(after.failed||after.used!=before.used||after.live!=before.live||ready())failed=1;
    if(failed){SaturnOwnedDiagnostic("Saturn component restore failed");result=SATURN_ENGINE;}
    saturn_diagnostic_flush();busy=0;return result;
}
int saturn_engine_restore_capture(const uint8_t *data,size_t size)
{return restore_native(data,size,0);}
#ifdef SATURN_ARENA_TESTING
int saturn_engine_restore_native(const uint8_t *data,size_t size)
{return saturn_engine_restore_capture(data,size);}
int saturn_engine_restore_short_read_test(const uint8_t *data,size_t size)
{return restore_native(data,size,1);}
#endif
static int backup_ready(void)
{
    struct saturn_arena_stats stats;saturn_arena_stats(&stats);
    return admitted && !(stats.failed&~SATURN_ARENA_OOM) && BupRam && inside(BupRam,SATURN_BACKUP_BYTES);
}
static int backup_flush_owned(void)
{
    if(!backup_ready())return SATURN_ENGINE;
    if(!BupRamWritten)return 0;
    if(!host.save_backup)return SATURN_DIRTY;
    if(host.save_backup(host.context,BupRam,SATURN_BACKUP_BYTES))return SATURN_IO;
    BupRamWritten=0;return 0;
}
int saturn_engine_backup_dirty(void)
{
    if(busy)return SATURN_BUSY;
    return backup_ready()?(BupRamWritten!=0):SATURN_ENGINE;
}
int saturn_engine_backup_copy(void *out,size_t bytes)
{
    if(busy)return SATURN_BUSY;
    if(!backup_ready())return SATURN_ENGINE;
    if(!out || bytes!=SATURN_BACKUP_BYTES || overlaps(out,bytes,arena,arena_bytes) ||
       overlaps(out,bytes,&host,sizeof host))return SATURN_ARGUMENT;
    busy=1;memcpy(out,BupRam,bytes);saturn_diagnostic_flush();busy=0;return 0;
}
int saturn_engine_backup_flush(void)
{
    if(busy)return SATURN_BUSY;
    if(!admitted)return SATURN_ENGINE;
    busy=1;int rc=backup_flush_owned();saturn_diagnostic_flush();busy=0;return rc;
}
int saturn_engine_end(void)
{
    if(busy)return SATURN_BUSY;
    if(!admitted)return SATURN_ENGINE;
    busy=1;int rc=backup_flush_owned();if(rc){saturn_diagnostic_flush();busy=0;return rc;}return close_owned();
}
int saturn_engine_end_discard_backup(void)
{
    if(busy)return SATURN_BUSY;
    if(!admitted)return SATURN_ENGINE;
    busy=1;return close_owned();
}
int saturn_engine_cd_read(uint32_t lba,void *out,size_t bytes)
{
    if(busy)return SATURN_BUSY;
    if(ready())return SATURN_ENGINE;
    if(!host.bootstrap || frames || !saturn_fat_cd_lba(lba) || !out || bytes!=SATURN_CD_DATA_BYTES ||
       overlaps(out,bytes,arena,arena_bytes) || !saturn_fat_cd_disjoint(out,bytes))return SATURN_ARGUMENT;
    memset(out,0,bytes);busy=1;
    if(!Cs2Area || Cs2Area->getsectsize!=SATURN_CD_DATA_BYTES){failed=1;saturn_diagnostic_flush();busy=0;return SATURN_ENGINE;}
    Cs2Area->outconcddev=Cs2Area->filter;Cs2Area->outconcddevnum=0;
    partition_struct *p=Cs2ReadUnFilteredSector(lba+150u);
    if(!p || !p->numblocks || saturn_fat_cd_fault()){failed=1;saturn_diagnostic_flush();busy=0;return SATURN_ENGINE;}
    unsigned last=p->numblocks-1u;block_struct *block=p->block[last];
    if(!block || block->size!=SATURN_CD_DATA_BYTES){failed=1;saturn_diagnostic_flush();busy=0;return SATURN_ENGINE;}
    memcpy(out,block->data,bytes);p->size-=block->size;Cs2FreeBlock(block);
    p->block[last]=0;p->blocknum[last]=0xff;Cs2SortBlocks(p);--p->numblocks;saturn_diagnostic_flush();busy=0;return 0;
}
int saturn_engine_cd_audio(uint32_t lba)
{
    if(busy)return SATURN_BUSY;
    if(ready())return SATURN_ENGINE;
    if(!host.bootstrap || frames || !saturn_fat_cd_audio_lba(lba))return SATURN_ARGUMENT;
    busy=1;
    if(!Cs2Area){failed=1;saturn_diagnostic_flush();busy=0;return SATURN_ENGINE;}
    Cs2Area->outconcddev=Cs2Area->filter;Cs2Area->outconcddevnum=0;
    partition_struct *p=0;int rc=Cs2ReadFilteredSector(lba+150u,&p);
    if(rc || p || saturn_fat_cd_fault())failed=1;
    saturn_diagnostic_flush();busy=0;return failed?SATURN_ENGINE:0;
}
