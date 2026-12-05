/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ps1_worker.h"
#include "../gba/emu_stack.h"
#include <kernel/event.h>
#include <string.h>
enum { BEGIN=1,FRAME,PAUSE,PRESENT,RESET,DIRTY,SAVE,CAPTURE,RESTORE,DROP,RETAINED,END,IDENTITY,SNAPSHOT_INFO,EXPORT,STATE_SAVE,STATE_SUSPEND,STATE_LOAD,STATE_RESUME };
static thread_t *worker;
static event_t kick,done;
static int requested,unavailable;
static struct {
    int command,result; uint32_t argument;
    uint16_t pads[2]; struct ps1_launch launch; char path[512];
    void *metadata_out;
} request;
static int run(void *context)
{
    (void)context;
    for (;;) {
        if (event_wait(&kick)) continue;
        int rc=PS1_BLOB_ARGUMENT;
        switch (request.command) {
        case BEGIN: rc=ps1_lk_begin(&request.launch); break;
        case FRAME: rc=ps1_lk_frame(request.pads[0],request.pads[1]); break;
        case PAUSE: rc=ps1_lk_pause(request.argument); break;
        case PRESENT: rc=ps1_lk_present(); break;
        case RESET: rc=ps1_session_reset(); if (!rc) ps1_lk_invalidate(); break;
        case IDENTITY:rc=ps1_session_identity(request.metadata_out);break;
        case SNAPSHOT_INFO:rc=ps1_session_snapshot_info(request.metadata_out);break;
        case EXPORT:rc=ps1_session_snapshot_export();break;
        case STATE_SAVE:rc=ps1_session_snapshot_save(request.argument);break;
        case STATE_SUSPEND:rc=ps1_session_snapshot_suspend();break;
        case STATE_LOAD:rc=ps1_session_snapshot_load(request.argument);if(!rc)ps1_lk_invalidate();break;
        case STATE_RESUME:rc=ps1_session_snapshot_resume();if(!rc)ps1_lk_invalidate();break;
        case DIRTY: rc=ps1_session_card_dirty(); break;
        case SAVE: rc=ps1_session_card_save(request.argument); break;
        case CAPTURE: rc=ps1_session_snapshot_capture(); break;
        case RESTORE: rc=ps1_session_snapshot_restore(); if (!rc) ps1_lk_invalidate(); break;
        case DROP: rc=ps1_session_snapshot_drop(); break;
        case RETAINED: rc=ps1_session_retained(); break;
        case END: rc=ps1_lk_end(request.argument); break;
        }
        request.result=rc;
        event_signal(&done,false);
    }
    return 0;
}
static int call(int command,const struct ps1_launch *launch,uint32_t argument,uint16_t a,uint16_t b,void *metadata)
{
    enter_critical_section();
    if (requested) { exit_critical_section(); return PS1_BLOB_BUSY; }
    requested=1; exit_critical_section();
    int rc=PS1_BLOB_ENGINE;
    if (unavailable) goto finish;
    if((command==IDENTITY || command==SNAPSHOT_INFO) && (!metadata || ((uintptr_t)metadata&3u))) {
        rc=PS1_BLOB_ARGUMENT;goto finish;
    }
    if (command==BEGIN) {
        if (!launch || !launch->volume || !launch->volume->mounted || !launch->path ||
            launch->cd>1 || launch->region>1 || launch->fractional>1 || launch->card_enabled>3 ||
            (launch->card_create&~launch->card_enabled)) { rc=PS1_BLOB_ARGUMENT; goto finish; }
        uint32_t n=0;
        while (n<sizeof(request.path) && launch->path[n]) { request.path[n]=launch->path[n]; ++n; }
        if (n==sizeof(request.path)) { rc=PS1_BLOB_ARGUMENT; goto finish; }
        request.path[n]=0; request.launch=*launch; request.launch.path=request.path;
    } else if (!worker) { rc=command==END || command==RETAINED ? 0 : PS1_BLOB_ARGUMENT; goto finish; }
    if (!worker) {
        void *stack=ayaneo_emu_stack(EMU_STACK_PS1,262144);
        if (!stack) goto finish;
        event_init(&kick,false,EVENT_FLAG_AUTOUNSIGNAL); event_init(&done,false,EVENT_FLAG_AUTOUNSIGNAL);
        worker=thread_create_on_stack("ps1_emu",run,0,DEFAULT_PRIORITY,stack,262144);
        if (!worker) goto finish;
        /* Never reuse a possibly allocated suspended thread's stack after a
         * resume failure. A fresh boot is required in this exceptional case. */
        if (thread_resume(worker)) { unavailable=1; goto finish; }
    }
    request.command=command; request.argument=argument; request.pads[0]=a; request.pads[1]=b;
    request.metadata_out=metadata;
    event_signal(&kick,false);
    while (event_wait(&done)) {} /* events live for the complete boot, never destroyed */
    rc=request.result;
finish:
    request.metadata_out=0;
    enter_critical_section(); requested=0; exit_critical_section(); return rc;
}
int ps1_worker_begin(const struct ps1_launch *q) { return call(BEGIN,q,0,0,0,0); }
int ps1_worker_frame(uint16_t a,uint16_t b) { return call(FRAME,0,0,a,b,0); }
int ps1_worker_pause(uint32_t on) { return call(PAUSE,0,on,0,0,0); }
int ps1_worker_present(void) { return call(PRESENT,0,0,0,0,0); }
int ps1_worker_reset(void) { return call(RESET,0,0,0,0,0); }
int ps1_worker_card_dirty(void) { return call(DIRTY,0,0,0,0,0); }
int ps1_worker_card_save(uint32_t slot) { return call(SAVE,0,slot,0,0,0); }
int ps1_worker_snapshot_capture(void) { return call(CAPTURE,0,0,0,0,0); }
int ps1_worker_snapshot_restore(void) { return call(RESTORE,0,0,0,0,0); }
int ps1_worker_snapshot_drop(void) { return call(DROP,0,0,0,0,0); }
int ps1_worker_retained(void) { return call(RETAINED,0,0,0,0,0); }
int ps1_worker_end(uint32_t discard) { return call(END,0,discard,0,0,0); }
int ps1_worker_identity(struct ps1_blob_identity *id) { return call(IDENTITY,0,0,0,0,id); }
int ps1_worker_snapshot_info(struct ps1_session_snapshot_info *out) { return call(SNAPSHOT_INFO,0,0,0,0,out); }
int ps1_worker_snapshot_export(void) { return call(EXPORT,0,0,0,0,0); }
int ps1_worker_snapshot_save(uint32_t slot) { return call(STATE_SAVE,0,slot,0,0,0); }
int ps1_worker_snapshot_suspend(void) { return call(STATE_SUSPEND,0,0,0,0,0); }
int ps1_worker_snapshot_load(uint32_t slot) { return call(STATE_LOAD,0,slot,0,0,0); }
int ps1_worker_snapshot_resume(void) { return call(STATE_RESUME,0,0,0,0,0); }
