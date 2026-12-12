/* SPDX-License-Identifier: GPL-2.0-or-later; test-only compiler SSP probe. */
#include <stdint.h>
extern uintptr_t __stack_chk_guard;
__attribute__((__noinline__)) unsigned saturn_stack_probe(unsigned corrupt)
{
    volatile unsigned char bytes[32];
    for(unsigned i=0;i<32;i++)bytes[i]=(unsigned char)(i+37u);
    /* Change the comparison value, not stack memory: no out-of-bounds test UB.
     * The compiler-generated epilogue must detect this and cannot return. */
    if(corrupt)__stack_chk_guard^=(uintptr_t)1;
    return bytes[31];
}
