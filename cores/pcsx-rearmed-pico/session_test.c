/* SPDX-License-Identifier: GPL-2.0-or-later; frontend failure-contract tests.
 * Only the overlay API and physical reservation are simulated here. Native
 * blob_test owner mode separately executes the real firmware loader/engine. */
#include "../../emu/ps1/ps1_kpa_owner.h"
#include "../../emu/gba/emu_ownership.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void *arena; static uint32_t arena_bytes=32u*1024u*1024u;
static unsigned reservations,loads,inits,opens,closes,frames,releases,prepares;
static int prepare_error;
static int critical_depth,unavailable,load_error,requirements_error,init_error,open_error,close_error,frame_error,save_error;
static unsigned dirty,captured;
static int identity_mode;
static int capture_mode,drop_error;
static int export_error,write_error,export_bad_frame;
static unsigned export_dirs,export_puts;
static const char *expected_directory=PS1_STATE_FILE_DIRECTORY;
static const char *expected_name=PS1_STATE_FILE_EXPORT_NAME;
static void *captured_record;
static uint32_t captured_bytes;
static struct ps1_blob_identity launch_id;
static struct ps1_blob_requirements needs={sizeof(needs),4096,1024,4096,1024,65536,
    PS1_BLOB_CARD_WORK_BYTES,8192,4096};
