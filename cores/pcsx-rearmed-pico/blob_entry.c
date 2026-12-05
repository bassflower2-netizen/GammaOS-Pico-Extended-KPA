/* SPDX-License-Identifier: GPL-2.0-or-later; actual machine overlay boundary. */
#include "ps1_blob_abi.h"
#include "blob_runtime.h"
#include "pcsx_memory.h"
#include "pcsx_machine.h"
#include "pcsx_bios.h"
#include "pcsx_spu.h"
#include "pcsx_gpu.h"
#include "pcsx_io.h"
#include "pcsx_runtime.h"
#include "pcsx_exe.h"
#include "pcsx_cd.h"
#include "pcsx_snapshot.h"
#include "pcsx_state.h"
#include "blob_hash.h"
#include "blob_media.h"
#include "blob_build_id.h"
#include "../../emu/ps1/ps1_cards.h"
#include "../../emu/ps1/ps1_state_file.h"
#include "r3000a.h"
#include "psxinterpreter.h"
#include "psxcounters.h"
#include <string.h>
static int ready, opened, busy, failed, presenting;
static unsigned notices;
static struct ps1_blob_av av;
static struct ps1_blob_memory memory;
static fat_vol *session_volume;
static char session_path[512];
static uint32_t session_region,session_fractional;
static int session_cd;
static uint64_t session_generation;
static struct pcsx_pico_snapshot_id session_id;
static uint8_t session_content[32];
static struct ps1_blob_host host;
static const uint8_t build_id[32]=PS1_BLOB_BUILD_ID;
static struct {
    void *record, *work; uint32_t capacity, work_bytes, used; uint8_t digest[32];
} snapshot;
static void snapshot_forget(void) { memset(&snapshot,0,sizeof(snapshot)); }
static void session_clear(void)
{
    opened=failed=presenting=0;session_volume=NULL;snapshot_forget();
    memset(session_path,0,sizeof(session_path));session_region=session_fractional=0;session_cd=0;
    memset(session_content,0,sizeof(session_content));
    memset(&session_id,0,sizeof(session_id));memset(&av,0,sizeof(av));memset(&memory,0,sizeof(memory));
}
static void bind_identity(const char *name,const fat_file *file,uint32_t region,uint32_t fractional)
{
    Ps1BlobHash h;uint32_t geometry[]={file->v->part_lba,file->v->fat_start,file->v->data_start,
        file->first_clus,file->size,region,fractional};
    ++session_generation;memcpy(session_id.build,build_id,sizeof(build_id));
    ps1_blob_hash_init(&h);ps1_blob_hash_update(&h,build_id,sizeof(build_id));
    ps1_blob_hash_update(&h,(const uint8_t *)&session_generation,sizeof(session_generation));
    ps1_blob_hash_update(&h,(const uint8_t *)geometry,sizeof(geometry));
    ps1_blob_hash_update(&h,(const uint8_t *)name,strlen(name)+1);
    ps1_blob_hash_update(&h,session_content,sizeof(session_content));
    memcpy(session_id.media,ps1_blob_hash_final(&h),32);
}
#ifdef PCSX_BLOB_NEWLIB
extern void __libc_init_array(void);
typedef char arm32_abi[(sizeof(void *) == 4 && sizeof(struct ps1_blob_exports) == 72 &&
    sizeof(struct ps1_blob_identity) == 88 &&
    sizeof(struct ps1_blob_host) == 24 && sizeof(struct ps1_blob_memory) == 52 &&
    sizeof(struct ps1_blob_requirements) == 36 && PS1_BLOB_CARD_BYTES == PCSX_CARD_BYTES) ? 1 : -1];
