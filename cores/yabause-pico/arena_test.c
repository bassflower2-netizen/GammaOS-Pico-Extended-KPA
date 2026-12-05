/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "arena.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
void *__wrap_malloc(size_t);
void *__wrap_calloc(size_t,size_t);
void *__wrap_realloc(void *,size_t);
void __wrap_free(void *);
int __wrap_posix_memalign(void **,size_t,size_t);
static unsigned char memory[4096] __attribute__((aligned(32)));
int main(void)
{
    assert(!__wrap_malloc(1));assert(saturn_arena_begin(memory+1,sizeof memory-1));
    assert(!saturn_arena_begin(memory,sizeof memory));assert(saturn_arena_begin(memory,sizeof memory));
    char *p=__wrap_calloc(5,3);assert(p&&!((uintptr_t)p&31u));
    for(unsigned i=0;i<15;i++)assert(!p[i]);
    memcpy(p,"original",9);
    assert(!__wrap_realloc(p,SIZE_MAX));assert(!memcmp(p,"original",9));
    char *q=__wrap_realloc(p,40);assert(q&&!memcmp(q,"original",9));
    void *aligned=(void *)1;assert(__wrap_posix_memalign(&aligned,3,4)==22&&aligned==(void *)1);
    assert(!__wrap_posix_memalign(&aligned,256,17)&&!((uintptr_t)aligned&255u));
    __wrap_free(q);__wrap_free(aligned);
    struct saturn_arena_stats stats;saturn_arena_stats(&stats);assert(stats.live==0&&stats.failed&&stats.used<=sizeof memory);
    saturn_arena_release();assert(!saturn_arena_begin(memory,sizeof memory));
    p=__wrap_malloc(1);assert(p);__wrap_free(p);__wrap_free(p);
    saturn_arena_stats(&stats);assert(stats.failed);saturn_arena_release();
    assert(!saturn_arena_begin(memory,sizeof memory));assert(!__wrap_calloc(SIZE_MAX,2));
    saturn_arena_stats(&stats);assert(stats.failed);saturn_arena_release();
    assert(!saturn_arena_begin(memory,sizeof memory));p=__wrap_malloc(32);assert(p);
    __wrap_free(p+4);saturn_arena_stats(&stats);assert(stats.failed==SATURN_ARENA_OWNERSHIP&&stats.live==1);
    __wrap_free(p);saturn_arena_stats(&stats);assert(!stats.live);saturn_arena_release();
    puts("Saturn lifetime allocator bounds, alignment, zeroing, overflow, realloc retention and ownership checks passed");return 0;
}
