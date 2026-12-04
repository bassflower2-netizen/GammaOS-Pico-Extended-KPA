/* SPDX-License-Identifier: GPL-2.0-or-later; test scheduler/physical stack only. */
#ifndef PS1_TEST_WORKER_POSIX_H
#define PS1_TEST_WORKER_POSIX_H
extern int ps1_test_no_stack,ps1_test_no_thread,ps1_test_no_resume;
extern unsigned ps1_test_thread_attempts,ps1_test_thread_starts;
void ps1_test_worker_require_current(void);
#endif
