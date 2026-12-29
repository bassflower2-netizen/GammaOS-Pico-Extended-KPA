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
#include "vdp2.h"
#include "cs0.h"
#include "scu.h"
#include "smpc.h"
#include "vdp1.h"
#include "state_io.h"
#include "state_envelope.h"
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
/* SATCAP04 component capture with IDNT build/media binding. Restore is
 * still staged: the envelope pre-validator (state_envelope.c) checks the
 * bytes before any import phase may apply owned-service restore setters. */
static int capture(void *out,size_t cap)
{
    uint32_t mib=host.cart_ram_mib,ram_bytes=mib*1024u*1024u;
    int type=mib==1?CART_DRAM8MBIT:mib==4?CART_DRAM32MBIT:CART_NONE;
    if(!inside(CartridgeArea,sizeof *CartridgeArea)||CartridgeArea->carttype!=type||
       (ram_bytes?!inside(CartridgeArea->dram,ram_bytes):CartridgeArea->dram!=0))return SATURN_ENGINE;
    /* Identity binding is read before any state output so a present-but-
     * unidentifiable medium aborts cleanly instead of emitting half a
     * capture. Fingerprint covers scalar geometry only (fat_cd.c). */
    unsigned media_present=(unsigned)saturn_fat_cd_present();
    uint64_t fingerprint=0;
    if(media_present && saturn_fat_cd_identity(&fingerprint))return SATURN_ENGINE;
    if(!media_present)fingerprint=0;
    unsigned bios_present=(unsigned)saturn_bios_present();
    unsigned mode=out?SATURN_STATE_WRITE:SATURN_STATE_COUNT;
    if(saturn_state_begin(mode,out,cap))return SATURN_ARGUMENT;
    void *stream=out;void **target=out?&stream:0;
    static const char magic[8]="SATCAP04";uint32_t version=4,bits=sizeof(void *)*8u;
    MemStateWrite((void *)magic,1,8,target);MemStateWrite(&version,4,1,target);MemStateWrite(&bits,4,1,target);
    /* IDNT v1 payload: u32 build_id, u8 pal, u8 cart_ram_mib, u8 media_present,
     * u8 bios_present, u64 noise_seed @8, u64 fingerprint @16. No pointers. */
    int idnt_offset=MemStateWriteHeader(target,"IDNT",1);
    uint32_t build_id=SATURN_STATE_BUILD_ID,pal=host.pal;
    uint8_t flags[4]={(uint8_t)pal,(uint8_t)mib,(uint8_t)media_present,(uint8_t)bios_present};
    MemStateWrite(&build_id,4,1,target);MemStateWrite(flags,1,4,target);
    MemStateWrite(&host.noise_seed,8,1,target);MemStateWrite(&fingerprint,8,1,target);
    MemStateFinishHeader(target,idnt_offset);
    CartSaveState(target);Cs2SaveState(target);SH2SaveState(MSH2,target);SH2SaveState(SSH2,target);
    SoundSaveState(target);ScuSaveState(target);SmpcSaveState(target);Vdp1SaveState(target);Vdp2SaveState(target);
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
    offset=MemStateWriteHeader(target,"WRAM",1);
    MemStateWrite(BupRam,1,SATURN_BACKUP_BYTES,target);MemStateWrite(HighWram,1,0x100000,target);MemStateWrite(LowWram,1,0x100000,target);
    MemStateFinishHeader(target,offset);return saturn_state_end();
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
