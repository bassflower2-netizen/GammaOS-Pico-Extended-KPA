/* SPDX-License-Identifier: GPL-2.0-or-later; original SH-2/capture fixtures. */
#ifndef SATURN_CART_CAPTURE_TEST_H
#define SATURN_CART_CAPTURE_TEST_H
#include <assert.h>
#include <stdint.h>
#include <string.h>
/* Prepend real guest byte writes at both 1-MiB banks and the final 4-MiB
 * address. Body PC-relative literals retain alignment after the 24-byte prefix. */
static size_t cart_program(uint8_t *out,const uint8_t *body,size_t bytes)
{
    static const uint32_t addresses[]={0x22400000u,0x22600000u,0x2267ffffu,0x227fffffu};
    static const uint8_t values[]={0x35,0x6a,0x4c,0xd3};
    assert(!(bytes&3u)&&bytes<=256);
    memcpy(out+24,body,bytes);
    for(unsigned i=0;i<4;i++) {
        size_t at=i*6u,literal=24+bytes+i*4u,pc=(at+4u)&~3u;
        assert(literal>=pc&&(literal-pc)/4u<=255);
        out[at]=0xd3;out[at+1]=(uint8_t)((literal-pc)/4u);
        out[at+2]=0xe0;out[at+3]=values[i];out[at+4]=0x23;out[at+5]=0;
        for(unsigned j=0;j<4;j++)out[literal+j]=(uint8_t)(addresses[i]>>(24u-j*8u));
    }
    return bytes+40;
}
static uint32_t capture_word(const uint8_t *p) {uint32_t n;memcpy(&n,p,4);return n;}
/* Check every exported RAM byte, not just the tag/first address. Raw native
 * memory is capture-only; this is not a loader or a portable save format. */
static void cart_capture(const uint8_t *p,size_t bytes,unsigned mib)
{
    assert(bytes>=16&&!memcmp(p,"SATCAP02",8)&&capture_word(p+8)==2);
    assert(capture_word(p+12)==sizeof(void *)*8u&&(mib==0||mib==1||mib==4));
    size_t cursor=16;unsigned found=0;
    while(cursor<bytes) {
        assert(bytes-cursor>=12);uint32_t length=capture_word(p+cursor+8);
        assert(length<=bytes-cursor-12);
        if(!memcmp(p+cursor,"CRAM",4)) {
            assert(!found++&&capture_word(p+cursor+4)==1&&length==8u+mib*1024u*1024u);
            const uint8_t *ram=p+cursor+12;
            assert(capture_word(ram)==mib&&capture_word(ram+4)==mib*1024u*1024u);
            ram+=8;
            for(uint32_t i=0;i<mib*1024u*1024u;i++) {
                unsigned expected=0;
                if(!i)expected=0x35;
                if(i==(mib==1?0x80000u:0x200000u))expected=0x6a;
                if(i==(mib==1?0xfffffu:0x27ffffu))expected=0x4c;
                if(mib==4&&i==0x3fffffu)expected=0xd3;
                assert(ram[i]==expected);
            }
        }
        cursor+=12u+length;
    }
    assert(cursor==bytes&&found==1);
}
#endif
