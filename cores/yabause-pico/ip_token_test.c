/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ip_token.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void)
{
    unsigned char storage[34],source[32];
    const char spaces[]=" \t\r\n\v\f";
    for(size_t capacity=1;capacity<=32;capacity++)for(size_t span=0;span<=32;span++) {
        memset(storage,0xa5,sizeof storage);memset(source,'A',sizeof source);
        SaturnOwnedIPToken((char *)storage+1,capacity,(char *)source,span);
        size_t used=span<capacity-1?span:capacity-1;
        for(size_t i=0;i<used;i++)assert(storage[1+i]=='A');
        for(size_t i=used;i<capacity;i++)assert(storage[1+i]==0);
        assert(storage[0]==0xa5);
        for(size_t i=capacity+1;i<sizeof storage;i++)assert(storage[i]==0xa5);
        memset(storage,0xa5,sizeof storage);memset(source,'Z',sizeof source);
        for(size_t i=0;i<span;i++)source[i]=(unsigned char)spaces[i%6];
        SaturnOwnedIPToken((char *)storage+1,capacity,(char *)source,span);
        for(size_t i=0;i<capacity;i++)assert(storage[1+i]==0);
        assert(storage[0]==0xa5&&storage[capacity+1]==0xa5);
    }
    char out[12];SaturnOwnedIPToken(out,sizeof out,"\t ABC DEF",9);assert(!strcmp(out,"ABC")&&out[11]==0);
    char high[]={(char)0x80,(char)0xff,0,'Z'};
    SaturnOwnedIPToken(out,sizeof out,high,sizeof high);assert((unsigned char)out[0]==0x80&&(unsigned char)out[1]==0xff&&out[2]==0);
    memset(out,'x',sizeof out);SaturnOwnedIPToken(out,sizeof out,NULL,32);
    for(unsigned i=0;i<sizeof out;i++)assert(!out[i]);
    memset(out,'x',sizeof out);SaturnOwnedIPToken(out,0,(const char *)1,32);assert(out[0]=='x');
    SaturnOwnedIPToken(NULL,12,(const char *)1,32);
    SaturnOwnedIPToken(out,sizeof out,(const char *)1,0);assert(!out[0]);
    puts("Saturn owned IP token source/destination boundaries, all ASCII whitespace, empty windows, no terminator, clipping, zero fill, high bytes and invalid empty arguments passed");
    return 0;
}
