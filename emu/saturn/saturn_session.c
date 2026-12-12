/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "saturn_session.h"
#include <string.h>
static struct {
    unsigned busy,held,active,failed;
    struct saturn_kpa_memory memory;
    struct saturn_bios bios;
    struct saturn_fat_cd cd;
    fat_vol *volume;
    void *context;
    struct saturn_kpa_range live[SATURN_SESSION_LIVE_MAX];uint32_t live_count;
    void (*finish)(void *);
} session;
static int span(const void *p,size_t n)
{return p && n<=((uintptr_t)-1)-(uintptr_t)p;}
static int apart(const void *p,size_t n,const void *q,size_t m)
{return (uintptr_t)p>=(uintptr_t)q+m || (uintptr_t)q>=(uintptr_t)p+n;}
static int selected(char out[256],const char *p,const char *prefix,unsigned media)
{
    if(!span(p,256))return -1;
    size_t start=strlen(prefix),n=0;while(n<256 && p[n])++n;
    if(n>=256 || n<=start+4 || strncmp(p,prefix,start))return -1;
    for(size_t i=start;i<n;i++) {
        unsigned c=(unsigned char)p[i];
        if(c<32 || c==127 || c=='/' || c=='\\' || c==':' || c=='"' || c=='*' || c=='?' || c=='<' || c=='>' || c=='|')return -1;
    }
    if(p[start]==' ' || p[n-1]==' ')return -1;
    const char *ext=p+n-4;
    if(media?(!fat_name_eq(ext,".iso")&&!fat_name_eq(ext,".bin")&&!fat_name_eq(ext,".cue")):!fat_name_eq(ext,".bin"))return -1;
    memcpy(out,p,n+1);return 0;
}
static void clear(void)
{
    session.held=session.active=session.failed=0;session.volume=0;session.context=0;
    session.finish=0;session.live_count=0;memset(session.live,0,sizeof session.live);
    memset(&session.memory,0,sizeof session.memory);memset(&session.bios,0,sizeof session.bios);memset(&session.cd,0,sizeof session.cd);
}
struct launch {struct saturn_lk_config config;fat_vol *volume;const char *bios,*media;uint32_t seed;};
static int begin_machine(void *context,const struct saturn_lk_api *api,const struct saturn_kpa_memory *memory)
{
    struct launch *q=context;
    if(api->seed(q->seed))return -1;
    int rc=api->bios_open(q->volume,q->bios,&session.bios);
    if(rc)return rc==-3?-5:-3;
    if(q->media) {rc=api->cd_open(q->volume,q->media,&session.cd);if(rc)return rc==-3?-5:-3;}
    q->config.boot_rom=&session.bios;q->config.cd=q->media?&session.cd:0;
    rc=api->begin(memory->machine,memory->machine_bytes,&q->config);
    memset(&session.bios,0,sizeof session.bios);memset(&session.cd,0,sizeof session.cd);return rc;
}
static int add_range(struct saturn_kpa_range *live,uint32_t *count,const void *p,size_t bytes)
{
    if(!p)return 0;
    if(*count>=SATURN_KPA_LIVE_MAX)return -1;
    live[(*count)++]=(struct saturn_kpa_range){p,bytes};return 0;
}
static int begin(const struct saturn_session_request *request,unsigned from_card)
{
    if(session.busy || session.held)return -2;
    if(!span(request,sizeof *request) || (uintptr_t)request%__alignof__(*request))return -1;
    struct saturn_session_request q=*request;char bios[256],media[256];
    if((from_card&&q.image_identity) || q.live_count>SATURN_SESSION_LIVE_MAX || !q.stack_seed || q.config.size!=sizeof q.config || q.config.version!=SATURN_LK_VERSION ||
       q.config.pointer_bits!=sizeof(void *)*8u || (q.config.flags&~SATURN_LK_PAL) ||
       q.config.cd || q.config.boot_rom || q.config.rtc_unix_seconds>253402300799ULL || !q.config.video || !q.config.audio || q.config.pad_ports>3 ||
       (q.config.cart_ram_mib!=0&&q.config.cart_ram_mib!=1&&q.config.cart_ram_mib!=4) ||
       (q.config.backup_ram?(!span(q.config.backup_ram,q.config.backup_bytes)||q.config.backup_bytes!=65536):q.config.backup_bytes!=0) ||
       selected(bios,q.bios_path,"/bios/",0) || (q.media_path&&selected(media,q.media_path,"/roms/saturn/",1)))return -1;
    for(unsigned i=0;i<4;i++)if(q.config.reserved[i])return -1;
    struct saturn_kpa_range live[SATURN_KPA_LIVE_MAX];uint32_t count=0;
#define ADD(p,n) do {if(add_range(live,&count,(const void *)(p),(n)))return -1;}while(0)
    ADD(request,sizeof *request);ADD(&session,sizeof session);ADD(&q,sizeof q);
    ADD(bios,sizeof bios);ADD(media,sizeof media);ADD(q.bios_path,strlen(bios)+1);
    if(q.media_path)ADD(q.media_path,strlen(media)+1);
    ADD(q.config.context,1);ADD(q.config.backup_ram,q.config.backup_bytes);
    ADD((uintptr_t)q.config.video,1);ADD((uintptr_t)q.config.audio,1);
    ADD((uintptr_t)q.config.monotonic_us,1);ADD((uintptr_t)q.config.digital_input,1);
    ADD((uintptr_t)q.config.save_backup,1);ADD((uintptr_t)q.config.diagnostic,1);
    ADD((uintptr_t)q.prepare,1);ADD(q.prepare_context,1);
    ADD((uintptr_t)q.finish,1);
    for(uint32_t i=0;i<q.live_count;i++) {
        if(!q.live[i].base||!q.live[i].bytes)return -1;
        ADD(q.live[i].base,q.live[i].bytes);
    }
#undef ADD
    session.busy=1;
    int rc=from_card?saturn_kpa_load_card_checked(q.volume,live,count,q.prepare,q.prepare_context):
        saturn_kpa_load_checked(q.volume,q.image_identity,live,count,q.prepare,q.prepare_context);
    if(rc){session.busy=0;return rc;}
    session.held=1;session.context=q.config.context;session.volume=q.media_path?q.volume:0;
    session.finish=q.finish;session.live_count=q.live_count;memcpy(session.live,q.live,sizeof session.live);
    rc=saturn_kpa_memory(&session.memory);
    if(!rc) {
        struct launch launch={q.config,q.volume,bios,q.media_path?media:0,q.stack_seed};
        rc=saturn_kpa_call(begin_machine,&launch);
    }
    if(rc) {
        /* Only the owner can prove failed initialization has no retained core.
         * If cleanup is incomplete, keep the full lease for explicit end. */
        if(!saturn_kpa_release())clear();
    } else session.active=1;
    session.busy=0;return rc;
}
int saturn_session_begin(const struct saturn_session_request *q) {return begin(q,0);}
int saturn_session_begin_card(const struct saturn_session_request *q) {return begin(q,1);}
int saturn_session_retained(void) {return session.busy||session.held;}
static int ready(unsigned frames)
{
    if(session.busy)return -2;
    if(!session.held || !session.active)return -1;
    return frames&&session.failed?-3:0;
}
static int frame(void *context,const struct saturn_lk_api *api,const struct saturn_kpa_memory *memory)
{(void)context;(void)memory;return api->frame();}
int saturn_session_frame(void)
{
    int rc=ready(1);if(rc)return rc;
    session.busy=1;rc=saturn_kpa_call(frame,0);if(rc)session.failed=1;session.busy=0;return rc;
}
static int output(void *p,size_t bytes)
{
    if(!span(p,bytes) || !apart(p,bytes,session.memory.image,SATURN_KPA_POOL) || !apart(p,bytes,&session,sizeof session) ||
       (session.context&&!apart(p,bytes,session.context,1)) ||
       (session.volume&&(!apart(p,bytes,session.volume,sizeof *session.volume) ||
        (session.volume->ctx&&!apart(p,bytes,session.volume->ctx,1)))))return -1;
    for(uint32_t i=0;i<session.live_count;i++)if(!apart(p,bytes,session.live[i].base,session.live[i].bytes))return -1;
    return 0;
}
struct operation {void *out;size_t bytes;uint32_t address,discard,kind;};
static int operate(void *context,const struct saturn_lk_api *api,const struct saturn_kpa_memory *memory)
{
    (void)memory;struct operation *q=context;
    switch(q->kind) {
        case 0:return api->backup_dirty();
        case 1:return api->backup_copy(q->out,q->bytes);
        case 2:return api->backup_flush();
        case 3:return api->read32(q->address,q->out);
        case 5:return api->reset();
        case 6:return api->capture_size();
        case 7:return api->capture(q->out,q->bytes);
        case 4: {
            int rc=api->retained()?(q->discard?api->end_discard_backup():api->end()):0;
            if(!rc&&session.finish)session.finish(session.context);
            return rc;
        }
    }
    return -1;
}
static int run(struct operation *q)
{session.busy=1;int rc=saturn_kpa_call(operate,q);session.busy=0;return rc;}
int saturn_session_reset(void)
{int rc=ready(1);if(rc)return rc;struct operation q={.kind=5};rc=run(&q);if(rc== -3)session.failed=1;return rc;}
static int capture(struct operation *q)
{int rc=ready(1);if(rc)return rc;rc=run(q);if(rc== -3)session.failed=1;return rc;}
int saturn_session_capture_size(void)
{struct operation q={.kind=6};return capture(&q);}
int saturn_session_capture(void *out,size_t bytes)
{
    int rc=ready(1);if(rc)return rc;
    if(!bytes||bytes>SATURN_LK_CAPTURE_MAX||output(out,bytes))return -1;
    struct operation q={.out=out,.bytes=bytes,.kind=7};return capture(&q);
}
int saturn_session_backup_dirty(void)
{int rc=ready(0);if(rc)return rc;struct operation q={0};return run(&q);}
int saturn_session_backup_copy(void *out,size_t bytes)
{int rc=ready(0);if(rc)return rc;if(bytes!=65536||output(out,bytes))return -1;struct operation q={.out=out,.bytes=bytes,.kind=1};return run(&q);}
int saturn_session_backup_flush(void)
{int rc=ready(0);if(rc)return rc;struct operation q={.kind=2};return run(&q);}
int saturn_session_read32(uint32_t address,uint32_t *out)
{int rc=ready(0);if(rc)return rc;if(output(out,sizeof *out)||((uintptr_t)out&3u))return -1;struct operation q={.out=out,.address=address,.kind=3};return run(&q);}
int saturn_session_end(uint32_t discard)
{
    if(session.busy)return -2;
    if(!session.held || discard>1)return -1;
    session.busy=1;struct operation q={.kind=4,.discard=discard};
    int rc=saturn_kpa_call(operate,&q);
    if(!rc){rc=saturn_kpa_release();if(!rc)clear();}
    session.busy=0;return rc;
}
