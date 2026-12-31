/* SPDX-License-Identifier: GPL-2.0-or-later; service boundary fault contracts.
 * Real adapter; deterministic worker/hardware boundary for malformed AV and
 * default GPT4 wrap/input snapshots. Real engine/worker run separately. */
#include "../../emu/saturn/saturn_lk_host.h"
#include "../../emu/saturn/saturn_worker.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static struct saturn_session_request captured;
static unsigned held,critical,frames,shows,sounds,flushes,pending,prepares,finishes,mode,fail_close;
static unsigned vfp,restores,clock_samples;static uint32_t raw_tick;static uint64_t previous_time;
static int user;static unsigned reset_failure,capture_failure,captures,staged;
static uint16_t pixels[704*576];static int16_t samples[32];static uint8_t backup[65536];
static const void *borrowed;
volatile int g_genesis_aspect=7,g_genesis_filter=9;
volatile unsigned g_genesis_aspect_x1000=1777;
void enter_critical_section(void) {assert(!critical);critical=1;}
void exit_critical_section(void) {assert(critical);critical=0;}
static void guarded(void)
{
    assert(saturn_lk_begin(0)==-2&&saturn_lk_frame(0,0)==-2&&saturn_lk_pause(1)==-2&&saturn_lk_reset()==-2);
    assert(saturn_lk_retained()==-2&&saturn_lk_end(1)==-2&&saturn_lk_backup_flush()==-2);
    assert(saturn_lk_capture_size()==-2&&saturn_lk_capture(0,0)==-2);
    assert(saturn_lk_checkpoint()==-2&&saturn_lk_rollback()==-2);
    assert(saturn_lk_save_slot(0)==-2&&saturn_lk_load_slot(0)==-2);
    assert(saturn_lk_backup_copy(0,0)==-2&&saturn_lk_backup_dirty()==-2&&saturn_lk_read32(0,0)==-2);
}
void mtk_wdt_restart(void) {assert(held);guarded();}
unsigned gpt4_get_current_tick(void) {assert(held);uint32_t t=raw_tick;raw_tick+=13000;return t;}
void card_writer_flush(void) {assert(held);guarded();++flushes;}
int card_writer_pending(void) {return (int)pending;}
void ayaneo_menu_audio_silence(void) {assert(held);guarded();}
void ayaneo_gbc_audio_pause(int on) {assert(held&&!on);guarded();}
void ayaneo_snes_rsz_restore(void) {assert(held);guarded();borrowed=0;++restores;}
unsigned ayaneo_dsi_default_vfp(void) {return 777;}
unsigned ayaneo_dsi_vfp_for_fps(unsigned fps) {assert(fps==50000||fps==60000);return fps;}
void ayaneo_dsi_set_vfp(unsigned value) {assert(held);guarded();vfp=value;}
void ayaneo_genesis_show_frame(const unsigned short *p,unsigned w,unsigned h,unsigned stride)
{
    assert(held&&p==pixels&&w&&h&&stride==w&&g_genesis_aspect==1&&g_genesis_filter==0&&g_genesis_aspect_x1000==1333);
    assert(p[0]==0xf800);guarded();borrowed=p;++shows;
}
void ayaneo_snes_audio_submit(const short *p,unsigned n,unsigned rate)
{assert(held&&p==samples&&n==16&&rate==44100);guarded();++sounds;}
static int user_prepare(void *context) {assert(context==&user&&held);guarded();++prepares;return 0;}
static int user_save(void *context,const uint8_t *p,size_t n)
{assert(context==&user&&held&&p==backup&&n==65536);guarded();return 0;}
static void user_finish(void *context) {assert(context==&user&&held&&!borrowed);guarded();++finishes;}
static void user_diagnostic(void *context,const struct saturn_diagnostic *d)
{assert(context==&user&&held&&d);guarded();}
int saturn_worker_retained(void) {return (int)held;}
int saturn_worker_begin(const struct saturn_session_request *q)
{
    assert(!held);held=1;staged=0;captured=*q;raw_tick=0xfffff000u;clock_samples=0;previous_time=0;
    int rc=q->prepare(q->prepare_context);if(rc){held=0;return -5;}
    assert(q->config.context!=&user&&q->finish&&q->live_count==6);return 0;
}
int saturn_worker_begin_card(const struct saturn_session_request *q) {assert(!q->image_identity);return saturn_worker_begin(q);}
int saturn_worker_reset(void) {assert(held);guarded();return reset_failure?-3:0;}
int saturn_worker_capture_size(void) {assert(held);guarded();++captures;return capture_failure?-3:32;}
int saturn_worker_capture(void *out,size_t bytes)
{assert(held);guarded();++captures;if(capture_failure)return -3;if(bytes<32)return -1;memset(out,0x5a,32);return 32;}
int saturn_worker_checkpoint(void)
{assert(held);guarded();if(capture_failure)return -3;staged=1;return 0;}
int saturn_worker_rollback(void)
{assert(held);guarded();return capture_failure?-3:staged?0:-1;}
int saturn_worker_save_slot(unsigned slot) {assert(held);guarded();return slot<=10?0:-1;}
int saturn_worker_load_slot(unsigned slot) {assert(held);guarded();return slot<=10?0:-1;}
int saturn_worker_frame(void)
{
    assert(held);++frames;uint16_t pads[2]={0};
    struct saturn_diagnostic message={0};captured.config.diagnostic(captured.config.context,&message);
    assert(!captured.config.digital_input(captured.config.context,pads));
    assert(pads[0]==SATURN_PAD_A&&pads[1]==SATURN_PAD_C);
    for(unsigned i=0;i<2;i++) {
        uint64_t now=0;assert(!captured.config.monotonic_us(captured.config.context,&now));
        assert(now==(clock_samples?previous_time+1000:0));previous_time=now;++clock_samples;
    }
    unsigned w=mode==2?705:mode==6?704:320,h=mode==3?577:mode==6?576:224;
    captured.config.video(captured.config.context,mode==4?0:pixels,w,h,mode==1?641:(size_t)w*2);
    size_t accepted=captured.config.audio(captured.config.context,samples,mode==5?4097:16);
    assert(accepted==(mode==5?0:16));return 0;
}
int saturn_worker_backup_dirty(void) {return held?1:-1;}
int saturn_worker_backup_copy(void *p,size_t n) {if(!held||!p||n!=65536)return -1;memcpy(p,backup,n);return 0;}
int saturn_worker_backup_flush(void) {return captured.config.save_backup(captured.config.context,backup,65536);}
int saturn_worker_read32(uint32_t address,uint32_t *p) {(void)address;if(!held||!p)return -1;*p=0x5a;return 0;}
int saturn_worker_end(uint32_t discard)
{
    if(discard>1)return -1;
    if(!held)return 0;
    if(fail_close&&!discard)return -5;
    captured.finish(captured.config.context);assert(!borrowed);held=0;return 0;
}
int main(void)
{
    fat_vol volume={.mounted=1};pixels[0]=0xf800;
    struct saturn_session_request q={.volume=&volume,.bios_path="/bios/selected.bin",.image_identity=0x1234,.stack_seed=1,
        .prepare=user_prepare,.prepare_context=&user,.finish=user_finish,
        .config={.context=&user,.pad_ports=3,.save_backup=user_save,.diagnostic=user_diagnostic}};
    assert(!saturn_lk_retained()&&!saturn_lk_end(0)&&saturn_lk_pause(1)==-1);
    assert(saturn_lk_capture_size()==-1&&saturn_lk_capture(0,0)==-1&&!captures);
    assert(saturn_lk_checkpoint()==-1&&saturn_lk_rollback()==-1);
    struct saturn_session_request bad=q;bad.live_count=SATURN_SESSION_LIVE_MAX+1;
    assert(saturn_lk_begin(&bad)==-1&&!held&&!flushes);
    pending=1;assert(saturn_lk_begin(&q)==-5&&!held&&flushes==1&&!prepares&&!restores);pending=0;
    for(mode=0;mode<=6;mode++) {
        q.config.flags=mode&1?SATURN_LK_PAL:0;
        assert(!saturn_lk_begin(&q)&&vfp==((mode&1)?50000u:60000u));
        assert(saturn_lk_backup_copy(captured.config.context,65536)==-1&&saturn_lk_read32(0,captured.config.context)==-1);
        uint8_t output[32];unsigned count=captures;
        assert(saturn_lk_capture_size()==-2&&saturn_lk_capture(output,sizeof output)==-2&&captures==count);
        assert(saturn_lk_checkpoint()==-2&&saturn_lk_rollback()==-2);
    assert(saturn_lk_save_slot(0)==-2&&saturn_lk_load_slot(0)==-2);
        assert(!saturn_lk_pause(1));
        assert(saturn_lk_rollback()==-1&&!saturn_lk_checkpoint()&&!saturn_lk_rollback());
        assert(!saturn_lk_save_slot(9)&&!saturn_lk_load_slot(10)&&saturn_lk_save_slot(11)==-1);
        assert(saturn_lk_capture(captured.config.context,32)==-1&&captures==count);
        assert(saturn_lk_capture(0,32)==-1&&saturn_lk_capture(output,0)==-1);
        assert(saturn_lk_capture(output,SATURN_LK_CAPTURE_MAX+1u)==-1&&captures==count);
        assert(saturn_lk_capture_size()==32&&saturn_lk_capture(output,31)==-1);
        assert(saturn_lk_capture(output,32)==32&&output[0]==0x5a&&output[31]==0x5a);
        assert(!saturn_lk_pause(0));
        assert(saturn_lk_frame(0x8000,0)==-1&&!saturn_lk_pause(1));unsigned before=frames;
        assert(saturn_lk_frame(SATURN_PAD_A,SATURN_PAD_C)==-2&&frames==before&&!saturn_lk_reset()&&saturn_lk_retained()&&!saturn_lk_pause(0));
        int rc=saturn_lk_frame(SATURN_PAD_A,SATURN_PAD_C);
        assert(rc==(mode>=1&&mode<=5?-3:0));
        if(rc){before=frames;assert(saturn_lk_frame(SATURN_PAD_A,SATURN_PAD_C)==-3&&frames==before);}
        assert(!saturn_lk_backup_flush());uint32_t value=0;assert(!saturn_lk_read32(0,&value)&&value==0x5a);
        fail_close=1;unsigned closed=finishes;
        assert(saturn_lk_end(0)==-5&&saturn_lk_retained()&&finishes==closed&&g_genesis_aspect==1);
        assert(!saturn_lk_end(1)&&!saturn_lk_retained());fail_close=0;
        assert(g_genesis_aspect==7&&g_genesis_filter==9&&g_genesis_aspect_x1000==1777&&vfp==777&&!borrowed);
    }
    mode=0;assert(!saturn_lk_begin(&q)&&saturn_lk_reset()==-2&&!saturn_lk_pause(1));
    reset_failure=1;assert(saturn_lk_reset()==-3&&saturn_lk_retained()&&!saturn_lk_pause(0));
    unsigned before_failed_reset=frames;assert(saturn_lk_frame(SATURN_PAD_A,SATURN_PAD_C)==-3&&frames==before_failed_reset);
    assert(!saturn_lk_backup_flush()&&!saturn_lk_end(1)&&!saturn_lk_retained());
    reset_failure=0;assert(!saturn_lk_begin(&q)&&!saturn_lk_pause(1));
    capture_failure=1;assert(saturn_lk_capture_size()==-3&&saturn_lk_retained());unsigned calls=captures;
    uint8_t out[32];assert(saturn_lk_capture(out,sizeof out)==-3&&captures==calls);
    assert(!saturn_lk_pause(0)&&saturn_lk_frame(SATURN_PAD_A,SATURN_PAD_C)==-3);
    assert(!saturn_lk_backup_flush()&&!saturn_lk_end(1)&&!saturn_lk_retained());
    assert(shows&&sounds&&restores==9&&finishes==9&&!critical);
    puts("Saturn KPA service contract passed: RGB565/44100 Hz, bad geometry/audio parking, cached pads, GPT4 wrap, guarded callbacks, writer refusal, pause and restore-before-release");return 0;
}