void enter_critical_section(void) { assert(critical_depth++==0); }
void exit_critical_section(void) { assert(--critical_depth==0); }
static void excluded(void)
{
    for (int id=EMU_CORE_GBA;id<EMU_CORE_COUNT;id++) assert(!emu_core_acquire((enum emu_core_id)id));
    emu_core_release(EMU_CORE_NEO); assert(!emu_core_acquire(EMU_CORE_GBA));
}
static void reentry(void)
{
    excluded(); assert(ps1_kpa_begin(0)==PS1_BLOB_BUSY);
    assert(ps1_session_frame(0,0)==PS1_BLOB_BUSY && ps1_session_end(1)==PS1_BLOB_BUSY);
    assert(ps1_session_reset()==PS1_BLOB_BUSY && ps1_session_card_dirty()==PS1_BLOB_BUSY);
    assert(ps1_session_card_save(0)==PS1_BLOB_BUSY && ps1_session_snapshot_capture()==PS1_BLOB_BUSY);
    assert(ps1_session_snapshot_restore()==PS1_BLOB_BUSY && ps1_session_snapshot_drop()==PS1_BLOB_BUSY);
    assert(ps1_session_video_buffer(0,0)==PS1_BLOB_BUSY);
    assert(ps1_session_identity(0)==PS1_BLOB_BUSY);
    assert(ps1_session_snapshot_info(0)==PS1_BLOB_BUSY);
    assert(ps1_session_snapshot_export()==PS1_BLOB_BUSY);
    assert(ps1_session_snapshot_save(0)==PS1_BLOB_BUSY && ps1_session_snapshot_suspend()==PS1_BLOB_BUSY);
    assert(ps1_session_snapshot_load(0)==PS1_BLOB_BUSY && ps1_session_snapshot_resume()==PS1_BLOB_BUSY);
}
static void before_release(void *context) {assert(context==&releases);reentry();++releases;}
static int after_acquire(void *context) {assert(context==&releases);reentry();++prepares;return prepare_error;}
void *ayaneo_extended_arena_reserve(unsigned int *bytes)
{
    ++reservations; reentry(); *bytes=unavailable ? 0 : arena_bytes; return unavailable ? 0 : arena;
}
static int32_t requirements(struct ps1_blob_requirements *r)
{ reentry(); assert(r->size==sizeof(*r)); *r=needs; return requirements_error; }
static int32_t init(void *heap,uint32_t bytes,const struct ps1_blob_host *h)
{ reentry(); assert(heap && !((uintptr_t)heap&63u) && bytes>=PS1_SESSION_HEAP_MIN && h->fatal);++inits;return init_error; }
static int32_t open_machine(void *v,const char *path,const struct ps1_blob_memory *m,
    const struct ps1_blob_av *av,uint32_t region,uint32_t fractional)
{
    reentry(); assert(v && !strcmp(path,"/roms/ps1/TEST.EXE") && m->size==sizeof(*m));
    assert(av->video && av->audio && region==1 && fractional==1);
    assert(!((uintptr_t)m->cpu&63u) && !((uintptr_t)m->gpu&63u));
    if (m->card_enabled) assert(m->card_work && m->card_work_bytes==PS1_BLOB_CARD_WORK_BYTES);
    else assert(!m->card_work && !m->card_work_bytes && !m->card_create);
    dirty=m->card_create;captured=0;
    launch_id=(struct ps1_blob_identity){.size=sizeof(launch_id),.format=PS1_BLOB_IDENTITY_FORMAT,
        .cd=0,.region=region,.fractional=fractional,.card_enabled=m->card_enabled};
    memset(launch_id.build,0x41,32);memset(launch_id.media,0x52,32);
    ++opens;return open_error;
}
static int32_t frame(uint16_t a,uint16_t b) { (void)a;(void)b;reentry();++frames;return frame_error; }
static int32_t close_machine(uint32_t discard)
{
    reentry();++closes;if(close_error)return close_error;
    if(dirty && !discard)return PS1_BLOB_DIRTY;
    dirty=captured=0;return 0;
}
static int32_t card_dirty(void) {reentry();return (int32_t)dirty;}
static int32_t card_save(uint32_t slot)
{reentry();if(slot>1)return PS1_BLOB_ARGUMENT;if(save_error)return save_error;dirty&=~(1u<<slot);return 0;}
static int32_t capture(void *record,uint32_t bytes,void *work,uint32_t work_bytes,uint32_t *used)
{
    reentry();assert(record && work && bytes==needs.snapshot_min && work_bytes==needs.snapshot_work);
    if(captured)return PS1_BLOB_BUSY;
    captured=1;captured_record=record;captured_bytes=bytes;
    *used=capture_mode==1?0:capture_mode==2?bytes+1:capture_mode==3?(uint32_t)-1:bytes;return 0;
}
static int32_t restore(void) {reentry();return captured ? 0 : PS1_BLOB_ARGUMENT;}
static int32_t drop(void) {reentry();if(drop_error)return drop_error;captured=0;return 0;}
static int32_t reset(void) {reentry();if(dirty)return PS1_BLOB_DIRTY;captured=0;return 0;}
static int32_t identity(struct ps1_blob_identity *out)
{
    reentry();assert(out&&out->size==sizeof(*out));*out=launch_id;
    if(identity_mode==1)out->media[0]^=1;
    if(identity_mode==2)out->region^=1;
    if(identity_mode==3)out->format++;
    if(identity_mode==4)memset(out->media,0,32);
    return 0;
}
static int32_t snapshot_export(void *buffer,uint32_t capacity,uint32_t *used)
{
    reentry();if(!captured)return PS1_BLOB_ARGUMENT;
    if(export_error)return export_error;
    assert(buffer!=captured_record&&capacity==needs.snapshot_min+PS1_STATE_FILE_HEADER);
    int rc=ps1_state_file_pack(buffer,capacity,&launch_id,captured_record,captured_bytes,used);
    if(!rc && export_bad_frame==1)((uint8_t *)buffer)[144]^=1;
    if(!rc && export_bad_frame==2)*used=0;
    if(!rc && export_bad_frame==3)*used=capacity+1;
    return rc;
}
static int32_t snapshot_import(const void *image,uint32_t bytes,void *record,uint32_t capacity,
    void *work,uint32_t work_bytes,uint32_t *used)
{
    reentry();assert(record&&work&&capacity==needs.snapshot_min&&work_bytes==needs.snapshot_work);
    if(captured)return PS1_BLOB_BUSY;
    if(dirty)return PS1_BLOB_DIRTY;
    if(bytes<=PS1_STATE_FILE_HEADER || bytes-PS1_STATE_FILE_HEADER>capacity ||
       ps1_state_file_check(image,bytes,&launch_id,bytes-PS1_STATE_FILE_HEADER))return PS1_BLOB_CHANGED;
    captured_bytes=bytes-PS1_STATE_FILE_HEADER;memcpy(record,(const uint8_t *)image+PS1_STATE_FILE_HEADER,captured_bytes);
    captured=1;captured_record=record;*used=captured_bytes;return 0;
}
static const struct ps1_blob_exports api={PS1_BLOB_MAGIC,PS1_BLOB_VERSION,sizeof(api),
    requirements,init,open_machine,frame,close_machine,open_machine,card_dirty,card_save,capture,restore,drop,reset,identity,snapshot_export,snapshot_import};
