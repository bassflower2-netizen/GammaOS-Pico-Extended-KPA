/* SPDX-License-Identifier: GPL-2.0-or-later; test scheduler/physical stack only. */
#ifndef SATURN_TEST_WORKER_POSIX_H
#define SATURN_TEST_WORKER_POSIX_H
#include "../../emu/gba/emu_stack.h"
extern int saturn_test_no_stack,saturn_test_no_thread,saturn_test_no_resume;
extern unsigned saturn_test_thread_attempts,saturn_test_thread_starts;
extern unsigned saturn_test_wait_failures,saturn_test_concurrent_checks;
int saturn_test_critical_active(void);
void saturn_test_worker_require_current(void);
#endif
