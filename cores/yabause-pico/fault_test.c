/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "fault.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
extern uintptr_t __stack_chk_guard;
unsigned saturn_stack_probe(unsigned);
int main(int argc,char **argv)
{
    assert(!saturn_stack_ready()&&saturn_stack_seed(0)==-1&&!saturn_stack_ready());
    assert(!saturn_stack_seed(UINT32_C(0x49a7c300))&&saturn_stack_ready());
    assert(__stack_chk_guard==(uintptr_t)UINT32_C(0x49a7c300));
    assert(saturn_stack_seed(UINT32_C(0x61b8d400))==-1&&__stack_chk_guard==(uintptr_t)UINT32_C(0x49a7c300));
    assert(saturn_stack_probe(0)==68);
    if(argc==2) {
        if(!strcmp(argv[1],"stack"))(void)saturn_stack_probe(1);
        else if(!strcmp(argv[1],"signal"))__wrap_raise(8);
        else if(!strcmp(argv[1],"direct"))__wrap___stack_chk_fail();
        else return 2;
        return 3;
    }
    puts("Saturn immutable nonzero module stack seed and actual compiler-protected return passed; reseeding rejected");
    return 0;
}