const struct ps1_blob_exports *ps1_core_load(fat_vol *v,int *error)
{reentry();assert(v->mounted);++loads;*error=load_error;return load_error ? 0 : &api;}
static void fatal(void *ctx,int32_t error) {(void)ctx;(void)error;abort();}
static int32_t put(void *v,const char *d,const char *n,const void *p,uint32_t bytes)
{
    reentry();assert(v&&!strcmp(d,expected_directory)&&!strcmp(n,expected_name));
    assert(bytes==PS1_STATE_FILE_HEADER+captured_bytes&&!ps1_state_file_check(p,bytes,&launch_id,captured_bytes));
    ++export_puts;return write_error==2?-1:0;
}
static int32_t mkpath(void *v,const char *p)
{reentry();assert(v&&!strcmp(p,expected_directory));++export_dirs;return write_error==1?-1:0;}
static void video(void *ctx,const struct ps1_blob_frame *f) {(void)ctx;(void)f;}
static void audio(void *ctx,const int16_t *p,uint32_t n) {(void)ctx;(void)p;(void)n;}
static void released(void)
{
    assert(!ps1_session_retained() && !critical_depth);
    for(int id=EMU_CORE_GBA;id<EMU_CORE_COUNT;id++) {
        assert(emu_core_acquire((enum emu_core_id)id));emu_core_release((enum emu_core_id)id);
    }
}
static void partition_tests(void)
{
    struct ps1_session_memory m,original;memset(&m,0x93,sizeof(m));original=m;
    struct ps1_session_range live={(uintptr_t)arena+arena_bytes-64u,64};
    assert(ps1_session_partition(arena,arena_bytes,&needs,&live,1,&m)==PS1_BLOB_ARGUMENT);
    assert(!memcmp(&m,&original,sizeof(m)));
    live=(struct ps1_session_range){PS1_BLOB_VMA+PS1_BLOB_SLOT_BYTES-64u,128};
    assert(ps1_session_partition(arena,arena_bytes,&needs,&live,1,&m)==PS1_BLOB_ARGUMENT);
    live=(struct ps1_session_range){(uintptr_t)-32,64};
    assert(ps1_session_partition(arena,arena_bytes,&needs,&live,1,&m)==PS1_BLOB_ARGUMENT);
    assert(ps1_session_partition((void *)(uintptr_t)PS1_BLOB_VMA,arena_bytes,&needs,0,0,&m)==PS1_BLOB_ARGUMENT);
    assert(ps1_session_partition((uint8_t *)arena+1,arena_bytes-1,&needs,0,0,&m)==PS1_BLOB_ARGUMENT);
    assert(ps1_session_partition(arena,65536,&needs,0,0,&m)==PS1_BLOB_ARGUMENT);
    struct ps1_blob_requirements bad=needs;bad.cpu=(uint32_t)-1;
    assert(ps1_session_partition(arena,arena_bytes,&bad,0,0,&m)==PS1_BLOB_ARGUMENT);
    assert(!memcmp(&m,&original,sizeof(m)));
    bad=needs;bad.snapshot_min=(uint32_t)-1;
    assert(ps1_session_partition(arena,arena_bytes,&bad,0,0,&m)==PS1_BLOB_ARGUMENT&&!memcmp(&m,&original,sizeof(m)));
    assert(!ps1_session_partition(arena,arena_bytes,&needs,0,0,&m));
    void *p[]={m.machine.cpu,m.machine.spu,m.machine.gpu,m.machine.font,m.heap,m.card_work,m.snapshot,m.snapshot_work,m.export_buffer,m.video};
    uint32_t n[]={needs.cpu,needs.spu,needs.gpu,needs.font,m.heap_bytes,needs.card_work,needs.snapshot_min,needs.snapshot_work,m.export_bytes,m.video_pixels*2u};
    assert(m.export_bytes==needs.snapshot_min+PS1_STATE_FILE_HEADER);
    for(unsigned i=0;i<sizeof(p)/sizeof(p[0]);i++) {
        assert(!((uintptr_t)p[i]&63u) && (uintptr_t)p[i]>=(uintptr_t)arena);
        assert((uintptr_t)p[i]+n[i]<=(uintptr_t)arena+arena_bytes);
        if(i)assert((uintptr_t)p[i]>=(uintptr_t)p[i-1]+n[i-1]);
    }
    for(unsigned i=0;i<arena_bytes;i++)assert(((uint8_t *)arena)[i]==0x67);
}
int main(void)
{
    assert(!posix_memalign(&arena,64,arena_bytes));memset(arena,0x67,arena_bytes);partition_tests();
    fat_vol volume={.mounted=1};
    struct ps1_session_request q={.volume=&volume,.path="/roms/ps1/TEST.EXE",.region=1,.fractional=1,
        .host={sizeof(q.host),0,fatal,0,put,mkpath},.av={sizeof(q.av),0,video,audio},
        .after_acquire=after_acquire,.before_release=before_release,.lifecycle_context=&releases};
    assert(ps1_session_frame(0,0)==PS1_BLOB_ARGUMENT && !ps1_session_end(0));
    q.path="/roms/ps1/../TEST.EXE";assert(ps1_kpa_begin(&q)==PS1_BLOB_ARGUMENT && !loads && !reservations);
    q.path="/roms/ps1/TEST.EXE";
    for(int id=EMU_CORE_GBA;id<EMU_CORE_COUNT;id++) {
        assert(emu_core_acquire((enum emu_core_id)id));assert(ps1_kpa_begin(&q)==PS1_BLOB_BUSY);
        emu_core_release((enum emu_core_id)id);
    }
    assert(!reservations);unavailable=1;assert(ps1_kpa_begin(&q)==PS1_BLOB_BUSY);unavailable=0;released();
    void *saved=arena;arena=(void *)(uintptr_t)0x50000000u;
    assert(ps1_kpa_begin(&q)==PS1_BLOB_ARGUMENT && !loads);arena=saved;released();
    q.av.context=arena;assert(ps1_kpa_begin(&q)==PS1_BLOB_ARGUMENT && !loads);q.av.context=0;
    q.host.context=(void *)(uintptr_t)PS1_BLOB_VMA;
    assert(ps1_kpa_begin(&q)==PS1_BLOB_ARGUMENT && !loads);q.host.context=0;released();
    prepare_error=PS1_BLOB_IO;assert(ps1_kpa_begin(&q)==PS1_BLOB_IO && !loads && releases==1);prepare_error=0;released();
    load_error=CORE_FILE_READ;assert(ps1_kpa_begin(&q)==CORE_FILE_READ && !inits);load_error=0;released();
    requirements_error=PS1_BLOB_ARGUMENT;assert(ps1_kpa_begin(&q)==PS1_BLOB_ARGUMENT && !inits);requirements_error=0;released();
    arena_bytes=65536;assert(ps1_kpa_begin(&q)==PS1_BLOB_ARGUMENT && !inits);arena_bytes=32u*1024u*1024u;released();
    init_error=PS1_BLOB_ARGUMENT;assert(ps1_kpa_begin(&q)==PS1_BLOB_ARGUMENT && !opens && closes==1);init_error=0;released();
    open_error=PS1_BLOB_ENGINE;close_error=PS1_BLOB_ENGINE;
    assert(ps1_kpa_begin(&q)==PS1_BLOB_ENGINE && ps1_session_retained());excluded();
    assert(ps1_session_frame(0,0)==PS1_BLOB_ARGUMENT && ps1_session_end(1)==PS1_BLOB_ENGINE);
    close_error=open_error=0;assert(!ps1_session_end(1));released();
    q.card_enabled=q.card_create=3;assert(!ps1_kpa_begin(&q));excluded();
    assert(ps1_session_snapshot_load(0)==PS1_BLOB_DIRTY && ps1_session_snapshot_resume()==PS1_BLOB_DIRTY);
    assert(!captured&&dirty==3);
    uint16_t *pixels=0;uint32_t count=0;
    assert(!ps1_session_video_buffer(&pixels,&count) && count==PS1_VIDEO_PIXELS && pixels);
    assert(ps1_session_video_buffer(arena,&count)==PS1_BLOB_ARGUMENT);
    assert(ps1_session_video_buffer(&pixels,(void *)&pixels)==PS1_BLOB_ARGUMENT);
    assert(ps1_session_card_dirty()==3 && ps1_session_end(0)==PS1_BLOB_DIRTY && ps1_session_retained());
    assert(!ps1_session_snapshot_capture() && ps1_session_snapshot_capture()==PS1_BLOB_BUSY);
    assert(ps1_session_snapshot_load(0)==PS1_BLOB_BUSY && ps1_session_snapshot_resume()==PS1_BLOB_BUSY);
    struct ps1_session_snapshot_info info={.size=sizeof(info)};
    assert(!ps1_session_snapshot_info(&info)&&info.format==PS1_SESSION_SNAPSHOT_INFO_FORMAT&&
        info.bytes==needs.snapshot_min&&info.capacity==needs.snapshot_min&&!memcmp(&info.identity,&launch_id,sizeof launch_id));
    struct ps1_session_snapshot_info saved_info=info;
    export_error=PS1_BLOB_CHANGED;
    assert(ps1_session_snapshot_export()==PS1_BLOB_CHANGED&&!export_dirs&&!export_puts);export_error=0;
    write_error=1;assert(ps1_session_snapshot_export()==PS1_BLOB_IO&&export_dirs==1&&!export_puts);
    write_error=2;assert(ps1_session_snapshot_export()==PS1_BLOB_IO&&export_dirs==2&&export_puts==1);
    write_error=0;assert(!ps1_session_snapshot_export()&&export_dirs==3&&export_puts==2&&captured&&dirty==3);
    assert(!ps1_session_snapshot_info(&info)&&!memcmp(&info,&saved_info,sizeof info));
    assert(ps1_session_snapshot_save(10)==PS1_BLOB_ARGUMENT &&
        ps1_session_snapshot_save(UINT32_MAX)==PS1_BLOB_ARGUMENT && export_dirs==3 && export_puts==2);
    expected_directory="/saves/ps1/52525252/52525252/52525252/52525252/52525252/52525252/52525252/52525252/P0113";
    char slot_name[]="SLOT0.PS1";expected_name=slot_name;
    for(unsigned slot=0;slot<PS1_SESSION_MANUAL_SLOTS;slot++) {
        slot_name[4]=(char)('0'+slot);
        assert(!ps1_session_snapshot_save(slot)&&captured&&dirty==3);
    }
    expected_name="SUSPEND.PS1";
    assert(!ps1_session_snapshot_suspend()&&captured&&dirty==3);
    expected_name=slot_name;write_error=2;
    assert(ps1_session_snapshot_save(9)==PS1_BLOB_IO&&captured&&dirty==3);
    assert(!ps1_session_snapshot_info(&info)&&!memcmp(&info,&saved_info,sizeof info));
    write_error=0;expected_directory=PS1_STATE_FILE_DIRECTORY;expected_name=PS1_STATE_FILE_EXPORT_NAME;
    assert(ps1_session_snapshot_info(arena)==PS1_BLOB_ARGUMENT&&ps1_session_snapshot_info((void *)&volume)==PS1_BLOB_ARGUMENT);
    assert(ps1_session_reset()==PS1_BLOB_DIRTY && !ps1_session_snapshot_restore());
    save_error=PS1_BLOB_IO;assert(ps1_session_card_save(0)==PS1_BLOB_IO && ps1_session_card_dirty()==3);save_error=0;
    assert(!ps1_session_card_save(0) && !ps1_session_card_save(1) && !ps1_session_reset());
    assert(ps1_session_snapshot_info(&info)==PS1_BLOB_ARGUMENT&&!memcmp(&info,&saved_info,sizeof info));
    unsigned stored_dirs=export_dirs,stored_puts=export_puts;
    assert(ps1_session_snapshot_load(10)==PS1_BLOB_ARGUMENT && ps1_session_snapshot_load(UINT32_MAX)==PS1_BLOB_ARGUMENT);
    assert(ps1_session_snapshot_save(0)==PS1_BLOB_ARGUMENT &&
        ps1_session_snapshot_suspend()==PS1_BLOB_ARGUMENT && export_dirs==stored_dirs && export_puts==stored_puts);
    assert(ps1_session_snapshot_restore()==PS1_BLOB_ARGUMENT && !ps1_session_frame(0,0));
    close_error=PS1_BLOB_ENGINE;assert(ps1_session_end(0)==PS1_BLOB_ENGINE);excluded();
    assert(ps1_session_frame(0,0)==PS1_BLOB_ARGUMENT);close_error=0;assert(!ps1_session_end(0));released();
    q.card_enabled=q.card_create=0;assert(!ps1_kpa_begin(&q));frame_error=PS1_BLOB_ENGINE;
    assert(ps1_session_frame(0,0)==PS1_BLOB_ENGINE && ps1_session_frame(0,0)==PS1_BLOB_ARGUMENT);excluded();
    assert(!ps1_session_end(1) && !ps1_session_end(1));released();assert(releases==prepares && prepares==loads+1);
    frame_error=0;
    for(identity_mode=2;identity_mode<=4;identity_mode++) {
        assert(ps1_kpa_begin(&q)==PS1_BLOB_CHANGED);released();
    }
    identity_mode=0;assert(!ps1_kpa_begin(&q));
    struct ps1_blob_identity id={.size=sizeof(id)},saved_id;
    assert(!ps1_session_identity(&id)&&!memcmp(&id,&launch_id,sizeof id));saved_id=id;
    assert(ps1_session_identity(arena)==PS1_BLOB_ARGUMENT);
    assert(ps1_session_identity((void *)&volume)==PS1_BLOB_ARGUMENT);
    id.size=0;assert(ps1_session_identity(&id)==PS1_BLOB_ARGUMENT&&id.size==0);id=saved_id;
    identity_mode=1;assert(ps1_session_identity(&id)==PS1_BLOB_CHANGED&&!memcmp(&id,&saved_id,sizeof id));
    assert(ps1_session_frame(0,0)==PS1_BLOB_ARGUMENT&&!ps1_session_end(0));released();
    identity_mode=0;assert(!ps1_kpa_begin(&q));identity_mode=1;
    assert(ps1_session_snapshot_capture()==PS1_BLOB_CHANGED&&!captured);
    assert(!ps1_session_end(0));released();
    identity_mode=0;assert(!ps1_kpa_begin(&q)&&!ps1_session_snapshot_capture());identity_mode=1;
    assert(ps1_session_snapshot_restore()==PS1_BLOB_CHANGED&&captured);
    assert(!ps1_session_end(0));released();
    identity_mode=0;
    for(capture_mode=1;capture_mode<=3;capture_mode++) {
        assert(!ps1_kpa_begin(&q));
        assert(ps1_session_snapshot_capture()==PS1_BLOB_ENGINE&&!captured);
        assert(ps1_session_snapshot_info(&info)==PS1_BLOB_ARGUMENT&&ps1_session_snapshot_restore()==PS1_BLOB_ARGUMENT);
        assert(!ps1_session_frame(0,0)&&!ps1_session_end(0));released();
    }
    capture_mode=0;assert(!ps1_kpa_begin(&q)&&!ps1_session_snapshot_capture());
    assert(!ps1_session_snapshot_info(&info)&&!ps1_session_snapshot_drop());saved_info=info;
    assert(ps1_session_snapshot_info(&info)==PS1_BLOB_ARGUMENT&&!memcmp(&info,&saved_info,sizeof info));
    stored_dirs=export_dirs;stored_puts=export_puts;
    assert(ps1_session_snapshot_save(9)==PS1_BLOB_ARGUMENT &&
        ps1_session_snapshot_suspend()==PS1_BLOB_ARGUMENT && export_dirs==stored_dirs && export_puts==stored_puts);
    assert(!ps1_session_end(0));released();
    for(export_bad_frame=1;export_bad_frame<=3;export_bad_frame++) {
        capture_mode=0;assert(!ps1_kpa_begin(&q)&&!ps1_session_snapshot_capture());
        unsigned old_puts=export_puts,old_dirs=export_dirs;
        assert(ps1_session_snapshot_export()==PS1_BLOB_ENGINE&&export_puts==old_puts&&export_dirs==old_dirs);
        assert(ps1_session_frame(0,0)==PS1_BLOB_ARGUMENT&&ps1_session_retained());
        assert(!ps1_session_end(0));released();
    }
    export_bad_frame=0;capture_mode=1;drop_error=PS1_BLOB_ENGINE;assert(!ps1_kpa_begin(&q));
    assert(ps1_session_snapshot_capture()==PS1_BLOB_ENGINE&&captured&&ps1_session_retained());
    assert(ps1_session_frame(0,0)==PS1_BLOB_ARGUMENT&&ps1_session_snapshot_info(&info)==PS1_BLOB_ARGUMENT);
    drop_error=0;assert(!ps1_session_end(0));released();free(arena);
    puts("PS1 captured extent/info lifecycle, zero/oversize rejection, checked drop recovery and failed-drop ownership retention passed");
    puts("PS1 checked framed export, disjoint owned staging, writer failure/retry and capture/dirty-card retention passed");
    puts("PS1 session launch identity validation, copy publication, drift parking and pre-snapshot rejection passed");
    printf("PS1 KPA shared arena partition/competitor exclusion/dirty-close/failed-cleanup/reentry passed: loads=%u opens=%u closes=%u frames=%u\n",loads,opens,closes,frames);
    return 0;
}
