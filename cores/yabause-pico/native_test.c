/* SPDX-License-Identifier: GPL-2.0-or-later; original SH-2 fixture, no BIOS/ROM. */
#define _POSIX_C_SOURCE 200112L
#include "engine.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned videos,audios,reentry;
static void show(void *ctx,const uint16_t *p,unsigned w,unsigned h,size_t pitch)
{
    assert(ctx==&videos&&p&&w>=320&&h>=224&&pitch==(size_t)w*2u);++videos;
    assert(saturn_engine_frame()==SATURN_BUSY&&saturn_engine_end()==SATURN_BUSY);++reentry;
}
static size_t sound(void *ctx,const int16_t *p,size_t n)
{assert(ctx==&videos&&p&&n&&n<=4096);audios+=(unsigned)n;return n;}
int main(void)
{
    const size_t bytes=SATURN_ENGINE_ARENA_MIN;
    unsigned char *storage;assert(!posix_memalign((void **)&storage,32,bytes+64));
    unsigned char *memory=storage+32;
    for(unsigned profile=0;profile<4;profile++) {
        memset(storage,0xa5,32);memset(memory+bytes,0x5a,32);
        struct saturn_engine_config config={.size=sizeof config,.pal=profile&1u,.bootstrap=1,
            .context=&videos,.video=show,.audio=sound};
        config.pal=2;assert(saturn_engine_begin(memory,bytes,&config)==SATURN_ARGUMENT&&!saturn_engine_retained());
        config.pal=profile&1u;
        config.bootstrap=0;assert(saturn_engine_begin(memory,bytes,&config)==SATURN_ARGUMENT);
        config.bootstrap=1;config.disc="unvalidated.cue";
        assert(saturn_engine_begin(memory,bytes,&config)==SATURN_ARGUMENT);config.disc=0;
        config.bios="unvalidated.bin";assert(saturn_engine_begin(memory,bytes,&config)==SATURN_ARGUMENT);config.bios=0;
        assert(saturn_engine_begin(memory+1,bytes-1,&config)==SATURN_ARGUMENT);
        assert(!saturn_engine_begin(memory,bytes,&config));assert(saturn_engine_retained());
        assert(saturn_engine_begin(memory,bytes,&config)==SATURN_BUSY);
        /* mov.l @(3,PC),r1; mov #0,r0; add #1,r0; mov.l r0,@r1;
         * bra add; nop; padding; 0x06008000. Delay slot included. */
        uint8_t program[]={0xd1,0x03,0xe0,0x00,0x70,0x01,0x21,0x02,0xaf,0xfc,0x00,0x09,
            0x00,0x09,0x00,0x09,0x06,0x00,0x80,0x00};
        assert(saturn_engine_bootstrap(2,program,sizeof program,0x06001000u,0x06001000u)==SATURN_ARGUMENT);
        assert(saturn_engine_bootstrap(0,program,sizeof program-1,0x06001000u,0x06001000u)==SATURN_ARGUMENT);
        assert(saturn_engine_bootstrap(0,program,sizeof program,0x060ffff0u,0x060ffff0u)==SATURN_ARGUMENT);
        assert(!saturn_engine_bootstrap(0,program,sizeof program,0x06001000u,0x06001000u));
        program[19]=4;
        assert(!saturn_engine_bootstrap(1,program,sizeof program,0x06002000u,0x06002000u));
        uint32_t previous[2]={0};unsigned first_video=videos,first_audio=audios;
        for(unsigned frame=0;frame<3;frame++) {
            assert(!saturn_engine_frame());
            for(unsigned cpu=0;cpu<2;cpu++) {
                uint32_t n=0;assert(!saturn_engine_read32(0x06008000u+cpu*4u,&n));
                if(n<=previous[cpu])fprintf(stderr,"profile=%u frame=%u cpu=%u value=%u old=%u\n",profile,frame,cpu,n,previous[cpu]);
                assert(n>previous[cpu]);previous[cpu]=n;
            }
        }
        assert(videos>first_video&&audios>first_audio&&reentry);
        assert(saturn_engine_bootstrap(0,program,sizeof program,0x06001000u,0x06001000u)==SATURN_ARGUMENT);
        uint32_t out=123;assert(saturn_engine_read32(0x060ffffdu,&out)==SATURN_ARGUMENT&&out==123);
        uint8_t unaligned[8] __attribute__((aligned(4)));memset(unaligned,0xa5,sizeof unaligned);
        assert(saturn_engine_read32(0x06008000u,(uint32_t *)(unaligned+1))==SATURN_ARGUMENT);
        for(unsigned i=0;i<sizeof unaligned;i++)assert(unaligned[i]==0xa5);
        struct saturn_arena_stats stats;saturn_arena_stats(&stats);
        assert(stats.used>0&&!stats.failed&&stats.used<=bytes);
        printf("Saturn native dual SH-2 + software VDP + SCSP callbacks passed: PAL=%u RAM=%u/%u video=%u audio=%u arena=%zu\n",
            profile&1u,previous[0],previous[1],videos-first_video,audios-first_audio,stats.used);
        assert(!saturn_engine_end()&&!saturn_engine_retained());
        assert(saturn_engine_frame()==SATURN_ENGINE);
        for(unsigned i=0;i<32;i++)assert(storage[i]==0xa5&&memory[bytes+i]==0x5a);
    }
    free(storage);return 0;
}
