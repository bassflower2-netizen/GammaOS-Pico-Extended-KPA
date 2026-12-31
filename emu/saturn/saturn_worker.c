/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "saturn_worker.h"
#include "../gba/emu_stack.h"
#include <kernel/event.h>
#include <string.h>
enum { BEGIN=1,FRAME,RETAINED,DIRTY,COPY,FLUSH,READ32,END,BEGIN_CARD,RESET,CAPTURE_SIZE,CAPTURE,CHECKPOINT,ROLLBACK,SAVE_SLOT,LOAD_SLOT };
static int starting(int command) {return command==BEGIN||command==BEGIN_CARD;}
static struct {
    thread_t *thread;
    event_t kick,done;
    unsigned requested,unavailable;
    void *stack,*out;
    size_t bytes;
    uint32_t argument;
    int command,result;
    struct saturn_session_request launch;
    char bios[256],media[256];
} worker;
static int span(const void *p,size_t n)
{return p && n<=((uintptr_t)-1)-(uintptr_t)p;}
static int apart(const void *p,size_t n,const void *q,size_t m)
{return (uintptr_t)p>=(uintptr_t)q+m || (uintptr_t)q>=(uintptr_t)p+n;}
static int outside(const void *p,size_t n)
{return span(p,n)&&apart(p,n,&worker,sizeof worker)&&(!worker.stack||apart(p,n,worker.stack,EMU_STACK_BYTES));}
static int launch_live(void)
{
    const struct saturn_session_request *q=&worker.launch;
    if(q->live_count>SATURN_SESSION_LIVE_MAX || !outside(q->volume,sizeof *q->volume) || (uintptr_t)q->volume%__alignof__(*q->volume))return -1;
    const void *p[]={q->volume->ctx,q->config.context,q->config.backup_ram,q->prepare_context,
        (const void *)(uintptr_t)q->config.video,(const void *)(uintptr_t)q->config.audio,
        (const void *)(uintptr_t)q->config.monotonic_us,(const void *)(uintptr_t)q->config.digital_input,
        (const void *)(uintptr_t)q->config.save_backup,(const void *)(uintptr_t)q->config.diagnostic,
        (const void *)(uintptr_t)q->prepare,(const void *)(uintptr_t)q->prepare_slots,(const void *)(uintptr_t)q->volume->rd,
        (const void *)(uintptr_t)q->volume->wr,(const void *)(uintptr_t)q->finish};
    for(unsigned i=0;i<sizeof p/sizeof p[0];i++)if(p[i]&&!outside(p[i],i==2?q->config.backup_bytes:1))return -1;
    for(uint32_t i=0;i<q->live_count;i++)if(!q->live[i].bytes||!outside(q->live[i].base,q->live[i].bytes))return -1;
    return 0;
}
static int path(char out[256],const char *source)
{
    if(!span(source,256))return -1;
    size_t n=0;while(n<256&&source[n])++n;
    if(!n||n==256||!apart(source,n+1,&worker,sizeof worker))return -1;
    memcpy(out,source,n+1);return 0;
}
static int run(void *context)
{
    (void)context;
    for(;;) {
        if(event_wait(&worker.kick))continue;
        int rc=-1;
        switch(worker.command) {
            case BEGIN:rc=saturn_session_begin(&worker.launch);break;
            case BEGIN_CARD:rc=saturn_session_begin_card(&worker.launch);break;
            case RESET:rc=saturn_session_reset();break;
            case CAPTURE_SIZE:rc=saturn_session_capture_size();break;
            case CAPTURE:rc=saturn_session_capture(worker.out,worker.bytes);break;
            case CHECKPOINT:rc=saturn_session_checkpoint();break;
            case ROLLBACK:rc=saturn_session_rollback();break;
            case SAVE_SLOT:rc=saturn_session_save_slot(worker.argument);break;
            case LOAD_SLOT:rc=saturn_session_load_slot(worker.argument);break;
            case FRAME:rc=saturn_session_frame();break;
            case RETAINED:rc=saturn_session_retained();break;
            case DIRTY:rc=saturn_session_backup_dirty();break;
            case COPY:rc=saturn_session_backup_copy(worker.out,worker.bytes);break;
            case FLUSH:rc=saturn_session_backup_flush();break;
            case READ32:rc=saturn_session_read32(worker.argument,worker.out);break;
            case END:rc=saturn_session_retained()?saturn_session_end(worker.argument):0;break;
        }
        if(starting(worker.command)) {
            /* The session/core own their copies after begin. No stale request,
             * BIOS/media path or initial-backup borrow survives this command. */
            memset(&worker.launch,0,sizeof worker.launch);
            memset(worker.bios,0,sizeof worker.bios);memset(worker.media,0,sizeof worker.media);
        }
        worker.result=rc;
        event_signal(&worker.done,false);
    }
    return 0;
}
static int call(int command,const struct saturn_session_request *launch,uint32_t argument,void *out,size_t bytes)
{
    enter_critical_section();
    if(worker.requested){exit_critical_section();return -2;}
    worker.requested=1;exit_critical_section();
    int rc=-3;
    if(worker.unavailable)goto finish;
    if(command==END && argument>1){rc=-1;goto finish;}
    if(command==COPY || command==READ32 || command==CAPTURE) {
        if(!outside(out,bytes) ||
           (command==COPY&&bytes!=65536) || (command==CAPTURE&&(!bytes||bytes>SATURN_LK_CAPTURE_MAX)) ||
           (command==READ32&&((uintptr_t)out&3u))) {rc=-1;goto finish;}
    }
    if(starting(command)) {
        if(!span(launch,sizeof *launch) || (uintptr_t)launch%__alignof__(*launch) ||
           !apart(launch,sizeof *launch,&worker,sizeof worker)) {rc=-1;goto finish;}
        struct saturn_session_request q=*launch;
        if(path(worker.bios,q.bios_path) || (q.media_path&&path(worker.media,q.media_path))) {rc=-1;goto finish;}
        worker.launch=q;worker.launch.bios_path=worker.bios;
        worker.launch.media_path=q.media_path?worker.media:0;
    } else if(!worker.thread) {rc=command==END||command==RETAINED?0:-1;goto finish;}
    if(!worker.thread) {
        worker.stack=ayaneo_emu_stack(EMU_STACK_SATURN,EMU_STACK_BYTES);
        if(!worker.stack)goto finish;
        if(launch_live()){rc=-1;goto finish;}
        event_init(&worker.kick,false,EVENT_FLAG_AUTOUNSIGNAL);
        event_init(&worker.done,false,EVENT_FLAG_AUTOUNSIGNAL);
        worker.thread=thread_create_on_stack("saturn_emu",run,0,DEFAULT_PRIORITY,worker.stack,EMU_STACK_BYTES);
        if(!worker.thread)goto finish;
        /* A possibly allocated suspended thread may still own this stack.
         * Never retry thread creation or execute commands inline on failure. */
        if(thread_resume(worker.thread)){worker.unavailable=1;goto finish;}
    } else if(starting(command)&&launch_live()){rc=-1;goto finish;}
    worker.command=command;worker.argument=argument;worker.out=out;worker.bytes=bytes;
    event_signal(&worker.kick,false);
    while(event_wait(&worker.done)){}
    rc=worker.result;
finish:
    worker.out=0;worker.bytes=0;
    if(starting(command)) {
        memset(&worker.launch,0,sizeof worker.launch);
        memset(worker.bios,0,sizeof worker.bios);memset(worker.media,0,sizeof worker.media);
    }
    enter_critical_section();worker.requested=0;exit_critical_section();return rc;
}
int saturn_worker_begin(const struct saturn_session_request *q) {return call(BEGIN,q,0,0,0);}
int saturn_worker_begin_card(const struct saturn_session_request *q) {return call(BEGIN_CARD,q,0,0,0);}
int saturn_worker_retained(void) {return call(RETAINED,0,0,0,0);}
int saturn_worker_reset(void) {return call(RESET,0,0,0,0);}
int saturn_worker_capture_size(void) {return call(CAPTURE_SIZE,0,0,0,0);}
int saturn_worker_capture(void *p,size_t n) {return call(CAPTURE,0,0,p,n);}
int saturn_worker_checkpoint(void) {return call(CHECKPOINT,0,0,0,0);}
int saturn_worker_rollback(void) {return call(ROLLBACK,0,0,0,0);}
int saturn_worker_save_slot(unsigned slot) {return call(SAVE_SLOT,0,slot,0,0);}
int saturn_worker_load_slot(unsigned slot) {return call(LOAD_SLOT,0,slot,0,0);}
int saturn_worker_frame(void) {return call(FRAME,0,0,0,0);}
int saturn_worker_backup_dirty(void) {return call(DIRTY,0,0,0,0);}
int saturn_worker_backup_copy(void *p,size_t n) {return call(COPY,0,0,p,n);}
int saturn_worker_backup_flush(void) {return call(FLUSH,0,0,0,0);}
int saturn_worker_read32(uint32_t address,uint32_t *p) {return call(READ32,0,address,p,sizeof *p);}
int saturn_worker_end(uint32_t discard) {return call(END,0,discard,0,0);}
