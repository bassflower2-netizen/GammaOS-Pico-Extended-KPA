/* SPDX-License-Identifier: GPL-2.0-or-later; owned executable overlay lifecycle. */
#include "ps1_session.h"
#include <string.h>

static struct {
    const struct ps1_blob_exports *api;
    struct ps1_session_owner owner;
    struct ps1_session_memory memory;
    struct ps1_blob_identity identity;
    uint32_t snapshot_used;
    fat_vol *volume;
    void *host_context,*av_context;
    struct ps1_blob_host host;
    void *arena; uint32_t arena_bytes;
    void (*before_release)(void *);
    void *release_context;
    int busy, held, active, failed;
} session;
static int range(uintptr_t p, uint32_t n)
{ return p && n && n <= (uintptr_t)-1 - p; }
static int apart(uintptr_t p, uint32_t n, uintptr_t q, uint32_t m)
{ return range(p,n) && range(q,m) && (p+n <= q || q+m <= p); }
static int arena_ok(void *arena, uint32_t bytes, const struct ps1_session_range *live, uint32_t count)
{
    uintptr_t base=(uintptr_t)arena;
    if ((base&63u) || !apart(base,bytes,PS1_BLOB_VMA,PS1_BLOB_SLOT_BYTES) ||
        (count && !live) || count>64u) return 0;
    for (uint32_t i=0;i<count;i++)
        if (!apart(base,bytes,live[i].base,live[i].bytes) ||
            !apart(PS1_BLOB_VMA,PS1_BLOB_SLOT_BYTES,live[i].base,live[i].bytes)) return 0;
    return 1;
}
static int outside(void *arena, uint32_t bytes, const void *p, uint32_t n)
{ return apart((uintptr_t)arena,bytes,(uintptr_t)p,n) &&
    apart(PS1_BLOB_VMA,PS1_BLOB_SLOT_BYTES,(uintptr_t)p,n); }
