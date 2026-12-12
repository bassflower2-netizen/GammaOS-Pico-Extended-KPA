/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "fault.h"
#include <stdint.h>
/* This bootstrap/fatal provider alone cannot be stack-protected against the
 * guard it initializes. Core protection is unchanged and separately tested. */
uintptr_t __stack_chk_guard __attribute__((__visibility__("hidden")));
static unsigned seeded;
static volatile uint32_t fault_code;
int saturn_stack_seed(uint32_t value)
{
    if(!value || seeded)return -1;
    __stack_chk_guard=(uintptr_t)value;seeded=1;return 0;
}
int saturn_stack_ready(void) {return (int)seeded;}
void __wrap___stack_chk_fail(void)
{fault_code=UINT32_C(0x535350);__builtin_trap();}
int __wrap_raise(int signal)
{
    /* Selected compiler arithmetic failures are fatal, not POSIX dispatch. */
    fault_code=UINT32_C(0x80000000)|(uint32_t)signal;__builtin_trap();
}
