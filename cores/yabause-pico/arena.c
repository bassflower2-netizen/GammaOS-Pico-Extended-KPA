/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "arena.h"
#include <string.h>
#define LIVE UINT64_C(0x534154414C4C4F43)
#define DEAD UINT64_C(0x5341544652454544)
struct block { uint64_t magic; size_t bytes; };
static unsigned char *base;
static size_t capacity,used,live;
static unsigned failed;
#ifdef SATURN_ARENA_TESTING
static size_t allocation_limit,allocation_calls;
int saturn_arena_fail_after(size_t n)
{ if(base)return -1;allocation_limit=n;return 0; }
#endif
int saturn_arena_begin(void *p,size_t n)
{
    if(base || !p || ((uintptr_t)p&31u) || n<32 || n>UINTPTR_MAX-(uintptr_t)p)return -1;
    base=p;capacity=n;used=live=failed=0;
#ifdef SATURN_ARENA_TESTING
    allocation_calls=0;
#endif
    return 0;
}
void saturn_arena_stats(struct saturn_arena_stats *out)
{ if(out)*out=(struct saturn_arena_stats){capacity,used,live,failed}; }
void saturn_arena_release(void) {base=0;capacity=used=live=failed=0;}
static void *allocate(size_t n,size_t alignment)
{
    if(!base || !alignment || (alignment&(alignment-1u)) || alignment<sizeof(void *))return 0;
#ifdef SATURN_ARENA_TESTING
    if(allocation_limit && ++allocation_calls>=allocation_limit)goto fail;
#endif
    if(alignment<32)alignment=32;
    if(!n)n=1;
    uintptr_t b=(uintptr_t)base;
    if(used>capacity || capacity-used<32 || alignment-1u>UINTPTR_MAX-(b+used+32))goto fail;
    uintptr_t p=(b+used+32+alignment-1u)&~(uintptr_t)(alignment-1u);
    if(p-b>capacity || n>capacity-(p-b))goto fail;
    struct block *h=(struct block *)(p-32);h->magic=LIVE;h->bytes=n;
    used=(size_t)(p-b)+n;++live;return (void *)p;
fail: failed|=SATURN_ARENA_OOM;return 0;
}
static struct block *block(void *p)
{
    uintptr_t a=(uintptr_t)p,b=(uintptr_t)base;
    if(!base || a<b || a-b<32 || a-b>used || (a&31u))goto fail;
    struct block *h=(struct block *)(a-32);
    if(h->magic!=LIVE || h->bytes>used-(a-b))goto fail;
    return h;
fail: failed|=SATURN_ARENA_OWNERSHIP;return 0;
}
void *__wrap_malloc(size_t n) {return allocate(n,32);}
void *__wrap_calloc(size_t n,size_t m)
{
    if(m && n>SIZE_MAX/m){failed|=SATURN_ARENA_OOM;return 0;}
    size_t bytes=n*m;void *p=allocate(bytes,32);if(p)memset(p,0,bytes);return p;
}
void __wrap_free(void *p)
{ if(p){struct block *h=block(p);if(h){h->magic=DEAD;--live;}} }
void *__wrap_realloc(void *p,size_t n)
{
    if(!p)return allocate(n,32);
    struct block *h=block(p);if(!h)return 0;
    if(!n){__wrap_free(p);return 0;}
    void *q=allocate(n,32);if(!q)return 0;
    memcpy(q,p,n<h->bytes?n:h->bytes);__wrap_free(p);return q;
}
void *__wrap_memalign(size_t alignment,size_t n) {return allocate(n,alignment);}
void *__wrap_aligned_alloc(size_t alignment,size_t n)
{return alignment && !(n%alignment)?allocate(n,alignment):0;}
int __wrap_posix_memalign(void **out,size_t alignment,size_t n)
{
    if(!out || alignment<sizeof(void *) || (alignment&(alignment-1u)))return 22;
    void *p=allocate(n,alignment);if(!p)return 12;*out=p;return 0;
}
char *__wrap_strdup(const char *s)
{
    size_t n=strlen(s);if(n==SIZE_MAX){failed|=SATURN_ARENA_OOM;return 0;}
    char *p=allocate(n+1,32);if(p)memcpy(p,s,n+1);return p;
}
char *__wrap_strndup(const char *s,size_t limit)
{
    size_t n=0;while(n<limit && s[n])++n;
    if(n==SIZE_MAX){failed|=SATURN_ARENA_OOM;return 0;}
    char *p=allocate(n+1,32);if(p){memcpy(p,s,n);p[n]=0;}return p;
}