int fat_wr_put(fat_vol *v, const char *d, const char *n, const void *p, uint32_t bytes)
{ return ready && host.put ? host.put(v, d, n, p, bytes) : -1; }
int fat_wr_mkpath(fat_vol *v, const char *p)
{ return ready && host.mkpath ? host.mkpath(v, p) : -1; }
#endif
static int overlap(const void *a, size_t n, const void *b, size_t m)
{ uintptr_t x = (uintptr_t)a, y = (uintptr_t)b; return n && m && (x <= y ? y - x < n : x - y < m); }
static int external(const void *p, size_t n)
{
    return p && n <= UINTPTR_MAX - (uintptr_t)p &&
        !overlap(p, n, (void *)(uintptr_t)PS1_BLOB_VMA, PS1_BLOB_SLOT_BYTES) &&
        !ps1_blob_heap_overlaps(p, n) && (!opened ||
        (!overlap(p,n,memory.cpu,pcsx_pico_memory_bytes()) && !overlap(p,n,memory.spu,pcsx_pico_spu_bytes()) &&
         !overlap(p,n,memory.gpu,pcsx_pico_gpu_bytes()) && !overlap(p,n,memory.font,pcsx_pico_bios_bytes()) &&
         !overlap(p,n,memory.card_work,memory.card_enabled ? PS1_BLOB_CARD_WORK_BYTES : 0) &&
         !overlap(p,n,session_volume,sizeof(*session_volume)) &&
         !overlap(p,n,av.context,av.context ? 1 : 0) &&
         !overlap(p,n,session_volume->ctx,session_volume->ctx ? 1 : 0) &&
         !overlap(p,n,snapshot.record,snapshot.capacity) && !overlap(p,n,snapshot.work,snapshot.work_bytes)));
}
static int32_t requirements(struct ps1_blob_requirements *r)
{
    if (busy) return PS1_BLOB_BUSY;
    if (!external(r, sizeof(*r)) || r->size != sizeof(*r)) return PS1_BLOB_ARGUMENT;
    *r = (struct ps1_blob_requirements){sizeof(*r), pcsx_pico_memory_bytes(), pcsx_pico_spu_bytes(),
        pcsx_pico_gpu_bytes(), pcsx_pico_bios_bytes(), 65536, PS1_BLOB_CARD_WORK_BYTES,
        PCSX_SNAPSHOT_MIN_BYTES, pcsx_pico_snapshot_scratch_bytes()};
    return 0;
}
static int32_t identity(struct ps1_blob_identity *out)
{
    if(busy)return PS1_BLOB_BUSY;
    if(!opened || failed || ((uintptr_t)out&3u) || !external(out,sizeof(*out)) ||
       out->size!=sizeof(*out))return PS1_BLOB_ARGUMENT;
    struct ps1_blob_identity id={.size=sizeof(id),.format=PS1_BLOB_IDENTITY_FORMAT,
        .cd=(uint32_t)session_cd,.region=session_region,.fractional=session_fractional,
        .card_enabled=memory.card_enabled};
    memcpy(id.build,build_id,sizeof id.build);memcpy(id.media,session_content,sizeof id.media);
    *out=id;return 0;
}
static int32_t init(void *heap, uint32_t n, const struct ps1_blob_host *h)
{
    if (busy || ready) return PS1_BLOB_BUSY;
    if (!external(heap,n) || !external(h,sizeof(*h)) || h->size != sizeof(*h) || !h->fatal ||
        overlap(heap,n,h,sizeof(*h)) || (h->context && overlap(heap,n,h->context,1))) return PS1_BLOB_ARGUMENT;
    if (ps1_blob_heap_bind(heap,n,h)) return PS1_BLOB_ARGUMENT;
    host = *h;
#ifdef PCSX_BLOB_NEWLIB
    __libc_init_array();
#endif
    ready = 1; return 0;
}
static void frame_notice(void *ctx, unsigned frame, unsigned cycle) { (void)ctx; (void)frame; (void)cycle; notices++; }
static void video(void *ctx, const struct pcsx_pico_frame *f)
{
    (void)ctx;
    /* Native vblank can refresh an invalidated renderer cache during guest
     * execution. Publish only the explicit parked frame present below, while
     * consuming the view synchronously; never retain a VRAM pointer. */
    if (!presenting) return;
    struct ps1_blob_frame view = {f->pixels,f->available,f->stride_bytes,f->bgr24,f->x,f->y,f->w,f->h,f->output_w,f->output_h};
    av.video(av.context,&view);
}
static void audio(void *ctx, const int16_t *p, unsigned n) { (void)ctx; av.audio(av.context,p,n); }
/* Caller holds busy continuously, including reset's close/reopen interval. */
static int32_t close_owned(uint32_t discard)
{
    if (discard > 1) return PS1_BLOB_ARGUMENT;
    if (!opened) return 0;
    int rc = pcsx_pico_machine_close(discard);
    if (!rc) session_clear();
    else if (rc!=PCSX_MACHINE_BUSY && rc!=PCSX_MACHINE_DIRTY) failed=1;
    if (rc==PCSX_MACHINE_DIRTY) return PS1_BLOB_DIRTY;
    if (rc==PCSX_MACHINE_BUSY) return PS1_BLOB_BUSY;
    return rc ? PS1_BLOB_ENGINE : 0;
}
static int32_t close_machine(uint32_t discard)
{
    if (busy) return PS1_BLOB_BUSY;
    busy=1;int32_t rc=close_owned(discard);busy=0;return rc;
}
/* An empty standard-output write is a cooperative, output-free heartbeat. */
static int media_tick(void *context)
{
    (void)context;static const char empty[]="";
    return host.log && host.log(host.context,1,empty,0)!=0;
}
static int32_t open_owned(void *volume, const char *path, const struct ps1_blob_memory *m,
    const struct ps1_blob_av *cb, uint32_t region, uint32_t fractional, int selected_cd,const uint8_t *expected)
{
    char name[512]; fat_file file;uint8_t content[32];
    if (opened) return PS1_BLOB_BUSY;
    if (session_generation==UINT64_MAX) return PS1_BLOB_ENGINE;
    if (!ready || region > 1 || fractional > 1 || !external(m,sizeof(*m)) || m->size != sizeof(*m) ||
        !external(cb,sizeof(*cb)) || cb->size != sizeof(*cb) || !cb->video || !cb->audio ||
        !external(volume,sizeof(fat_vol)) || !((fat_vol *)volume)->mounted || !external(path,1) || path[0] != '/') return PS1_BLOB_ARGUMENT;
    unsigned len = 0; while (len < sizeof(name) && path[len]) { name[len] = path[len]; len++; }
    if (len == sizeof(name)) return PS1_BLOB_ARGUMENT;
    name[len] = 0;
    if (m->card_enabled>3 || (m->card_create & ~m->card_enabled) ||
        (!m->card_enabled && (m->card_work || m->card_work_bytes))) return PS1_BLOB_ARGUMENT;
    void *areas[] = {m->cpu,m->spu,m->gpu,m->font,m->card_work};
    size_t need[] = {pcsx_pico_memory_bytes(),pcsx_pico_spu_bytes(),pcsx_pico_gpu_bytes(),pcsx_pico_bios_bytes(),
        m->card_enabled ? PS1_BLOB_CARD_WORK_BYTES : 0};
    uint32_t have[] = {m->cpu_bytes,m->spu_bytes,m->gpu_bytes,m->font_bytes,m->card_work_bytes};
    const unsigned align[] = {63,15,63,15,15};
    for (unsigned i=0;i<5;i++) {
        if (!need[i]) continue;
        if (!external(areas[i],need[i]) || have[i]<need[i] || ((uintptr_t)areas[i]&align[i]) ||
            overlap(areas[i],need[i],volume,sizeof(fat_vol)) || overlap(areas[i],need[i],m,sizeof(*m)) ||
            overlap(areas[i],need[i],cb,sizeof(*cb)) || (cb->context && overlap(areas[i],need[i],cb->context,1))) return PS1_BLOB_ARGUMENT;
        for (unsigned j=0;j<i;j++) if (overlap(areas[i],need[i],areas[j],need[j])) return PS1_BLOB_ARGUMENT;
    }
    if (pcsx_pico_memory_state()!=PCSX_MEMORY_CLOSED) return PS1_BLOB_BUSY;
    if (fat_open(volume,name,&file)) return PS1_BLOB_ARGUMENT;
    int identity_rc=ps1_blob_media_identity(volume,name,(unsigned)selected_cd,content,media_tick,NULL);
    if(identity_rc)return expected && identity_rc==PS1_ISO_IO?PS1_BLOB_IO:PS1_BLOB_ENGINE;
    if(expected && memcmp(expected,content,sizeof content))return PS1_BLOB_CHANGED;
    const void *cards[2]={NULL,NULL};
    for (unsigned i=0;i<2;i++) if ((m->card_enabled & (1u<<i)) && !(m->card_create & (1u<<i))) {
        void *image=(uint8_t *)m->card_work+i*PS1_BLOB_CARD_BYTES;
        int rc=ps1_card_sd_read(volume,i,image,PS1_BLOB_CARD_BYTES);
        if (rc) {
            memset(m->card_work,0,PS1_BLOB_CARD_WORK_BYTES);
            return rc==PS1_CARD_FORMAT ? PS1_BLOB_CARD_FORMAT : PS1_BLOB_IO;
        }
        cards[i]=image;
    }
    av=*cb; memory=*m; session_volume=volume;
    int rc=pcsx_pico_memory_open(m->cpu,m->cpu_bytes);
    if (!rc) rc=pcsx_pico_bios_prepare(m->font,m->font_bytes,region,fractional);
    if (!rc) rc=pcsx_pico_spu_open(m->spu,m->spu_bytes,audio,NULL);
    if (!rc) rc=pcsx_pico_gpu_open(m->gpu,m->gpu_bytes,video,NULL);
    if (!rc) rc=pcsx_pico_io_open(cards[0],cards[1],PCSX_CARD_BYTES,m->card_enabled);
    if (!rc) rc=pcsx_pico_runtime_open(frame_notice,NULL,NULL);
    if (!rc && selected_cd) rc=pcsx_pico_cd_open_path(volume,name);
    if (!rc) rc=pcsx_pico_bios_boot_state();
    if (!rc && selected_cd) {
        rc=pcsx_pico_cd_boot_begin();
        if (!rc) {
            /* Execute the real reset-vector HLE trap. It loads SYSTEM.CNF's
             * EXE through the selected ISO, then publishes guest PC/GP/SP.
             * A partial load must close cold, never reach frame execution. */
            psxInt.ExecuteBlock(&psxRegs,EXEC_CALLER_OTHER);
            if (pcsx_pico_cd_boot_status()!=PCSX_CD_BOOT_COMPLETE || pcsx_pico_cd_boot_error() ||
                psxRegs.stop || pcsx_pico_runtime_error()) rc=1;
        }
    } else if (!rc) rc=pcsx_pico_load_exe(&file);
    psxRegs.stop=1;
    /* HLE bootstrap queues complete GPU commands before the first guest
     * frame. Drain them through the normal parked renderer before publishing
     * a cold session, so immediate import/restore sees a quiescent GPU. The
     * explicit-present gate stays off: no frontend AV callback is emitted. */
    if(!rc && !pcsx_pico_gpu_snapshot_ready()) {
        rc=pcsx_pico_gpu_present();
        if(!rc && !pcsx_pico_gpu_snapshot_ready())rc=PCSX_GPU_ENGINE;
    }
    if (rc) {
        int cleanup=pcsx_pico_machine_close(1);
        opened=cleanup!=0; failed=opened;
        if (!opened) session_clear();
        return PS1_BLOB_ENGINE;
    }
    memcpy(session_content,content,sizeof session_content);
    bind_identity(name,&file,region,fractional);
    memcpy(session_path,name,len+1);session_region=region;session_fractional=fractional;session_cd=selected_cd;
    opened=1; failed=0; return 0;
}
static int32_t open_machine(void *volume, const char *path, const struct ps1_blob_memory *m,
    const struct ps1_blob_av *cb, uint32_t region, uint32_t fractional, int selected_cd)
{
    if (busy || opened) return PS1_BLOB_BUSY;
    busy=1;int32_t rc=open_owned(volume,path,m,cb,region,fractional,selected_cd,NULL);busy=0;return rc;
}
static int32_t open_exe(void *volume, const char *path, const struct ps1_blob_memory *m,
    const struct ps1_blob_av *cb, uint32_t region, uint32_t fractional)
{ return open_machine(volume,path,m,cb,region,fractional,0); }
static int32_t open_cd(void *volume, const char *path, const struct ps1_blob_memory *m,
    const struct ps1_blob_av *cb, uint32_t region, uint32_t fractional)
{ return open_machine(volume,path,m,cb,region,fractional,1); }
static int32_t reset(void)
{
    if (busy) return PS1_BLOB_BUSY;
    if (!opened || failed) return PS1_BLOB_ARGUMENT;
    if (pcsx_pico_card_dirty()) return PS1_BLOB_DIRTY;
    if (session_generation==UINT64_MAX) return PS1_BLOB_ENGINE;
    /* Save descriptors on the worker stack before close clears the session.
     * These copies retain only caller-owned storage, never core view pointers. */
    struct ps1_blob_memory m=memory;struct ps1_blob_av cb=av;
    fat_vol *v=session_volume;char name[sizeof(session_path)];memcpy(name,session_path,sizeof(name));
    uint32_t region=session_region,fractional=session_fractional;int cd=session_cd;
    uint8_t expected[32];memcpy(expected,session_content,sizeof expected);
    m.card_create=0; /* Formatting is an explicit initial-open choice only. */
    busy=1;int32_t rc=close_owned(0);
    if (!rc) {
        rc=open_owned(v,name,&m,&cb,region,fractional,cd,expected);
        if (rc==PS1_BLOB_ARGUMENT) rc=PS1_BLOB_IO; /* retained file/volume unavailable */
    }
    busy=0;return rc;
}
static int32_t card_dirty(void)
{
    if (busy) return PS1_BLOB_BUSY;
    if (!opened) return PS1_BLOB_ARGUMENT;
    return (int32_t)pcsx_pico_card_dirty();
}
static int32_t card_save(uint32_t slot)
{
    if (busy) return PS1_BLOB_BUSY;
    if (!opened || slot>1 || !(memory.card_enabled & (1u<<slot))) return PS1_BLOB_ARGUMENT;
    if (!(pcsx_pico_card_dirty() & (1u<<slot))) return 0;
    busy=1;
    void *image=(uint8_t *)memory.card_work+slot*PS1_BLOB_CARD_BYTES;
    uint64_t revision;
    int rc=pcsx_pico_card_copy(slot,image,PS1_BLOB_CARD_BYTES,&revision);
    if (!rc) {
        if (ps1_card_sd_write(session_volume,slot,image,PS1_BLOB_CARD_BYTES)) { busy=0; return PS1_BLOB_IO; }
        rc=pcsx_pico_card_ack(slot,revision);
    }
    busy=0;
    return !rc ? 0 : rc==PCSX_IO_DIRTY ? PS1_BLOB_DIRTY : PS1_BLOB_ENGINE;
}
static int32_t snapshot_drop(void)
{
    if (busy) return PS1_BLOB_BUSY;
    snapshot_forget();return 0;
}
static int32_t snapshot_capture(void *record,uint32_t capacity,void *work,uint32_t work_bytes,uint32_t *used)
{
    if (busy || snapshot.record) return PS1_BLOB_BUSY;
    size_t required=pcsx_pico_snapshot_scratch_bytes();
    if (!opened || failed || !pcsx_pico_cd_live() || pcsx_pico_cd_boot_status()!=PCSX_CD_BOOT_COMPLETE ||
        capacity<PCSX_SNAPSHOT_MIN_BYTES || capacity>PCSX_STATE_MAX_BYTES || work_bytes<required ||
        ((uintptr_t)work&63u) || !external(record,capacity) || !external(work,required) || !external(used,sizeof(*used)) ||
        overlap(record,capacity,work,required) || overlap(record,capacity,used,sizeof(*used)) ||
        overlap(work,required,used,sizeof(*used))) return PS1_BLOB_ARGUMENT;
    busy=1;size_t n=0;
    int rc=pcsx_pico_snapshot_capture(record,capacity,work,required,&session_id,&n);
    if (!rc) {
        Ps1BlobHash h;ps1_blob_hash_init(&h);ps1_blob_hash_update(&h,record,n);
        snapshot.record=record;snapshot.work=work;snapshot.capacity=capacity;snapshot.work_bytes=required;snapshot.used=n;
        memcpy(snapshot.digest,ps1_blob_hash_final(&h),32);*used=(uint32_t)n;
    } else if (rc==PCSX_SNAPSHOT_ENGINE) failed=1;
    busy=0;
    return !rc ? 0 : rc==PCSX_SNAPSHOT_BUSY ? PS1_BLOB_BUSY : rc==PCSX_SNAPSHOT_ARGUMENT ? PS1_BLOB_ARGUMENT : PS1_BLOB_ENGINE;
}
static int32_t snapshot_restore(void)
{
    if (busy) return PS1_BLOB_BUSY;
    if (!opened || failed || !snapshot.record) return PS1_BLOB_ARGUMENT;
    busy=1;Ps1BlobHash h;ps1_blob_hash_init(&h);ps1_blob_hash_update(&h,snapshot.record,snapshot.used);
    if (memcmp(snapshot.digest,ps1_blob_hash_final(&h),32)) {busy=0;return PS1_BLOB_CHANGED;}
    int rc=pcsx_pico_snapshot_restore(snapshot.record,snapshot.used,snapshot.work,snapshot.work_bytes,&session_id);
    if (rc==PCSX_SNAPSHOT_COLD) session_clear();
    else if (rc==PCSX_SNAPSHOT_ENGINE) {failed=1;snapshot_forget();}
    busy=0;
    if (!rc) return 0;
    if (rc==PCSX_SNAPSHOT_COLD) return PS1_BLOB_COLD;
    if (rc==PCSX_SNAPSHOT_BUSY) return PS1_BLOB_BUSY;
    if (rc==PCSX_SNAPSHOT_ARGUMENT) return PS1_BLOB_ARGUMENT;
    return rc==PCSX_SNAPSHOT_ENGINE ? PS1_BLOB_ENGINE : PS1_BLOB_CHANGED;
}
static int32_t snapshot_export(void *destination,uint32_t capacity,uint32_t *used)
{
    if(busy)return PS1_BLOB_BUSY;
    if(!opened||failed||!snapshot.record||capacity<PS1_STATE_FILE_HEADER||
       snapshot.used>capacity-PS1_STATE_FILE_HEADER||!external(destination,capacity)||
       !external(used,sizeof(*used))||((uintptr_t)used&3u)||
       overlap(destination,capacity,used,sizeof(*used)))return PS1_BLOB_ARGUMENT;
    busy=1;Ps1BlobHash hash;ps1_blob_hash_init(&hash);
    ps1_blob_hash_update(&hash,snapshot.record,snapshot.used);
    int rc=PS1_BLOB_CHANGED;
    if(!memcmp(snapshot.digest,ps1_blob_hash_final(&hash),32) &&
       !pcsx_pico_snapshot_check(snapshot.record,snapshot.used,&session_id)) {
        struct ps1_blob_identity id={.size=sizeof(id),.format=PS1_BLOB_IDENTITY_FORMAT,
            .cd=(uint32_t)session_cd,.region=session_region,.fractional=session_fractional,
            .card_enabled=memory.card_enabled};
        memcpy(id.build,build_id,32);memcpy(id.media,session_content,32);
        rc=ps1_state_file_pack(destination,capacity,&id,snapshot.record,snapshot.used,used);
    }
    busy=0;return rc;
}
static int32_t snapshot_import(const void *image,uint32_t bytes,void *record,uint32_t capacity,
    void *work,uint32_t work_bytes,uint32_t *used)
{
    if(busy || snapshot.record)return PS1_BLOB_BUSY;
    size_t required=pcsx_pico_snapshot_scratch_bytes();
    if(!opened || failed || bytes<PS1_STATE_FILE_HEADER+PCSX_SNAPSHOT_HEADER_BYTES ||
       capacity<PCSX_SNAPSHOT_MIN_BYTES || capacity>PCSX_STATE_MAX_BYTES ||
       bytes-PS1_STATE_FILE_HEADER>capacity || work_bytes<required || ((uintptr_t)work&63u) ||
       !external(image,bytes) || !external(record,capacity) || !external(work,required) ||
       !external(used,sizeof(*used)) || ((uintptr_t)used&3u) ||
       overlap(image,bytes,record,capacity) || overlap(image,bytes,work,required) ||
       overlap(image,bytes,used,sizeof(*used)) || overlap(record,capacity,work,required) ||
       overlap(record,capacity,used,sizeof(*used)) || overlap(work,required,used,sizeof(*used))) return PS1_BLOB_ARGUMENT;
    if(pcsx_pico_card_dirty())return PS1_BLOB_DIRTY;
    busy=1;uint32_t n=bytes-PS1_STATE_FILE_HEADER;
    struct ps1_blob_identity id={.size=sizeof(id),.format=PS1_BLOB_IDENTITY_FORMAT,
        .cd=(uint32_t)session_cd,.region=session_region,.fractional=session_fractional,.card_enabled=memory.card_enabled};
    memcpy(id.build,build_id,32);memcpy(id.media,session_content,32);
    int rc=ps1_state_file_check(image,bytes,&id,n);
    void *token=NULL;
    if(!rc && (pcsx_pico_state_begin(work,required,PCSX_STATE_WRITE,&token) ||
       pcsx_pico_state_abort(token)))rc=PS1_BLOB_ARGUMENT;
    token=NULL;
    if(!rc && (pcsx_pico_state_begin(used,sizeof(*used),PCSX_STATE_WRITE,&token) ||
       pcsx_pico_state_abort(token)))rc=PS1_BLOB_ARGUMENT;
    if(!rc) {
        int check=pcsx_pico_snapshot_rebind(record,capacity,(const uint8_t *)image+PS1_STATE_FILE_HEADER,n,&session_id);
        rc=check==PCSX_SNAPSHOT_DIRTY?PS1_BLOB_DIRTY:check==PCSX_SNAPSHOT_BUSY?PS1_BLOB_BUSY:
            check==PCSX_SNAPSHOT_ARGUMENT?PS1_BLOB_ARGUMENT:check?PS1_BLOB_CHANGED:0;
    }
    if(!rc) {
        Ps1BlobHash hash;ps1_blob_hash_init(&hash);ps1_blob_hash_update(&hash,record,n);
        snapshot.record=record;snapshot.work=work;snapshot.capacity=capacity;snapshot.work_bytes=required;snapshot.used=n;
        memcpy(snapshot.digest,ps1_blob_hash_final(&hash),32);*used=n;
    }
    busy=0;return rc;
}
static int32_t frame(uint16_t a, uint16_t b)
{
    if (busy) return PS1_BLOB_BUSY;
    if (!opened || failed) return PS1_BLOB_ARGUMENT;
    busy=1;
    int rc=pcsx_pico_pad_set(0,a,1) || pcsx_pico_pad_set(1,b,1);
    unsigned first=notices;
    psxRegs.stop=0;
    for (unsigned i=0;!rc && i<1000000 && notices==first && !psxRegs.stop;i++)
        psxInt.ExecuteBlock(&psxRegs,EXEC_CALLER_OTHER);
    if (notices==first || psxRegs.stop || pcsx_pico_runtime_error()) rc=1;
    psxRegs.stop=1;
    int sound_rc=0, video_rc=0;
    if (!rc) {
        sound_rc=pcsx_pico_spu_flush(psxRegs.cycle);
        if (!sound_rc) {presenting=1;video_rc=pcsx_pico_gpu_present();presenting=0;}
        if(sound_rc||video_rc)rc=1;
    }
    failed=rc!=0; busy=0;
    return rc ? PS1_BLOB_ENGINE : 0;
}
static const struct ps1_blob_exports api={PS1_BLOB_MAGIC,PS1_BLOB_VERSION,sizeof(api),requirements,init,open_exe,frame,close_machine,open_cd,card_dirty,card_save,snapshot_capture,snapshot_restore,snapshot_drop,reset,identity,snapshot_export,snapshot_import};
const struct ps1_blob_exports *ps1_blob_entry(void) { return &api; }
