/* SPDX-License-Identifier: GPL-2.0-or-later; host LK's event/stack primitives.
 * Worker, hardware bridge, core admission, FAT loader and engine remain real in
 * the native test. Guard pages enforce the actual 256 KiB stack budget. */
#define _GNU_SOURCE
#include "worker_posix.h"
#include "../../emu/gba/emu_stack.h"
#include <kernel/event.h>
#include <assert.h>
#include <pthread.h>
#include <sys/mman.h>
#include <unistd.h>
#include <string.h>
#include <stdint.h>
int ps1_test_no_stack,ps1_test_no_thread,ps1_test_no_resume;
unsigned ps1_test_thread_attempts,ps1_test_thread_starts;
static pthread_mutex_t critical=PTHREAD_MUTEX_INITIALIZER;
struct thread {pthread_t id;thread_start_routine start;void *arg,*stack;unsigned size;};
static struct thread instance;
static void *stack_base;
static __thread int on_worker;
void enter_critical_section(void) {assert(!pthread_mutex_lock(&critical));}
void exit_critical_section(void) {assert(!pthread_mutex_unlock(&critical));}
void *ayaneo_emu_stack(unsigned slot,unsigned size)
{
    assert(slot==EMU_STACK_PS1 && slot==7 && size==262144);
    if (ps1_test_no_stack) return 0;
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
    assert(!strcmp(name,"ps1_emu") && priority==DEFAULT_PRIORITY && entry && size==262144 && stack==stack_base);
    ++ps1_test_thread_attempts;
    if (ps1_test_no_thread) return 0;
    assert(!instance.start);instance.start=entry;instance.arg=arg;instance.stack=stack;instance.size=size;return &instance;
}
thread_t *thread_create(const char *name,thread_start_routine start,void *arg,int priority,unsigned size)
{(void)name;(void)start;(void)arg;(void)priority;(void)size;assert(0 && "No LK heap/inline stack fallback");return 0;}
static void *start(void *ctx)
{struct thread *t=ctx;on_worker=1;int rc=t->start(t->arg);(void)rc;assert(0 && "Persistent worker returned");return 0;}
int thread_resume(thread_t *t)
{
    assert(t==&instance && !ps1_test_thread_starts);
    if (ps1_test_no_resume) return -1;
    pthread_attr_t attr;assert(!pthread_attr_init(&attr));
    assert(!pthread_attr_setguardsize(&attr,0) && !pthread_attr_setstack(&attr,t->stack,t->size));
    ++ps1_test_thread_starts;
    assert(!pthread_create(&t->id,&attr,start,t) && !pthread_attr_destroy(&attr));return 0;
}
void ps1_test_worker_require_current(void)
{
    assert(ps1_test_thread_starts==1 && on_worker);
    volatile unsigned char local=0;
    assert((uintptr_t)&local>=(uintptr_t)instance.stack &&
           (uintptr_t)&local<(uintptr_t)instance.stack+instance.size);
}
void event_init(event_t *e,bool initial,unsigned flags)
{
    assert(flags==EVENT_FLAG_AUTOUNSIGNAL);
    if (!e->initialized) {assert(!pthread_mutex_init(&e->lock,0) && !pthread_cond_init(&e->wake,0));e->initialized=1;}
    assert(!pthread_mutex_lock(&e->lock));e->state=initial;assert(!pthread_mutex_unlock(&e->lock));
}
int event_wait(event_t *e)
{
    assert(e->initialized && !pthread_mutex_lock(&e->lock));
    while(!e->state)assert(!pthread_cond_wait(&e->wake,&e->lock));
    e->state=0;assert(!pthread_mutex_unlock(&e->lock));return 0;
}
int event_signal(event_t *e,bool reschedule)
{
    assert(e->initialized && !reschedule && !pthread_mutex_lock(&e->lock));e->state=1;
    assert(!pthread_cond_signal(&e->wake) && !pthread_mutex_unlock(&e->lock));return 0;
}
