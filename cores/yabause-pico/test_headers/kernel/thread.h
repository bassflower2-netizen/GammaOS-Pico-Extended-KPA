/* Test scheduler boundary; the production admission implementation is linked. */
#ifndef SATURN_TEST_THREAD_H
#define SATURN_TEST_THREAD_H
#include <stdbool.h>
#include <sys/types.h>
typedef struct thread thread_t;
typedef int (*thread_start_routine)(void *);
#define DEFAULT_PRIORITY 16
void thread_sleep(time_t);
void enter_critical_section(void);
void exit_critical_section(void);
thread_t *thread_create_on_stack(const char *,thread_start_routine,void *,int,void *,unsigned);
thread_t *thread_create(const char *,thread_start_routine,void *,int,unsigned);
int thread_resume(thread_t *);
#endif
