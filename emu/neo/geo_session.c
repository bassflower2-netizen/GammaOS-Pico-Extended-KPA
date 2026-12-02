#include "geo_session.h"
#include "geo_cart_path.h"
#include <string.h>
static const struct geo_blob_exports *api;
static struct geo_session_memory mem;
static struct geo_session_output out;
static uint32_t width,height,fps,rate;
static int busy,active,bad;
/* LK's private stdint.h supplies the unsigned types but not C99 limit
 * macros. Derive their maxima from the types, including on host builds. */
static int range(uintptr_t p,uint32_t n)
{return p&&n&&n<=(uintptr_t)-1-p;}
static int apart(uintptr_t a,uint32_t an,uintptr_t b,uint32_t bn)
{return range(a,an)&&range(b,bn)&&(a+an<=b||b+bn<=a);}
static int memory_ok(const struct geo_session_memory *m)
{
    if(!m||m->heap_size<GEO_SESSION_HEAP_MIN||m->scratch_size<GEO_SESSION_SCRATCH_MIN||
       m->video_pixels<GEO_VIDEO_MAX_W*GEO_VIDEO_MAX_H||
       m->video_pixels>((uint32_t)-1)/2u)return 0;
    uintptr_t a=(uintptr_t)m->heap,b=(uintptr_t)m->scratch,c=(uintptr_t)m->video;
    uint32_t n=m->video_pixels*2u;
    return !(a&15u)&&!(b&3u)&&!(c&1u)&&
        apart(a,m->heap_size,b,m->scratch_size)&&apart(a,m->heap_size,c,n)&&
        apart(b,m->scratch_size,c,n)&&apart(a,m->heap_size,GEO_BLOB_VMA,GEO_BLOB_SLOT_SIZE)&&
        apart(b,m->scratch_size,GEO_BLOB_VMA,GEO_BLOB_SLOT_SIZE)&&
        apart(c,n,GEO_BLOB_VMA,GEO_BLOB_SLOT_SIZE);
}
int geo_session_partition(void *arena,uint32_t bytes,struct geo_session_memory *result)
{
    const uint32_t scratch=GEO_SESSION_SCRATCH_MIN;
    const uint32_t pixels=GEO_VIDEO_MAX_W*GEO_VIDEO_MAX_H;
    const uint32_t overhead=scratch+pixels*2u;
    uintptr_t base=(uintptr_t)arena;
    if(!result||busy||(base&15u)||bytes<overhead+GEO_SESSION_HEAP_MIN||
       !apart(base,bytes,GEO_BLOB_VMA,GEO_BLOB_SLOT_SIZE))return -1;
    uint32_t heap=(bytes-overhead)&~15u;
    struct geo_session_memory m={arena,heap,(void *)(base+heap),scratch,
                                 (uint16_t *)(base+heap+scratch),pixels};
    if(!memory_ok(&m))return -1;
    *result=m;
    return 0;
}
/* The launcher supplies every still-live range (menu, worker, DMA, etc.).
 * Reject malformed ranges as well as overlap; never map or claim memory here. */
int geo_session_partition_checked(void *arena,uint32_t bytes,
                                  const struct geo_session_range *live,uint32_t count,
                                  struct geo_session_memory *result)
{
    struct geo_session_memory m;
    if(!result||(count&&!live)||count>64u||
       geo_session_partition(arena,bytes,&m))return -1;
    for(uint32_t i=0;i<count;i++)
        if(!apart((uintptr_t)arena,bytes,live[i].base,live[i].bytes))return -1;
    *result=m;
    return 0;
}
static void video(const void *p,uint32_t w,uint32_t h,uint32_t pitch)
{
    int rc=geo_video_rgb565(mem.video,mem.video_pixels,p,w,h,pitch);
    if(rc<0){bad=1;return;}
    if(!rc){width=w;height=h;}
    else if(width&&(w!=width||h!=height)){bad=1;return;}
}
static uint32_t audio(const int16_t *p,uint32_t n)
{
    if((n&&!p)||n>4096u){bad=1;return 0;}
    /* Initialization/teardown audio is deliberately not played. */
    if(active&&rate&&n)out.audio(p,n,rate);
    return n;
}
static void log_line(const char *s){if(out.log)out.log(s);}
static const struct geo_blob_av av={video,audio,log_line};
static void clear(void)
{
    api=0;active=busy=bad=0;width=height=fps=rate=0;
    memset(&mem,0,sizeof mem);memset(&out,0,sizeof out);
}
/* Validate the complete launch contract before scanning SD or loading an overlay. */
static int launch_ok(fat_vol *v,uint32_t mode,const struct geo_session_memory *m,
                     const struct geo_blob_host *host,const struct geo_session_output *o)
{
    return !busy&&v&&v->mounted&&mode<=1u&&memory_ok(m)&&host&&
        host->size==sizeof *host&&host->log&&host->fatal&&host->put&&host->mkpath&&
        o&&o->present&&o->audio;
}
/* Legacy path entry must obey the same direct-child cartridge boundary as
 * scanner-selected launches. Reject it before the overlay or SD is touched. */
