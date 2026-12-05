/* SPDX-License-Identifier: GPL-2.0-or-later; execute the production dispatcher
 * on a guarded real 256 KiB pthread stack, with deterministic service faults. */
#include "../../emu/ps1/ps1_worker.h"
#include "worker_posix.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static unsigned held,paused,dirty,captured,frames,presents;
static int close_error;
static struct ps1_blob_identity launch_id;
static void reentry(void)
{
    ps1_test_worker_require_current();
    assert(ps1_worker_begin(0)==PS1_BLOB_BUSY && ps1_worker_frame(0,0)==PS1_BLOB_BUSY);
    assert(ps1_worker_end(1)==PS1_BLOB_BUSY && ps1_worker_retained()==PS1_BLOB_BUSY);
    assert(ps1_worker_reset()==PS1_BLOB_BUSY && ps1_worker_card_dirty()==PS1_BLOB_BUSY);
    assert(ps1_worker_pause(1)==PS1_BLOB_BUSY && ps1_worker_present()==PS1_BLOB_BUSY);
    assert(ps1_worker_snapshot_capture()==PS1_BLOB_BUSY && ps1_worker_snapshot_restore()==PS1_BLOB_BUSY);
    assert(ps1_worker_snapshot_drop()==PS1_BLOB_BUSY && ps1_worker_card_save(0)==PS1_BLOB_BUSY);
    assert(ps1_worker_identity(0)==PS1_BLOB_BUSY);
    assert(ps1_worker_snapshot_info(0)==PS1_BLOB_BUSY);
    assert(ps1_worker_snapshot_export()==PS1_BLOB_BUSY);
    assert(ps1_worker_snapshot_save(0)==PS1_BLOB_BUSY && ps1_worker_snapshot_suspend()==PS1_BLOB_BUSY);
    assert(ps1_worker_snapshot_load(0)==PS1_BLOB_BUSY && ps1_worker_snapshot_resume()==PS1_BLOB_BUSY);
}
int ps1_lk_begin(const struct ps1_launch *q)
{
    reentry();if(held)return PS1_BLOB_BUSY;
    assert(q->volume->mounted && !strcmp(q->path,"/roms/ps1/TEST.EXE") && q->region==1 && q->fractional==1);
    held=1;dirty=q->card_create;paused=captured=0;
    launch_id=(struct ps1_blob_identity){.size=sizeof(launch_id),.format=PS1_BLOB_IDENTITY_FORMAT,
        .cd=q->cd,.region=q->region,.fractional=q->fractional,.card_enabled=q->card_enabled};
    memset(launch_id.build,0x61,32);memset(launch_id.media,0x72,32);return 0;
}
int ps1_lk_frame(uint16_t a,uint16_t b)
{reentry();assert(a==0x1018 && b==0x2020);if(!held)return PS1_BLOB_ARGUMENT;if(paused)return PS1_BLOB_BUSY;++frames;return 0;}
int ps1_lk_present(void) {reentry();if(!held)return PS1_BLOB_ARGUMENT;++presents;return 0;}
int ps1_lk_pause(uint32_t on) {reentry();if(!held || on>1)return PS1_BLOB_ARGUMENT;paused=on;return 0;}
void ps1_lk_invalidate(void) {reentry();}
int ps1_lk_end(uint32_t discard)
{
    reentry();if(discard>1)return PS1_BLOB_ARGUMENT;if(!held)return 0;
    if(close_error)return close_error;
    if(dirty && !discard)return PS1_BLOB_DIRTY;
    held=dirty=captured=0;return 0;
}
int ps1_session_retained(void) {reentry();return (int)held;}
int ps1_session_card_dirty(void) {reentry();return held ? (int)dirty : PS1_BLOB_ARGUMENT;}
int ps1_session_card_save(uint32_t slot) {reentry();if(!held || slot>1)return PS1_BLOB_ARGUMENT;dirty&=~(1u<<slot);return 0;}
int ps1_session_reset(void) {reentry();if(!held)return PS1_BLOB_ARGUMENT;if(dirty)return PS1_BLOB_DIRTY;captured=0;return 0;}
int ps1_session_snapshot_capture(void) {reentry();if(!held)return PS1_BLOB_ARGUMENT;if(captured)return PS1_BLOB_BUSY;captured=1;return 0;}
int ps1_session_snapshot_restore(void) {reentry();return held && captured ? 0 : PS1_BLOB_ARGUMENT;}
int ps1_session_snapshot_drop(void) {reentry();captured=0;return held ? 0 : PS1_BLOB_ARGUMENT;}
int ps1_session_identity(struct ps1_blob_identity *out)
{reentry();if(!held||!out||out->size!=sizeof(*out))return PS1_BLOB_ARGUMENT;*out=launch_id;return 0;}
int ps1_session_snapshot_info(struct ps1_session_snapshot_info *out)
{
    reentry();if(!held||!captured||!out||out->size!=sizeof(*out))return PS1_BLOB_ARGUMENT;
    *out=(struct ps1_session_snapshot_info){.size=sizeof(*out),.format=PS1_SESSION_SNAPSHOT_INFO_FORMAT,
        .bytes=4096,.capacity=8192,.identity=launch_id};return 0;
}
int ps1_session_snapshot_export(void) {reentry();return held&&captured?0:PS1_BLOB_ARGUMENT;}
int ps1_session_snapshot_save(uint32_t slot)
{reentry();return held&&captured&&slot<PS1_SESSION_MANUAL_SLOTS?0:PS1_BLOB_ARGUMENT;}
int ps1_session_snapshot_suspend(void) {reentry();return held&&captured?0:PS1_BLOB_ARGUMENT;}
int ps1_session_snapshot_load(uint32_t slot)
{
    reentry();if(!held||slot>=PS1_SESSION_MANUAL_SLOTS)return PS1_BLOB_ARGUMENT;
    if(captured)return PS1_BLOB_BUSY;
    if(dirty)return PS1_BLOB_DIRTY;
    captured=1;dirty=launch_id.card_enabled;return 0;
}
int ps1_session_snapshot_resume(void) {return ps1_session_snapshot_load(0);}
int main(int argc,char **argv)
{
    assert(argc==2);fat_vol v={.mounted=1};char path[64]="/roms/ps1/TEST.EXE";
    struct ps1_launch q={&v,path,0,1,1,3,3};
    assert(!ps1_worker_retained() && !ps1_worker_end(0));assert(ps1_worker_begin(0)==PS1_BLOB_ARGUMENT);
    if(!strcmp(argv[1],"stack")) {ps1_test_no_stack=1;assert(ps1_worker_begin(&q)==PS1_BLOB_ENGINE && !ps1_test_thread_attempts);ps1_test_no_stack=0;}
    else if(!strcmp(argv[1],"create")) {ps1_test_no_thread=1;assert(ps1_worker_begin(&q)==PS1_BLOB_ENGINE && ps1_test_thread_attempts==1);ps1_test_no_thread=0;}
    else if(!strcmp(argv[1],"resume")) {
        ps1_test_no_resume=1;assert(ps1_worker_begin(&q)==PS1_BLOB_ENGINE && ps1_test_thread_attempts==1);
        ps1_test_no_resume=0;assert(ps1_worker_begin(&q)==PS1_BLOB_ENGINE && ps1_test_thread_attempts==1 && !ps1_test_thread_starts);
        puts("PS1 worker failed-resume stack retained without unsafe reuse passed");return 0;
    } else assert(!strcmp(argv[1],"normal"));
    assert(!ps1_worker_begin(&q));path[0]='X';
    struct ps1_blob_identity id={.size=sizeof(id)};assert(!ps1_worker_identity(&id));
    assert(!memcmp(&id,&launch_id,sizeof id));
    id.size=0;assert(ps1_worker_identity(&id)==PS1_BLOB_ARGUMENT&&id.size==0);id=launch_id;
    assert(ps1_worker_retained()==1 && ps1_worker_end(0)==PS1_BLOB_DIRTY);
    assert(!ps1_worker_snapshot_capture() && ps1_worker_snapshot_capture()==PS1_BLOB_BUSY);
    struct ps1_session_snapshot_info info={.size=sizeof(info)};
    assert(!ps1_worker_snapshot_info(&info)&&info.bytes==4096&&info.capacity==8192&&
        !memcmp(&info.identity,&launch_id,sizeof launch_id));
    assert(!ps1_worker_snapshot_export()&&captured&&dirty==3);
    assert(!ps1_worker_snapshot_save(0)&&!ps1_worker_snapshot_save(9)&&
        !ps1_worker_snapshot_suspend()&&captured&&dirty==3);
    assert(ps1_worker_snapshot_save(10)==PS1_BLOB_ARGUMENT &&
        ps1_worker_snapshot_save(UINT32_MAX)==PS1_BLOB_ARGUMENT);
    assert(ps1_worker_reset()==PS1_BLOB_DIRTY && !ps1_worker_snapshot_restore());
    assert(!ps1_worker_frame(0x1018,0x2020) && !ps1_worker_pause(1));
    assert(ps1_worker_frame(0x1018,0x2020)==PS1_BLOB_BUSY && !ps1_worker_present());
    assert(frames==1 && presents==1 && !ps1_worker_pause(0));
    assert(!ps1_worker_card_save(0) && !ps1_worker_card_save(1) && !ps1_worker_reset());
    assert(ps1_worker_snapshot_restore()==PS1_BLOB_ARGUMENT && !ps1_worker_snapshot_drop());
    struct ps1_session_snapshot_info old_info=info;
    assert(ps1_worker_snapshot_info(&info)==PS1_BLOB_ARGUMENT&&!memcmp(&info,&old_info,sizeof info));
    assert(ps1_worker_snapshot_export()==PS1_BLOB_ARGUMENT);
    assert(ps1_worker_snapshot_save(0)==PS1_BLOB_ARGUMENT && ps1_worker_snapshot_suspend()==PS1_BLOB_ARGUMENT);
    assert(ps1_worker_snapshot_load(10)==PS1_BLOB_ARGUMENT && ps1_worker_snapshot_load(UINT32_MAX)==PS1_BLOB_ARGUMENT);
    assert(!ps1_worker_snapshot_load(0)&&captured&&dirty==3);
    assert(ps1_worker_snapshot_resume()==PS1_BLOB_BUSY && !ps1_worker_snapshot_drop());
    assert(ps1_worker_snapshot_resume()==PS1_BLOB_DIRTY);
    assert(!ps1_worker_card_save(0)&&!ps1_worker_card_save(1)&&!ps1_worker_snapshot_resume()&&captured&&dirty==3);
    assert(!ps1_worker_snapshot_drop()&&!ps1_worker_card_save(0)&&!ps1_worker_card_save(1));
    close_error=PS1_BLOB_ENGINE;assert(ps1_worker_end(0)==PS1_BLOB_ENGINE && ps1_worker_retained()==1);
    strcpy(path,"/roms/ps1/TEST.EXE");assert(ps1_worker_begin(&q)==PS1_BLOB_BUSY);
    close_error=0;assert(!ps1_worker_end(1) && !ps1_worker_retained());
    q.card_create=q.card_enabled=0;assert(!ps1_worker_begin(&q) && !ps1_worker_frame(0x1018,0x2020));
    assert(!ps1_worker_end(0) && !ps1_worker_retained() && ps1_test_thread_starts==1);
    struct ps1_blob_identity saved=id;
    assert(ps1_worker_identity(&id)==PS1_BLOB_ARGUMENT&&!memcmp(&id,&saved,sizeof id));
    printf("PS1 reusable guarded-stack Kick/Done command/reentry/dirty-close/cleanup-failure/menu-pause lifecycle passed: %s\n",argv[1]);
    return 0;
}
