/* Test event implementation preserves LK's auto-unsignal handoff contract. */
#ifndef SATURN_TEST_EVENT_H
#define SATURN_TEST_EVENT_H
#include <kernel/thread.h>
#include <pthread.h>
typedef struct { pthread_mutex_t lock; pthread_cond_t wake; int initialized,state; } event_t;
#define EVENT_FLAG_AUTOUNSIGNAL 1
void event_init(event_t *,bool,unsigned);
int event_wait(event_t *);
int event_signal(event_t *,bool);
#endif