static int cart_path_ok(const char *path)
{
    static const char prefix[]="/roms/neo/";
    if(!path||strncmp(path,prefix,sizeof prefix-1))return 0;
    const char *name=path+sizeof prefix-1;
    size_t n=0;
    for(;n<=240u&&name[n];n++){
        unsigned char c=(unsigned char)name[n];
        if(c<32u||c=='/'||c=='\\'||c==':')return 0;
    }
    if(n<5u||n>240u)return 0;
    const char *dot=strrchr(name,'.');
    return dot&&fat_name_eq(dot,".neo");
}
int geo_session_begin(fat_vol *v,const char *path,uint32_t mode,
                      const struct geo_session_memory *m,
                      const struct geo_blob_host *host,
                      const struct geo_session_output *o)
{
    if(!cart_path_ok(path)||!launch_ok(v,mode,m,host,o))return -1;
    busy=1;mem=*m;out=*o;
    int error;
    api=geo_core_load(v,&error);
    if(!api){clear();return -2;}
    if(api->init(mem.heap,mem.heap_size,host)){clear();return -3;}
    if(api->open(v,path,mode,mem.scratch,mem.scratch_size,&av)){clear();return -4;}
    /* Existing GammaOS audio submit supports 8-96 kHz. Do not silently
     * substitute a different rate. */
    if(bad||api->timing(&fps,&rate)||rate<8000u||rate>96000u||
       !fps||!api->state_size()||api->state_size()>mem.scratch_size){
        api->close();clear();return -5;
    }
    active=1;return 0;
}
int geo_session_begin_arena(fat_vol *v,const char *path,uint32_t mode,
                            void *arena,uint32_t bytes,
                            const struct geo_blob_host *host,
                            const struct geo_session_output *o)
{
    struct geo_session_memory m;
    if(geo_session_partition(arena,bytes,&m))return -1;
    return geo_session_begin(v,path,mode,&m,host,o);
}
int geo_session_begin_selected_checked(fat_vol *v,const char *dir,
                               uint32_t first_clus,uint32_t size,uint8_t ex_nofat,
                               uint32_t mode,void *arena,uint32_t bytes,
                               const struct geo_session_range *live,uint32_t count,
                               const struct geo_blob_host *host,
                               const struct geo_session_output *o)
{
    struct geo_session_memory m;
    char path[256];
    if(!dir||geo_session_partition_checked(arena,bytes,live,count,&m)||!launch_ok(v,mode,&m,host,o))return -1;
    if(geo_cart_path(v,dir,first_clus,size,ex_nofat,path,sizeof path))return -6;
    return geo_session_begin(v,path,mode,&m,host,o);
}
int geo_session_begin_selected(fat_vol *v,const char *dir,
                               uint32_t first_clus,uint32_t size,uint8_t ex_nofat,
                               uint32_t mode,void *arena,uint32_t bytes,
                               const struct geo_blob_host *host,
                               const struct geo_session_output *o)
{
    return geo_session_begin_selected_checked(v,dir,first_clus,size,ex_nofat,mode,
                                              arena,bytes,0,0,host,o);
}
int geo_session_present(void)
{
    if(!active||bad||!width||!height)return -1;
    out.present(mem.video,width,height);
    return 0;
}
int geo_session_frame(uint16_t a,uint16_t b)
{
    if(!active||bad)return -1;
    if(api->frame(a,b)||bad)return -2;
    (void)geo_session_present();
    return 0;
}
int geo_session_reset(void){return active&&!bad?api->reset():-1;}
int geo_session_save(int32_t slot)
{return active&&!bad&&slot>=0&&slot<10?api->save(slot,mem.scratch,mem.scratch_size):-1;}
int geo_session_load(int32_t slot)
{return active&&!bad&&slot>=0&&slot<10?api->load(slot,mem.scratch,mem.scratch_size):-1;}
int geo_session_suspend(void)
{return active&&!bad?api->save(GEO_SAVE_SUSPEND,mem.scratch,mem.scratch_size):-1;}
int geo_session_resume(void)
{return active&&!bad?api->load(GEO_SAVE_SUSPEND,mem.scratch,mem.scratch_size):-1;}
int geo_session_timing(uint32_t *f,uint32_t *r)
{
    if(!active||!f||!r)return -1;
    *f=fps;*r=rate;return 0;
}
void geo_session_end(void)
{
    if(!active)return;
    active=0;api->close();clear();
}
