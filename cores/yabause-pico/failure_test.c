/* SPDX-License-Identifier: GPL-2.0-or-later; actual engine fault/retry lifecycle. */
#define _POSIX_C_SOURCE 200112L
#include "engine.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
void __wrap_free(void *);
static unsigned av,diagnostics;
static void report(void *ctx,const struct saturn_diagnostic *record)
{
    (void)ctx;assert(record&&record->size==sizeof *record&&record->length<256&&record->text[record->length]==0);
    assert(saturn_engine_frame()==SATURN_BUSY&&saturn_engine_end()==SATURN_BUSY);++diagnostics;
}
static void show(void *ctx,const uint16_t *p,unsigned w,unsigned h,size_t pitch)
{(void)ctx;assert(p&&w&&h&&pitch);++av;assert(saturn_engine_end()==SATURN_BUSY);}
static size_t sound(void *ctx,const int16_t *p,size_t n)
{(void)ctx;assert(p&&n);++av;return n;}
static const uint8_t program[]={0xd1,0x03,0xe0,0x00,0x70,0x01,0x21,0x02,0xaf,0xfc,0x00,0x09,
    0x00,0x09,0x00,0x09,0x06,0x00,0x80,0x00};
int main(int argc,char **argv)
{
    assert(!saturn_stack_seed(UINT32_C(0x6ba79100))&&saturn_stack_ready());
    const size_t bytes=SATURN_ENGINE_ARENA_MIN;unsigned char *allocation;
    assert(!posix_memalign((void **)&allocation,32,bytes+64));unsigned char *memory=allocation+32;
    struct saturn_engine_config config={.size=sizeof config,.bootstrap=1,.video=show,.audio=sound,.diagnostic=report};
    if(argc==2 && !strcmp(argv[1],"ownership")) {
        assert(!saturn_engine_begin(memory,bytes,&config));
        assert(saturn_arena_fail_after(1)); /* hook cannot change an admitted engine */
        __wrap_free(memory+4); /* invalid ARM32-aligned handle must not read an unaligned header */
        assert(saturn_engine_frame()==SATURN_ENGINE&&!av);
        assert(saturn_engine_end()==SATURN_ENGINE&&saturn_engine_retained());
        puts("Saturn allocator ownership fault retains admission without unsafe teardown");
        return 0; /* process ends the deliberately quarantined native instance */
    }
    int ramcart=argc==2&&!strcmp(argv[1],"ramcart");
    const unsigned carts[]={0,1,4};
    unsigned total=0;
    for(unsigned profile=ramcart?1:0;profile<(ramcart?3:1);profile++) {
    config.cart_ram_mib=carts[profile];
    for(unsigned pal=0;pal<2;pal++) {
      unsigned covered=0;
      for(size_t fail=1;fail<=256;fail++) {
        memset(allocation,0xa5,32);memset(memory+bytes,0x5a,32);av=0;
        assert(!saturn_arena_fail_after(fail));config.pal=pal;
        int rc=saturn_engine_begin(memory,bytes,&config);
        if(!rc) {assert(!saturn_engine_end());assert(covered>20);break;}
        assert(rc==SATURN_ENGINE);
        if(saturn_engine_retained())fprintf(stderr,"retained after failed allocation %zu\n",fail);
        assert(!saturn_engine_retained()&&!av&&SaturnOwnedNoise()==0);
        assert(saturn_engine_frame()==SATURN_ENGINE);
        struct saturn_arena_stats stats;saturn_arena_stats(&stats);
        assert(!stats.capacity&&!stats.used&&!stats.live&&!stats.failed);
        assert(!saturn_arena_fail_after(0));assert(!saturn_engine_begin(memory,bytes,&config));
        assert(!saturn_engine_bootstrap(0,program,sizeof program,0x06001000u,0x06001000u));
        assert(!saturn_engine_frame());uint32_t n=0;
        assert(!saturn_engine_read32(0x06008000u,&n)&&n>0&&av>0);
        assert(!saturn_engine_end()&&!saturn_engine_retained()&&SaturnOwnedNoise()==0);
        for(unsigned i=0;i<32;i++)assert(allocation[i]==0xa5&&memory[bytes+i]==0x5a);
        ++covered;
        printf("Saturn failed allocation %zu cleaned; PAL=%u native frame retry passed\n",fail,config.pal);
        assert(fail<256);
      }
      total+=covered;
      printf("Saturn real partial-init OOM cleanup and immediate frame/reopen passed: PAL=%u cart-MiB=%u %u allocation boundaries\n",pal,config.cart_ram_mib,covered);
    }
    }
    assert(total>(ramcart?80u:40u));
    assert(diagnostics>0);
    free(allocation);return 0;
}
