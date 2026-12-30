/* SPDX-License-Identifier: GPL-2.0-or-later; owned service capture contracts. */
#include "rtc.h"
#include "ticks.h"
#include "noise.h"
#include <assert.h>
#include <stdio.h>
static unsigned calls;static uint64_t supplied;static int fail;
static int clock_us(void *ctx,uint64_t *out) {assert(ctx==&calls);++calls;*out=supplied;return fail;}
static uint32_t step(uint32_t x) {x^=x<<13;x^=x>>17;x^=x<<5;return x;}
int main(void)
{
    uint64_t value;uint32_t fraction,fields[3];
    for(unsigned pal=0;pal<2;pal++) {
        saturn_rtc_begin(951868799);saturn_ticks_bind(0,0);
        uint64_t units=0,thirds=0;
        for(unsigned i=0;i<125;i++) {
            saturn_rtc_frame(pal);saturn_ticks_frame(pal);units+=pal?1200u:1001u;thirds+=pal?60000u:50050u;
            for(unsigned repeat=0;repeat<3;repeat++) {
                saturn_rtc_capture(&value,&fraction);assert(value==951868799u+units/60000u&&fraction==units%60000u);
                saturn_ticks_capture(&value,fields);assert(value==thirds/3u&&fields[0]==thirds%3u&&!fields[1]&&!fields[2]);
            }
        }
    }
    saturn_rtc_begin(SATURN_RTC_MAX);for(unsigned i=0;i<61;i++)saturn_rtc_frame(0);
    saturn_rtc_capture(&value,&fraction);assert(value==SATURN_RTC_MAX&&fraction==(61u*1001u)%60000u);
    saturn_ticks_bind(&calls,clock_us);supplied=123456;
    assert(!saturn_ticks_sample()&&calls==1);
    for(unsigned i=0;i<5;i++){saturn_ticks_capture(&value,fields);assert(value==supplied&&!fields[0]&&fields[1]==1&&fields[2]==1&&calls==1);saturn_ticks_frame(i&1u);}
    supplied=123457;assert(!saturn_ticks_sample()&&calls==2);
    fail=1;assert(saturn_ticks_sample()==-1&&saturn_ticks_fault()&&calls==3);
    saturn_ticks_capture(&value,fields);assert(value==supplied&&calls==3);
    saturn_ticks_release();saturn_ticks_capture(&value,fields);assert(!value&&!fields[0]&&!fields[1]&&!fields[2]);
    saturn_rtc_release();saturn_rtc_capture(&value,&fraction);assert(!value&&!fraction);
    for(unsigned i=0;i<3;i++) {
        uint32_t expected=i?i:0x53435350u;saturn_noise_begin(i);
        for(unsigned n=0;n<100;n++) {
            assert(saturn_noise_capture()==expected&&saturn_noise_capture()==expected);
            expected=step(expected);assert(SaturnOwnedNoise()==expected);
        }
    }
    saturn_noise_release();assert(!saturn_noise_capture());
    /* Restore setters: capture -> perturb -> restore reproduces the exact
     * captured state; invalid values are rejected and preserve the live one. */
    saturn_rtc_begin(951868799);for(unsigned i=0;i<10;i++)saturn_rtc_frame(1);
    uint64_t rtc_value;uint32_t rtc_fraction;saturn_rtc_capture(&rtc_value,&rtc_fraction);
    saturn_rtc_frame(0);assert(saturn_rtc_restore(SATURN_RTC_MAX + 1u,0)==-1);
    assert(saturn_rtc_restore(rtc_value,60000u)==-1);saturn_rtc_capture(&value,&fraction);
    assert(value!=rtc_value||fraction!=rtc_fraction);
    assert(!saturn_rtc_restore(rtc_value,rtc_fraction));
    saturn_rtc_capture(&value,&fraction);assert(value==rtc_value&&fraction==rtc_fraction);
    saturn_ticks_bind(0,0);for(unsigned i=0;i<7;i++)saturn_ticks_frame(1);
    uint64_t tick_value;uint32_t tick_fields[3];saturn_ticks_capture(&tick_value,tick_fields);
    saturn_ticks_frame(0);assert(saturn_ticks_restore(tick_value,(uint32_t[]){3,0,0})==-1);
    assert(saturn_ticks_restore(tick_value,(uint32_t[]){0,1,0})==-1);
    assert(saturn_ticks_restore(tick_value,(uint32_t[]){0,0,1})==-1); /* no live binding */
    saturn_ticks_capture(&value,fields);assert(value!=tick_value||fields[0]!=tick_fields[0]);
    assert(!saturn_ticks_restore(tick_value,tick_fields));
    saturn_ticks_capture(&value,fields);
    assert(value==tick_value&&fields[0]==tick_fields[0]&&!fields[1]&&!fields[2]);
    fail=0;supplied=424242;calls=0;saturn_ticks_bind(&calls,clock_us);assert(!saturn_ticks_sample());
    saturn_ticks_capture(&tick_value,tick_fields);
    assert(!saturn_ticks_restore(tick_value,(uint32_t[]){0,1,1}));
    saturn_ticks_capture(&value,fields);
    assert(value==tick_value&&fields[0]==0&&fields[1]==1&&fields[2]==1&&calls==1);
    /* A latched fault survives restore; only release rebinds. */
    fail=1;assert(saturn_ticks_sample()==-1&&saturn_ticks_fault());fail=0;
    assert(!saturn_ticks_restore(tick_value,(uint32_t[]){0,1,1}));
    assert(saturn_ticks_fault()&&calls==2);
    saturn_ticks_release();
    /* The host can be far ahead of a restored guest or behind it.
     * A backward callback must still fault even when above guest time. */
    supplied=1000000;calls=0;saturn_ticks_bind(&calls,clock_us);
    assert(!saturn_ticks_sample() && SaturnOwnedTicks()==1000000);
    assert(!saturn_ticks_restore(100,(uint32_t[]){0,1,1}) && calls==1);
    supplied+=23;
    assert(!saturn_ticks_sample() && SaturnOwnedTicks()==123);
    assert(!saturn_ticks_sample() && SaturnOwnedTicks()==123);
    --supplied;
    assert(saturn_ticks_sample()==-1 && saturn_ticks_fault() && SaturnOwnedTicks()==123);
    saturn_ticks_release();
    supplied=0;calls=0;saturn_ticks_bind(&calls,clock_us);
    assert(!saturn_ticks_sample() && !saturn_ticks_restore(UINT64_MAX-8,(uint32_t[]){0,1,1}));
    supplied=10;
    assert(!saturn_ticks_sample() && SaturnOwnedTicks()==UINT64_MAX);
    supplied=11;
    assert(!saturn_ticks_sample() && SaturnOwnedTicks()==UINT64_MAX);
    saturn_ticks_release();saturn_rtc_release();
    saturn_noise_begin(7);uint32_t noise_state=saturn_noise_capture();SaturnOwnedNoise();
    assert(saturn_noise_restore(noise_state)==0&&saturn_noise_capture()==noise_state);
    assert(saturn_noise_restore(0)==-1&&saturn_noise_capture()==noise_state);
    saturn_noise_release();assert(!saturn_noise_capture());
    puts("Saturn read-only service capture: RTC fractions/saturation, virtual/external ticks, no callback sampling, exact non-consuming PRNG and release state passed");return 0;
}
