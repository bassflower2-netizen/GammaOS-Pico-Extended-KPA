/* SPDX-License-Identifier: GPL-2.0-or-later; host LK's event/stack primitives.
 * Worker, hardware bridge, core admission, FAT loader and engine remain real in
 * the native test. Guard pages enforce the actual 256 KiB stack budget. */
#define _GNU_SOURCE
#include "worker_posix.h"
#include "../../emu/saturn/saturn_worker.h"
#include "../../emu/gba/emu_stack.h"
#include <kernel/event.h>
#include <assert.h>
#include <pthread.h>
#include <sys/mman.h>
#include <unistd.h>
#include <string.h>
#include <stdint.h>
int saturn_test_no_stack,saturn_test_no_thread,saturn_test_no_resume;
unsigned saturn_test_thread_attempts,saturn_test_thread_starts;
unsigned saturn_test_wait_failures,saturn_test_concurrent_checks;
static pthread_mutex_t critical=PTHREAD_MUTEX_INITIALIZER;
struct thread {pthread_t id;thread_start_routine start;void *arg,*stack;unsigned size;};
static struct thread instance;
static void *stack_base;
static __thread int on_worker,holding_critical,wait_failed;
void enter_critical_section(void) {assert(!holding_critical&&!pthread_mutex_lock(&critical));holding_critical=1;}
void exit_critical_section(void) {assert(holding_critical);holding_critical=0;assert(!pthread_mutex_unlock(&critical));}
int saturn_test_critical_active(void) {return holding_critical;}
void *ayaneo_emu_stack(unsigned slot,unsigned size)
{
    assert(slot==EMU_STACK_SATURN && slot==8 && size==262144);
    if (saturn_test_no_stack) return 0;
    if (!stack_base) {
        unsigned page=(unsigned)sysconf(_SC_PAGESIZE);assert(page && !(size%page));
        uint8_t *map=mmap(0,size+2u*page,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
        assert(map!=MAP_FAILED && !mprotect(map+page,size,PROT_READ|PROT_WRITE));
        stack_base=map+page;
    }
    return stack_base;
}
thread_t *thread_create_on_stack(const char *name,thread_start_routine entry,void *arg,int priority,void *stack,unsigned size)
{
    assert(!strcmp(name,"saturn_emu") && priority==DEFAULT_PRIORITY && entry && size==262144 && stack==stack_base);
    ++saturn_test_thread_attempts;
    if (saturn_test_no_thread) return 0;
    assert(!instance.start);instance.start=entry;instance.arg=arg;instance.stack=stack;instance.size=size;return &instance;
}
thread_t *thread_create(const char *name,thread_start_routine start,void *arg,int priority,unsigned size)
{(void)name;(void)start;(void)arg;(void)priority;(void)size;assert(0 && "No LK heap/inline stack fallback");return 0;}
static void *start(void *ctx)
{struct thread *t=ctx;on_worker=1;int rc=t->start(t->arg);(void)rc;assert(0 && "Persistent worker returned");return 0;}
int thread_resume(thread_t *t)
{
    assert(t==&instance && !saturn_test_thread_starts);
    if (saturn_test_no_resume) return -1;
    pthread_attr_t attr;assert(!pthread_attr_init(&attr));
    assert(!pthread_attr_setguardsize(&attr,0) && !pthread_attr_setstack(&attr,t->stack,t->size));
    ++saturn_test_thread_starts;
    assert(!pthread_create(&t->id,&attr,start,t) && !pthread_attr_destroy(&attr));return 0;
}
static void *concurrent(void *context)
{
    (void)context;assert(!on_worker);
    assert(saturn_worker_begin((const void *)(uintptr_t)1)==-2&&saturn_worker_frame()==-2&&saturn_worker_end(1)==-2);
    assert(saturn_worker_retained()==-2&&saturn_worker_backup_dirty()==-2&&saturn_worker_backup_flush()==-2);
    assert(saturn_worker_backup_copy(0,0)==-2&&saturn_worker_read32(0,0)==-2);
    assert(saturn_worker_reset()==-2&&saturn_worker_capture_size()==-2&&saturn_worker_capture(0,0)==-2);
    assert(saturn_worker_checkpoint()==-2&&saturn_worker_rollback()==-2);return 0;
}
void saturn_test_worker_require_current(void)
{
    assert(saturn_test_thread_starts==1 && on_worker);
    volatile unsigned char local=0;
    assert((uintptr_t)&local>=(uintptr_t)instance.stack &&
           (uintptr_t)&local<(uintptr_t)instance.stack+instance.size);
    if(!saturn_test_concurrent_checks) {
        ++saturn_test_concurrent_checks;pthread_t caller;
        assert(!pthread_create(&caller,0,concurrent,0)&&!pthread_join(caller,0));
    }
}
void event_init(event_t *e,bool initial,unsigned flags)
{
    assert(flags==EVENT_FLAG_AUTOUNSIGNAL);
    if (!e->initialized) {assert(!pthread_mutex_init(&e->lock,0) && !pthread_cond_init(&e->wake,0));e->initialized=1;}
    assert(!pthread_mutex_lock(&e->lock));e->state=initial;assert(!pthread_mutex_unlock(&e->lock));
}
int event_wait(event_t *e)
{
    assert(!pthread_mutex_lock(&critical));
    if(!wait_failed&&saturn_test_wait_failures) {
        wait_failed=1;--saturn_test_wait_failures;assert(!pthread_mutex_unlock(&critical));return -1;
    }
    assert(!pthread_mutex_unlock(&critical));
    assert(e->initialized && !pthread_mutex_lock(&e->lock));
    while(!e->state)assert(!pthread_cond_wait(&e->wake,&e->lock));
    e->state=0;assert(!pthread_mutex_unlock(&e->lock));return 0;
}
int event_signal(event_t *e,bool reschedule)
{
    assert(e->initialized && !reschedule && !pthread_mutex_lock(&e->lock));e->state=1;
    assert(!pthread_cond_signal(&e->wake) && !pthread_mutex_unlock(&e->lock));return 0;
}