static int take(uintptr_t *p, uint32_t *left, uint32_t bytes, void **out)
{
    uint32_t pad=(uint32_t)(-(uintptr_t)*p)&63u;
    if (!bytes || pad>*left || bytes>*left-pad) return -1;
    *p+=pad; *out=(void *)*p; *p+=bytes; *left-=pad+bytes; return 0;
}
int ps1_session_partition(void *arena, uint32_t bytes, const struct ps1_blob_requirements *r,
    const struct ps1_session_range *live, uint32_t count, struct ps1_session_memory *out)
{
    if (!r || !out || r->size!=sizeof(*r) || !arena_ok(arena,bytes,live,count) ||
        !outside(arena,bytes,out,sizeof(*out)) || !r->heap_min ||
        r->card_work!=PS1_BLOB_CARD_WORK_BYTES ||
        r->snapshot_min>(uint32_t)-1-PS1_STATE_FILE_HEADER) return PS1_BLOB_ARGUMENT;
    struct ps1_session_memory m; memset(&m,0,sizeof(m));
    uintptr_t p=(uintptr_t)arena; uint32_t left=bytes;
    m.machine.size=sizeof(m.machine);
    m.machine.cpu_bytes=r->cpu; m.machine.spu_bytes=r->spu;
    m.machine.gpu_bytes=r->gpu; m.machine.font_bytes=r->font;
    m.heap_bytes=r->heap_min>PS1_SESSION_HEAP_MIN ? r->heap_min : PS1_SESSION_HEAP_MIN;
    m.card_work_bytes=r->card_work; m.snapshot_bytes=r->snapshot_min;
    m.snapshot_work_bytes=r->snapshot_work;
    m.export_bytes=r->snapshot_min+PS1_STATE_FILE_HEADER;
    void *video=0;
    if (take(&p,&left,r->cpu,&m.machine.cpu) || take(&p,&left,r->spu,&m.machine.spu) ||
        take(&p,&left,r->gpu,&m.machine.gpu) || take(&p,&left,r->font,&m.machine.font) ||
        take(&p,&left,m.heap_bytes,&m.heap) || take(&p,&left,m.card_work_bytes,&m.card_work) ||
        take(&p,&left,m.snapshot_bytes,&m.snapshot) ||
        take(&p,&left,m.snapshot_work_bytes,&m.snapshot_work) ||
        take(&p,&left,m.export_bytes,&m.export_buffer) ||
        take(&p,&left,PS1_VIDEO_PIXELS*2u,&video)) return PS1_BLOB_ARGUMENT;
    m.video=video; m.video_pixels=PS1_VIDEO_PIXELS;
    *out=m; return 0;
}
static int selected_path(const char *p, uint32_t cd, char name[512])
{
    static const char prefix[]="/roms/ps1/";
    if (!p || strncmp(p,prefix,sizeof(prefix)-1)) return 0;
    uint32_t n=0;
    while (n<512u && p[n]) {
        unsigned char c=(unsigned char)p[n];
        if (c<32 || c=='\\' || c==':' || (n>=sizeof(prefix)-1 && c=='/')) return 0;
        name[n++]=(char)c;
    }
    if (n>=512u || n<=sizeof(prefix)+3u) return 0;
    name[n]=0;
    const char *ext=strrchr(name,'.');
    return ext && (cd ? (fat_name_eq(ext,".iso") || fat_name_eq(ext,".bin") || fat_name_eq(ext,".cue"))
                                  : fat_name_eq(ext,".exe"));
}
static int identity_valid(const struct ps1_blob_identity *id)
{
    unsigned build=0,media=0;
    for(unsigned i=0;i<32;i++){build|=id->build[i];media|=id->media[i];}
    return id->size==sizeof(*id) && id->format==PS1_BLOB_IDENTITY_FORMAT &&
        id->cd<=1 && id->region<=1 && id->fractional<=1 && id->card_enabled<=3 && build && media;
}
/* Caller holds session.busy; no caller output is touched until all checks pass. */
static int identity_check(struct ps1_blob_identity *out)
{
    struct ps1_blob_identity id={.size=sizeof(id)};
    int rc=session.api->identity(&id);if(rc)return rc;
    if(!identity_valid(&id) || memcmp(&id,&session.identity,sizeof id)) {
        session.failed=1;return PS1_BLOB_CHANGED;
    }
    if(out)*out=id;
    return 0;
}
/* busy stays set through the owner's release callback. */
static void release(void)
{
    if (session.before_release) session.before_release(session.release_context);
    session.before_release=0; session.release_context=0;
    session.owner.release(session.owner.context);
    session.api=0; session.held=session.active=session.failed=0;
    session.arena=0; session.arena_bytes=0;
    memset(&session.memory,0,sizeof(session.memory)); memset(&session.owner,0,sizeof(session.owner));
    memset(&session.identity,0,sizeof(session.identity));
    session.volume=0;session.host_context=session.av_context=0;
    session.snapshot_used=0;
    memset(&session.host,0,sizeof(session.host));
}
int ps1_session_begin_owned(const struct ps1_session_request *request, const struct ps1_session_owner *owner)
{
    if (session.busy || session.held) return PS1_BLOB_BUSY;
    if (!request || !owner || !owner->acquire || !owner->release) return PS1_BLOB_ARGUMENT;
    struct ps1_session_request q=*request; struct ps1_session_owner lease=*owner;
    char name[512];
    if (q.cd>1 || q.region>1 || q.fractional>1 || q.card_enabled>3 || (q.card_create&~q.card_enabled) ||
        !selected_path(q.path,q.cd,name) || q.host.size!=sizeof(q.host) || !q.host.fatal ||
        !q.host.put || !q.host.mkpath || q.av.size!=sizeof(q.av) || !q.av.video || !q.av.audio)
        return PS1_BLOB_ARGUMENT;
    void *arena=0; uint32_t bytes=0,count=0; const struct ps1_session_range *live=0;
    session.busy=1;
    if (lease.acquire(lease.context,&arena,&bytes,&live,&count)) { session.busy=0; return PS1_BLOB_BUSY; }
    session.owner=lease; session.held=1;
    int rc=PS1_BLOB_ARGUMENT;
    /* Preflight before loading writes the overlay, and before init/open can
     * mutate any arena. Volume/contexts and firmware-owned session metadata
     * must survive both writes. The owner supplies complete code/stack ranges. */
    if (!arena_ok(arena,bytes,live,count) || !outside(arena,bytes,&session,sizeof(session)) ||
        (count && !outside(arena,bytes,live,count*sizeof(*live))) ||
        !outside(arena,bytes,&q,sizeof(q)) || !outside(arena,bytes,name,sizeof(name)) ||
        !outside(arena,bytes,q.volume,sizeof(*q.volume)) ||
        (q.host.context && !outside(arena,bytes,q.host.context,1)) ||
        (q.av.context && !outside(arena,bytes,q.av.context,1)) ||
        (q.lifecycle_context && !outside(arena,bytes,q.lifecycle_context,1)) ||
        (lease.context && !outside(arena,bytes,lease.context,1)) ||
        (q.volume->ctx && !outside(arena,bytes,q.volume->ctx,1)) || !q.volume->mounted) goto done;
    session.before_release=q.before_release; session.release_context=q.lifecycle_context;
    session.arena=arena; session.arena_bytes=bytes;
    session.volume=q.volume;session.host_context=q.host.context;session.av_context=q.av.context;
    session.host=q.host;
    if (q.after_acquire) { rc=q.after_acquire(q.lifecycle_context); if (rc) goto done; }
    session.api=ps1_core_load(q.volume,&rc);
    if (!session.api) { if (!rc) rc=CORE_FILE_REJECTED; goto done; }
    struct ps1_blob_requirements requirements; memset(&requirements,0,sizeof(requirements));
    requirements.size=sizeof(requirements);
    rc=session.api->requirements(&requirements);
    if (rc) goto done;
    rc=ps1_session_partition(arena,bytes,&requirements,live,count,&session.memory);
    if (rc) goto done;
    struct ps1_blob_memory m=session.memory.machine;
    if (q.card_enabled) {
        m.card_work=session.memory.card_work; m.card_work_bytes=session.memory.card_work_bytes;
        m.card_enabled=q.card_enabled; m.card_create=q.card_create;
    }
    rc=session.api->init(session.memory.heap,session.memory.heap_bytes,&q.host);
    if (!rc) rc=(q.cd ? session.api->open_cd : session.api->open_exe)
        (q.volume,name,&m,&q.av,q.region,q.fractional);
    if(!rc) {
        struct ps1_blob_identity id={.size=sizeof(id)};
        rc=session.api->identity(&id);
        if(!rc && (!identity_valid(&id) || id.cd!=q.cd || id.region!=q.region ||
            id.fractional!=q.fractional || id.card_enabled!=q.card_enabled))rc=PS1_BLOB_CHANGED;
        if(!rc)session.identity=id;
    }
    if (rc) {
        /* Discard only the incomplete failed launch, never an active game.
         * Failed cleanup retains all memory and the owner's admission. */
        if (session.api->close(1)) { session.failed=1; rc=PS1_BLOB_ENGINE; session.busy=0; return rc; }
    } else session.active=1;
done:
    if (rc) release();
    session.busy=0; return rc;
}
int ps1_session_retained(void) { return session.held; }
static int ready(void)
{
    if (session.busy) return PS1_BLOB_BUSY;
    return session.active && !session.failed ? 0 : PS1_BLOB_ARGUMENT;
}
int ps1_session_video_buffer(uint16_t **pixels, uint32_t *capacity)
{
    int rc=ready(); if (rc) return rc;
    if (!outside(session.arena,session.arena_bytes,pixels,sizeof(*pixels)) ||
        !outside(session.arena,session.arena_bytes,capacity,sizeof(*capacity)) ||
        !apart((uintptr_t)pixels,sizeof(*pixels),(uintptr_t)capacity,sizeof(*capacity)) ||
        !apart((uintptr_t)&session,sizeof(session),(uintptr_t)pixels,sizeof(*pixels)) ||
        !apart((uintptr_t)&session,sizeof(session),(uintptr_t)capacity,sizeof(*capacity))) return PS1_BLOB_ARGUMENT;
    *pixels=session.memory.video; *capacity=session.memory.video_pixels; return 0;
}
int ps1_session_frame(uint16_t a, uint16_t b)
{
    int rc=ready(); if (rc) return rc;
    session.busy=1; rc=session.api->frame(a,b); if (rc) session.failed=1; session.busy=0; return rc;
}
static int metadata_output(const void *out,uint32_t bytes)
{
    if(((uintptr_t)out&3u) || !outside(session.arena,session.arena_bytes,out,bytes) ||
       !apart((uintptr_t)&session,sizeof(session),(uintptr_t)out,bytes) ||
       !apart((uintptr_t)session.volume,sizeof(*session.volume),(uintptr_t)out,bytes))return 0;
    const void *contexts[]={session.host_context,session.av_context,session.volume->ctx,
        session.owner.context,session.release_context};
    for(unsigned i=0;i<sizeof(contexts)/sizeof(contexts[0]);i++)
        if(contexts[i] && !apart((uintptr_t)contexts[i],1,(uintptr_t)out,bytes))return 0;
    return 1;
}
int ps1_session_identity(struct ps1_blob_identity *out)
{
    int rc=ready();if(rc)return rc;
    if(!metadata_output(out,sizeof(*out)) || out->size!=sizeof(*out))return PS1_BLOB_ARGUMENT;
    session.busy=1;rc=identity_check(out);session.busy=0;return rc;
}
int ps1_session_reset(void)
{
    int rc=ready(); if (rc) return rc;
    session.busy=1; rc=session.api->reset();
    if(rc!=PS1_BLOB_DIRTY)session.snapshot_used=0;
    if(!rc)rc=identity_check(0);
    if (rc && rc!=PS1_BLOB_DIRTY) session.failed=1;
    session.busy=0; return rc;
}
int ps1_session_card_dirty(void)
{
    int rc=ready(); if (rc) return rc;
    session.busy=1; rc=session.api->card_dirty(); session.busy=0; return rc;
}
int ps1_session_card_save(uint32_t slot)
{
    int rc=ready(); if (rc) return rc;
    session.busy=1; rc=session.api->card_save(slot); session.busy=0; return rc;
}
int ps1_session_snapshot_capture(void)
{
    int rc=ready(); if (rc) return rc;
    if(session.snapshot_used)return PS1_BLOB_BUSY;
    uint32_t used=0; session.busy=1;
    rc=identity_check(0);
    if(!rc)rc=session.api->snapshot_capture(session.memory.snapshot,session.memory.snapshot_bytes,
        session.memory.snapshot_work,session.memory.snapshot_work_bytes,&used);
    if(!rc && (!used || used>session.memory.snapshot_bytes)) {
        /* A successful core capture with an invalid published extent must not
         * become a usable firmware snapshot or leak its leased buffers. */
        if(session.api->snapshot_drop())session.failed=1;
        rc=PS1_BLOB_ENGINE;
    }
    if(!rc)session.snapshot_used=used;
    session.busy=0; return rc;
}
int ps1_session_snapshot_info(struct ps1_session_snapshot_info *out)
{
    int rc=ready();if(rc)return rc;
    if(!session.snapshot_used || !metadata_output(out,sizeof(*out)) || out->size!=sizeof(*out))return PS1_BLOB_ARGUMENT;
    session.busy=1;rc=identity_check(0);
    if(!rc) {
        struct ps1_session_snapshot_info info={.size=sizeof(info),.format=PS1_SESSION_SNAPSHOT_INFO_FORMAT,
            .bytes=session.snapshot_used,.capacity=session.memory.snapshot_bytes,.identity=session.identity};
        *out=info;
    }
    session.busy=0;return rc;
}
int ps1_session_snapshot_restore(void)
{
    int rc=ready(); if (rc) return rc;
    if(!session.snapshot_used)return PS1_BLOB_ARGUMENT;
    session.busy=1;rc=identity_check(0);if(!rc)rc=session.api->snapshot_restore();
    if (rc==PS1_BLOB_ENGINE || rc==PS1_BLOB_COLD) {session.failed=1;session.snapshot_used=0;}
    session.busy=0; return rc;
}
static void snapshot_target(unsigned kind,uint32_t slot,char directory[96],char name[16])
{
    static const char hex[]="0123456789ABCDEF";
    memcpy(directory,PS1_STATE_FILE_DIRECTORY,sizeof(PS1_STATE_FILE_DIRECTORY));
    if(!kind) {memcpy(name,PS1_STATE_FILE_EXPORT_NAME,sizeof(PS1_STATE_FILE_EXPORT_NAME));return;}
    unsigned n=sizeof(PS1_STATE_FILE_DIRECTORY)-1u;
    /* Eight 8.3-safe components retain all 256 hash bits, independent of path,
     * FAT placement and ISO/CUE aliases. The final profile is also 8.3-safe. */
    for(unsigned i=0;i<32;i++) {
        if(!(i&3u))directory[n++]='/';
        directory[n++]=hex[session.identity.media[i]>>4];
        directory[n++]=hex[session.identity.media[i]&15u];
    }
    directory[n++]='/';directory[n++]='P';
    directory[n++]=(char)('0'+session.identity.cd);directory[n++]=(char)('0'+session.identity.region);
    directory[n++]=(char)('0'+session.identity.fractional);directory[n++]=(char)('0'+session.identity.card_enabled);
    directory[n]=0;
    if(kind==2)memcpy(name,"SUSPEND.PS1",sizeof("SUSPEND.PS1"));
    else {memcpy(name,"SLOT0.PS1",sizeof("SLOT0.PS1"));name[4]=(char)('0'+slot);}
}
static int snapshot_store(unsigned kind,uint32_t slot)
{
    int rc=ready();if(rc)return rc;
    if(kind>2 || (kind==1 && slot>=PS1_SESSION_MANUAL_SLOTS) ||
       (kind!=1 && slot) || !session.snapshot_used)return PS1_BLOB_ARGUMENT;
    char directory[96],name[16];snapshot_target(kind,slot,directory,name);
    session.busy=1;uint32_t used=0;rc=identity_check(0);
    if(!rc)rc=session.api->snapshot_export(session.memory.export_buffer,session.memory.export_bytes,&used);
    if(!rc && (used!=PS1_STATE_FILE_HEADER+session.snapshot_used ||
       ps1_state_file_check(session.memory.export_buffer,used,&session.identity,session.snapshot_used))) {
        session.failed=1;rc=PS1_BLOB_ENGINE;
    }
    if(!rc && (session.host.mkpath(session.volume,directory) ||
       session.host.put(session.volume,directory,name,
           session.memory.export_buffer,used)))rc=PS1_BLOB_IO;
    session.busy=0;return rc;
}
int ps1_session_snapshot_export(void) {return snapshot_store(0,0);}
int ps1_session_snapshot_save(uint32_t slot) {return snapshot_store(1,slot);}
int ps1_session_snapshot_suspend(void) {return snapshot_store(2,0);}
static int snapshot_load(unsigned kind,uint32_t slot)
{
    int rc=ready();if(rc)return rc;
    if((kind!=1 && kind!=2) || (kind==1 && slot>=PS1_SESSION_MANUAL_SLOTS) || (kind==2 && slot))return PS1_BLOB_ARGUMENT;
    if(session.snapshot_used)return PS1_BLOB_BUSY; /* never replace a leased capture implicitly */
    char directory[96],name[16],path[128];snapshot_target(kind,slot,directory,name);
    size_t dn=strlen(directory),nn=strlen(name);
    memcpy(path,directory,dn);path[dn]='/';memcpy(path+dn+1,name,nn+1);
    session.busy=1;rc=identity_check(0);
    if(!rc) {int dirty=session.api->card_dirty();rc=dirty<0?dirty:dirty?PS1_BLOB_DIRTY:0;}
    fat_file file;
    if(!rc && fat_open(session.volume,path,&file))rc=PS1_BLOB_IO;
    if(!rc && (file.size<=PS1_STATE_FILE_HEADER || file.size>session.memory.export_bytes))rc=PS1_BLOB_CHANGED;
    for(uint32_t at=0;!rc && at<file.size;) {
        uint32_t n=file.size-at;if(n>32768u)n=32768u;
        /* Bound each SD interval and use the existing output-free watchdog
         * heartbeat while admission and both busy guards stay held. */
        if(session.host.log && session.host.log(session.host.context,1,"",0)) {rc=PS1_BLOB_IO;break;}
        if(fat_read(&file,at,(uint8_t *)session.memory.export_buffer+at,n)!=n)rc=PS1_BLOB_IO;
        at+=n;
    }
    uint32_t used=0;
    if(!rc && ps1_state_file_check(session.memory.export_buffer,file.size,&session.identity,
        file.size-PS1_STATE_FILE_HEADER))rc=PS1_BLOB_CHANGED;
    if(!rc)rc=session.api->snapshot_import(session.memory.export_buffer,file.size,
        session.memory.snapshot,session.memory.snapshot_bytes,
        session.memory.snapshot_work,session.memory.snapshot_work_bytes,&used);
    if(!rc && (!used || used>session.memory.snapshot_bytes || used!=file.size-PS1_STATE_FILE_HEADER)) {
        if(session.api->snapshot_drop())session.failed=1;
        rc=PS1_BLOB_ENGINE;
    }
    if(!rc) {
        session.snapshot_used=used;rc=session.api->snapshot_restore();
        if(rc==PS1_BLOB_ENGINE || rc==PS1_BLOB_COLD) {session.failed=1;session.snapshot_used=0;}
    }
    session.busy=0;return rc;
}
int ps1_session_snapshot_load(uint32_t slot) {return snapshot_load(1,slot);}
int ps1_session_snapshot_resume(void) {return snapshot_load(2,0);}
int ps1_session_snapshot_drop(void)
{
    int rc=ready(); if (rc) return rc;
    session.busy=1;rc=session.api->snapshot_drop();
    if(!rc)session.snapshot_used=0;
    session.busy=0;return rc;
}
int ps1_session_end(uint32_t discard)
{
    if (session.busy) return PS1_BLOB_BUSY;
    if (discard>1) return PS1_BLOB_ARGUMENT;
    if (!session.held) return 0;
    session.busy=1; int rc=session.api ? session.api->close(discard) : 0;
    if (!rc) release();
    else if (rc!=PS1_BLOB_DIRTY && rc!=PS1_BLOB_BUSY) session.failed=1;
    session.busy=0; return rc;
}
