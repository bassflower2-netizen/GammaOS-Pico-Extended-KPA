/* SPDX-License-Identifier: GPL-2.0-or-later; actual exported service chunks. */
#ifndef SATURN_SERVICE_CAPTURE_TEST_H
#define SATURN_SERVICE_CAPTURE_TEST_H
#include "cart_capture_test.h"
static uint64_t capture_wide(const uint8_t *p) {uint64_t n;memcpy(&n,p,8);return n;}
static const uint8_t *service_chunk(const uint8_t *p,size_t bytes,const char *id,unsigned expected)
{
    const uint8_t *found=0;size_t cursor=16;
    while(cursor<bytes) {
        assert(bytes-cursor>=12);uint32_t n=capture_word(p+cursor+8);assert(n<=bytes-cursor-12);
        if(!memcmp(p+cursor,id,4)){assert(!found&&capture_word(p+cursor+4)==1&&n==expected);found=p+cursor+12;}
        cursor+=12u+n;
    }
    assert(found&&cursor==bytes);return found;
}
static void service_capture(const uint8_t *p,size_t bytes,uint64_t rtc,uint32_t fraction,
                            uint64_t ticks,uint32_t tick_fraction,unsigned external,unsigned ports,unsigned native_pads)
{
    assert(!memcmp(p,"SATCAP04",8)&&capture_word(p+8)==4);
    const uint8_t *d=service_chunk(p,bytes,"ORTC",12);assert(capture_wide(d)==rtc&&capture_word(d+8)==fraction);
    d=service_chunk(p,bytes,"OTIM",20);assert(capture_wide(d)==ticks&&capture_word(d+8)==tick_fraction);
    assert(capture_word(d+12)==external&&capture_word(d+16)==external);
    d=service_chunk(p,bytes,"ONOI",4);assert(capture_word(d));
    d=service_chunk(p,bytes,"OPAD",532);assert(capture_word(d)==ports);
    for(unsigned port=0;port<2;port++) {
        const uint8_t *wire=d+4+port*264;unsigned active=(ports>>port)&1u;
        assert(!capture_word(wire)&&capture_word(wire+4)==(active?4u:1u));wire+=8;
        assert(wire[0]==(active?0xf1:0xf0));
        if(active) {
            assert(wire[1]==2);
            unsigned expected=native_pads?(port?0x7fff:0xffef):(port?0xffed:0xfff3);
            assert(wire[2]==(expected&255u)&&wire[3]==(expected>>8));
        }
        for(unsigned i=active?4:1;i<256;i++)assert(!wire[i]);
    }
}
#endif
