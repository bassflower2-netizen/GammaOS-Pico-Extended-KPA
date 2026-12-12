/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "runtime.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
static int sign(int value) {return (value>0)-(value<0);}
static void fill(unsigned char *p,size_t n)
{for(size_t i=0;i<n;i++)p[i]=(unsigned char)(i*97u+13u);}
int main(int argc,char **argv)
{
    unsigned char actual[192],expected[192],source[192];fill(source,sizeof source);
    if(argc==2) {
        if(!strcmp(argv[1],"copy-overflow"))__wrap___memcpy_chk(actual,source,5,4);
        else if(!strcmp(argv[1],"string-overflow"))__wrap___strcpy_chk((char *)actual,"four",4);
        else if(!strcmp(argv[1],"string-zero"))__wrap___strcpy_chk((char *)actual,(const char *)(uintptr_t)1,0);
        else return 2;
        return 3; /* every overflow mode must trap instead of returning */
    }
    for(size_t offset=0;offset<16;offset++)for(size_t n=0;n<=128;n++) {
        memset(actual,0xa5,sizeof actual);memset(expected,0xa5,sizeof expected);
        assert(__wrap_memcpy(actual+offset,source+15-offset,n)==actual+offset);
        memcpy(expected+offset,source+15-offset,n);assert(!memcmp(actual,expected,sizeof actual));
        for(int value=-1;value<257;value+=43) {
            memset(actual,0xa5,sizeof actual);memset(expected,0xa5,sizeof expected);
            assert(__wrap_memset(actual+offset,value,n)==actual+offset);
            memset(expected+offset,value,n);assert(!memcmp(actual,expected,sizeof actual));
        }
        assert(!__wrap_memcmp(source+offset,source+offset,n));
        fill(actual,sizeof actual);fill(expected,sizeof expected);
        if(n)actual[offset+n-1]^=0x80;
        assert(sign(__wrap_memcmp(actual+offset,expected+offset,n))==sign(memcmp(actual+offset,expected+offset,n)));
    }
    for(size_t from=0;from<16;from++)for(size_t to=0;to<16;to++)for(size_t n=0;n<=128;n++) {
        fill(actual,sizeof actual);fill(expected,sizeof expected);
        assert(__wrap_memmove(actual+to,actual+from,n)==actual+to);
        memmove(expected+to,expected+from,n);assert(!memcmp(actual,expected,sizeof actual));
    }
    for(size_t len=0;len<=64;len++)for(size_t offset=0;offset<8;offset++) {
        for(size_t i=0;i<len;i++)source[i]=(unsigned char)(128u+i);
        source[len]=0;assert(__wrap_strlen((char *)source)==len);
        memset(actual,0xa5,sizeof actual);memset(expected,0xa5,sizeof expected);
        assert(__wrap_strcpy((char *)actual+offset,(char *)source)==(char *)actual+offset);
        strcpy((char *)expected+offset,(char *)source);assert(!memcmp(actual,expected,sizeof actual));
        assert(!__wrap_strcmp((char *)actual+offset,(char *)source));
        for(size_t n=0;n<=80;n++) {
            memset(actual,0xa5,sizeof actual);memset(expected,0xa5,sizeof expected);
            assert(__wrap_strncpy((char *)actual+offset,(char *)source,n)==(char *)actual+offset);
            strncpy((char *)expected+offset,(char *)source,n);assert(!memcmp(actual,expected,sizeof actual));
        }
        source[len]=1;source[len+1]=0;
        assert(sign(__wrap_strcmp((char *)actual+offset,(char *)source))==sign(strcmp((char *)actual+offset,(char *)source)));
    }
    char text[8];assert(__wrap___strcpy_chk(text,"1234567",sizeof text)==text&&!strcmp(text,"1234567"));
    assert(__wrap___memcpy_chk(text,"abcdefg",8,sizeof text)==text&&!strcmp(text,"abcdefg"));
    puts("Saturn owned memory/string runtime matches libc: alignments, lengths, overlap directions, unsigned ordering, NUL/padding, guards and valid fortified capacities");
    return 0;
}
