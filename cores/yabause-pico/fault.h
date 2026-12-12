/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_SATURN_FAULT_H
#define PICO_SATURN_FAULT_H
#include <stdint.h>
/* Bootstrap-only: seed once before any protected module API call. The LK
 * loader supplies the nonzero boot value; it is immutable for module lifetime.
 * Do not rekey across game sessions or while protected frames are active. */
int saturn_stack_seed(uint32_t);
int saturn_stack_ready(void);
void __wrap___stack_chk_fail(void) __attribute__((__noreturn__));
int __wrap_raise(int) __attribute__((__noreturn__));
#endif
