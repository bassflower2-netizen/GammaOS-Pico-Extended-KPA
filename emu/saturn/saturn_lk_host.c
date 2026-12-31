/* SPDX-License-Identifier: GPL-2.0-or-later; KPA services around the worker. */
#include "saturn_lk_host.h"
#include "saturn_worker.h"
#include "../gba/card_writer.h"
#include <kernel/thread.h>
#include <string.h>
extern void mtk_wdt_restart(void);
extern unsigned gpt4_get_current_tick(void);
extern void ayaneo_genesis_show_frame(const unsigned short *,unsigned,unsigned,unsigned);
extern void ayaneo_snes_audio_submit(const short *,unsigned,unsigned);
extern void ayaneo_menu_audio_silence(void),ayaneo_gbc_audio_pause(int);
extern void ayaneo_snes_rsz_restore(void);
extern unsigned ayaneo_dsi_vfp_for_fps(unsigned),ayaneo_dsi_default_vfp(void);
extern void ayaneo_dsi_set_vfp(unsigned);
extern volatile int g_genesis_aspect,g_genesis_filter;
extern volatile unsigned g_genesis_aspect_x1000;
static struct {
    unsigned busy,prepared,paused,fault,ports,clock_ready;
    uint16_t pads[2];uint32_t last_tick;uint64_t elapsed;
    int old_aspect,old_filter;unsigned old_ratio;
    void *user_context,*prepare_context;
    int (*save)(void *,const uint8_t *,size_t);
    void (*diagnostic)(void *,const struct saturn_diagnostic *);
    int (*prepare)(void *);void (*finish)(void *);
    int (*clock)(void *,uint64_t *);int (*input)(void *,uint16_t [2]);
} host;
static int lock(void)
{enter_critical_section();if(host.busy){exit_critical_section();return -2;}host.busy=1;exit_critical_section();return 0;}
static int unlock(int rc)
{enter_critical_section();host.busy=0;exit_critical_section();return rc;}
static int span(const void *p,size_t n)
{return p&&n<=((uintptr_t)-1)-(uintptr_t)p;}
static int outside(const void *p,size_t n)
{return span(p,n)&&((uintptr_t)p>=(uintptr_t)&host+sizeof host || (uintptr_t)&host>=(uintptr_t)p+n);}
static int add(struct saturn_session_request *q,const void *p,size_t n)
{
    if(!p)return 0;
    if(q->live_count>=SATURN_SESSION_LIVE_MAX||!outside(p,n))return -1;
    q->live[q->live_count++]=(struct saturn_kpa_range){p,n};return 0;
}
static void video(void *context,const uint16_t *p,unsigned w,unsigned h,size_t pitch)
{
    (void)context;if(!host.prepared)return;
    if(!w||!h||w>704||h>576||pitch<(size_t)w*2||pitch>1408||(pitch&1u)||
       ((uintptr_t)p&1u)||!span(p,(size_t)(h-1u)*pitch+(size_t)w*2)) {host.fault=1;return;}
    ayaneo_genesis_show_frame(p,w,h,(unsigned)(pitch/2));
}
static size_t audio(void *context,const int16_t *p,size_t n)
{
    (void)context;
    if(n>4096 || (n&&(!span(p,n*4)||((uintptr_t)p&1u)))) {host.fault=1;return 0;}
    if(n&&host.prepared&&!host.paused)ayaneo_snes_audio_submit(p,(unsigned)n,44100);
    return n;
}
static int ticks(void *context,uint64_t *out)
{
    (void)context;mtk_wdt_restart();
    if(host.clock)return host.clock(host.user_context,out);
    uint32_t now=gpt4_get_current_tick();
    if(!host.clock_ready){host.clock_ready=1;host.last_tick=now;host.elapsed=0;}
    else {host.elapsed+=(uint32_t)(now-host.last_tick);host.last_tick=now;}
    *out=host.elapsed/13u;return 0;
}
static int input(void *context,uint16_t pads[2])
{(void)context;if(host.input)return host.input(host.user_context,pads);pads[0]=host.pads[0];pads[1]=host.pads[1];return 0;}
static int save(void *context,const uint8_t *p,size_t n)
{(void)context;return host.save?host.save(host.user_context,p,n):-1;}
static void diagnostic(void *context,const struct saturn_diagnostic *message)
{(void)context;if(host.diagnostic)host.diagnostic(host.user_context,message);}
static int prepare_slots(void *context)
{(void)context;mtk_wdt_restart();card_writer_flush();return card_writer_pending()?-1:0;}
static int prepare(void *context)
{
    if(prepare_slots(context))return -1;
    return host.prepare?host.prepare(host.prepare_context):0;
}
static void finish(void *context)
{
    (void)context;
    enter_critical_section();unsigned was_busy=host.busy;host.busy=1;exit_critical_section();
    if(host.prepared) {
        ayaneo_menu_audio_silence();g_genesis_aspect=host.old_aspect;g_genesis_filter=host.old_filter;
        g_genesis_aspect_x1000=host.old_ratio;ayaneo_snes_rsz_restore();
        ayaneo_dsi_set_vfp(ayaneo_dsi_default_vfp());
    }
    if(host.finish)host.finish(host.user_context);
    host.prepared=host.paused=host.fault=host.clock_ready=0;host.pads[0]=host.pads[1]=0;
    host.save=0;host.diagnostic=0;host.prepare=0;host.finish=0;host.clock=0;host.input=0;host.user_context=host.prepare_context=0;
    if(!was_busy){enter_critical_section();host.busy=0;exit_critical_section();}
}
static int begin(const struct saturn_session_request *selected,unsigned from_card)
{
    if(lock())return -2;
    if(host.prepared)return unlock(-2);
    int held=saturn_worker_retained();if(held)return unlock(held<0?held:-2);
    if(!outside(selected,sizeof *selected)||(uintptr_t)selected%__alignof__(*selected))return unlock(-1);
    struct saturn_session_request q=*selected;
    if((from_card&&q.image_identity)||q.live_count>SATURN_SESSION_LIVE_MAX)return unlock(-1);
    if(add(&q,q.config.context,1)||add(&q,q.prepare_context,1)||
       add(&q,(const void *)(uintptr_t)q.config.save_backup,1)||
       add(&q,(const void *)(uintptr_t)q.config.diagnostic,1)||
       add(&q,(const void *)(uintptr_t)q.prepare,1)||add(&q,(const void *)(uintptr_t)q.finish,1)||
       add(&q,(const void *)(uintptr_t)q.config.monotonic_us,1)||add(&q,(const void *)(uintptr_t)q.config.digital_input,1))return unlock(-1);
    host.user_context=q.config.context;host.prepare_context=q.prepare_context;
    host.save=q.config.save_backup;host.diagnostic=q.config.diagnostic;host.prepare=q.prepare;host.finish=q.finish;
    host.clock=q.config.monotonic_us;host.input=q.config.digital_input;
    host.ports=q.config.pad_ports;host.pads[0]=host.pads[1]=0;host.fault=host.paused=host.clock_ready=0;
    q.config.context=&host;q.config.video=video;q.config.audio=audio;q.config.monotonic_us=ticks;
    q.config.digital_input=input;q.config.save_backup=host.save?save:0;q.config.diagnostic=host.diagnostic?diagnostic:0;
    q.prepare=prepare;q.prepare_slots=prepare_slots;q.prepare_context=&host;q.finish=finish;
    int rc=from_card?saturn_worker_begin_card(&q):saturn_worker_begin(&q);
    if(!rc) {
        host.old_aspect=g_genesis_aspect;host.old_filter=g_genesis_filter;host.old_ratio=g_genesis_aspect_x1000;
        g_genesis_aspect=1;g_genesis_filter=0;g_genesis_aspect_x1000=1333;host.prepared=1;
        ayaneo_dsi_set_vfp(ayaneo_dsi_vfp_for_fps(q.config.flags&SATURN_LK_PAL?50000:60000));ayaneo_gbc_audio_pause(0);
    } else if(!saturn_worker_retained()) {
        host.save=0;host.diagnostic=0;host.prepare=0;host.finish=0;host.clock=0;host.input=0;
        host.user_context=host.prepare_context=0;
    }
    return unlock(rc);
}
int saturn_lk_begin(const struct saturn_session_request *q) {return begin(q,0);}
int saturn_lk_begin_card(const struct saturn_session_request *q) {return begin(q,1);}
int saturn_lk_frame(uint16_t a,uint16_t b)
{
    if(lock())return -2;
    if(!host.prepared)return unlock(-1);
    if(host.paused)return unlock(-2);
    if(host.fault)return unlock(-3);
    if(((a|b)&~SATURN_PAD_ALL)||(!(host.ports&1u)&&a)||(!(host.ports&2u)&&b))return unlock(-1);
    host.pads[0]=a;host.pads[1]=b;int rc=saturn_worker_frame();
    if(rc||host.fault){host.fault=1;ayaneo_menu_audio_silence();if(!rc)rc=-3;}
    return unlock(rc);
}
int saturn_lk_reset(void)
{
    if(lock())return -2;
    if(!host.prepared)return unlock(-1);
    if(host.fault)return unlock(-3);
    if(!host.paused)return unlock(-2);
    ayaneo_menu_audio_silence();int rc=saturn_worker_reset();
    if(rc== -3)host.fault=1;
    return unlock(rc);
}
static int capture(void *out,size_t bytes,unsigned measure)
{
    if(lock())return -2;
    if(!host.prepared)return unlock(-1);
    if(host.fault)return unlock(-3);
    if(!host.paused)return unlock(-2);
    if(!measure&&(!bytes||bytes>SATURN_LK_CAPTURE_MAX||!outside(out,bytes)))return unlock(-1);
    int rc=measure?saturn_worker_capture_size():saturn_worker_capture(out,bytes);
    if(rc== -3)host.fault=1;
    return unlock(rc);
}
int saturn_lk_capture_size(void) {return capture(0,0,1);}
int saturn_lk_capture(void *out,size_t bytes) {return capture(out,bytes,0);}
static int checkpoint(unsigned restore)
{
    if(lock())return -2;
    if(!host.prepared)return unlock(-1);
    if(host.fault)return unlock(-3);
    if(!host.paused)return unlock(-2);
    int rc=restore?saturn_worker_rollback():saturn_worker_checkpoint();
    if(rc==-3)host.fault=1;
    return unlock(rc);
}
int saturn_lk_checkpoint(void) {return checkpoint(0);}
int saturn_lk_rollback(void) {return checkpoint(1);}
static int slot(unsigned index,unsigned load)
{
    if(lock())return -2;
    if(!host.prepared)return unlock(-1);
    if(host.fault)return unlock(-3);
    if(!host.paused)return unlock(-2);
    int rc=load?saturn_worker_load_slot(index):saturn_worker_save_slot(index);
    if(rc==-3)host.fault=1;
    return unlock(rc);
}
int saturn_lk_save_slot(unsigned index) {return slot(index,0);}
int saturn_lk_load_slot(unsigned index) {return slot(index,1);}
int saturn_lk_pause(uint32_t on)
{
    if(lock())return -2;
    if(!host.prepared||on>1)return unlock(-1);
    host.paused=on;if(on)ayaneo_menu_audio_silence();else ayaneo_gbc_audio_pause(0);
    return unlock(0);
}
int saturn_lk_retained(void) {if(lock())return -2;return unlock(saturn_worker_retained());}
int saturn_lk_backup_dirty(void) {if(lock())return -2;return unlock(saturn_worker_backup_dirty());}
int saturn_lk_backup_copy(void *p,size_t n) {if(lock())return -2;if(!outside(p,n))return unlock(-1);return unlock(saturn_worker_backup_copy(p,n));}
int saturn_lk_backup_flush(void) {if(lock())return -2;return unlock(saturn_worker_backup_flush());}
int saturn_lk_read32(uint32_t a,uint32_t *p) {if(lock())return -2;if(!outside(p,sizeof *p))return unlock(-1);return unlock(saturn_worker_read32(a,p));}
int saturn_lk_end(uint32_t discard) {if(lock())return -2;return unlock(saturn_worker_end(discard));}
