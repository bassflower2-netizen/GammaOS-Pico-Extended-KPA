/* SPDX-License-Identifier: GPL-2.0-or-later; KPA video/audio/FAT services. */
#include "ps1_lk_host.h"
#include "ps1_kpa_owner.h"
#include "../gba/card_writer.h"
#include "../gba/fat_wr.h"
#include <debug.h>

extern void mtk_wdt_restart(void);
extern void ayaneo_genesis_show_frame(const unsigned short *,unsigned,unsigned,unsigned);
extern void ayaneo_snes_audio_submit(const short *,unsigned,unsigned);
extern void ayaneo_menu_audio_silence(void), ayaneo_gbc_audio_pause(int);
extern void ayaneo_snes_rsz_restore(void);
extern unsigned ayaneo_dsi_vfp_for_fps(unsigned), ayaneo_dsi_default_vfp(void);
extern void ayaneo_dsi_set_vfp(unsigned);
extern volatile int g_genesis_aspect,g_genesis_filter;
extern volatile unsigned g_genesis_aspect_x1000;
static uint16_t *canvas;
static uint32_t capacity,width,height;
static int prepared,paused,fault,transition,old_aspect,old_filter;
static unsigned old_ratio;

static void finish(void *context)
{
    (void)context;
    if (prepared) {
        ayaneo_menu_audio_silence();
        g_genesis_aspect=old_aspect; g_genesis_filter=old_filter; g_genesis_aspect_x1000=old_ratio;
        ayaneo_snes_rsz_restore(); ayaneo_dsi_set_vfp(ayaneo_dsi_default_vfp());
    }
    prepared=paused=fault=0; canvas=0; capacity=width=height=0;
}
static void fatal(void *context,int32_t error)
{ (void)context; panic("PS1 fatal core exit: %d\n",(int)error); }
static int32_t log_bytes(void *context,int32_t fd,const void *p,uint32_t n)
{
    (void)context;
    if ((fd!=1 && fd!=2) || (!p && n) || n>0x7fffffffu) return -1;
    if(!n) mtk_wdt_restart();
    const char *s=p; for (uint32_t i=0;i<n;i++) dputc(INFO,s[i]); (void)s; return (int32_t)n;
}
static int32_t put(void *v,const char *d,const char *n,const void *p,uint32_t bytes)
{ return fat_wr_put(v,d,n,p,bytes); }
static int32_t mkpath(void *v,const char *p) { return fat_wr_mkpath(v,p); }
static void video(void *context,const struct ps1_blob_frame *frame)
{
    (void)context;
    if (!prepared) return;
    if (ps1_video_rgb565(canvas,capacity,frame)) { fault=1; return; }
    width=frame->output_w; height=frame->output_h;
}
static void audio(void *context,const int16_t *p,uint32_t n)
{
    (void)context;
    if (!prepared || paused) return;
    if ((!p && n) || n>4096u) { fault=1; return; }
    if (n) ayaneo_snes_audio_submit(p,n,44100);
}
static int prepare_io(void *context)
{
    (void)context; card_writer_flush(); return card_writer_pending() ? PS1_BLOB_IO : 0;
}
int ps1_lk_begin(const struct ps1_launch *selected)
{
    if (transition || prepared || ps1_session_retained()) return PS1_BLOB_BUSY;
    if (!selected || !ps1_video_fps_milli(selected->region,selected->fractional)) return PS1_BLOB_ARGUMENT;
    transition=1;
    int rc;
    {
        struct ps1_session_request q={.volume=selected->volume,.path=selected->path,.cd=selected->cd,
            .region=selected->region,.fractional=selected->fractional,
            .card_enabled=selected->card_enabled,.card_create=selected->card_create,
            .host={sizeof(q.host),0,fatal,log_bytes,put,mkpath},
            .av={sizeof(q.av),0,video,audio},.after_acquire=prepare_io,.before_release=finish};
        rc=ps1_kpa_begin(&q);
        if (!rc) {
            rc=ps1_session_video_buffer(&canvas,&capacity);
            if (rc) { if (ps1_session_end(1)) rc=PS1_BLOB_ENGINE; }
            else {
                width=height=0; paused=fault=0;
                old_aspect=g_genesis_aspect; old_filter=g_genesis_filter; old_ratio=g_genesis_aspect_x1000;
                g_genesis_aspect=1; g_genesis_filter=0; g_genesis_aspect_x1000=1333;
                prepared=1;
                ayaneo_dsi_set_vfp(ayaneo_dsi_vfp_for_fps(ps1_video_fps_milli(selected->region,selected->fractional)));
                ayaneo_gbc_audio_pause(0);
            }
        }
    }
    transition=0; return rc;
}
int ps1_lk_present(void)
{
    if (transition) return PS1_BLOB_BUSY;
    if (!prepared || !width || !height || fault) return PS1_BLOB_ARGUMENT;
    ayaneo_genesis_show_frame(canvas,width,height,width); return 0;
}
int ps1_lk_frame(uint16_t a,uint16_t b)
{
    if (transition || paused) return PS1_BLOB_BUSY;
    if (!prepared || fault) return PS1_BLOB_ARGUMENT;
    int rc=ps1_session_frame(ps1_input_pad(a),ps1_input_pad(b));
    if (rc || fault) return rc ? rc : PS1_BLOB_ENGINE;
    return width && height ? ps1_lk_present() : 0;
}
int ps1_lk_pause(uint32_t on)
{
    if (transition) return PS1_BLOB_BUSY;
    if (!prepared || on>1) return PS1_BLOB_ARGUMENT;
    paused=(int)on;
    if (on) ayaneo_menu_audio_silence(); else ayaneo_gbc_audio_pause(0);
    return 0;
}
void ps1_lk_invalidate(void) { width=height=0; }
int ps1_lk_end(uint32_t discard)
{
    if (transition) return PS1_BLOB_BUSY;
    transition=1; int rc=ps1_session_end(discard); transition=0; return rc;
}
