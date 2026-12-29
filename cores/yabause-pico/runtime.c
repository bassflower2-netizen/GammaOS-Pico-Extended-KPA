/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "runtime.h"
#include <stdint.h>
#include <limits.h>
/* GNU C alias words are used only when both addresses are naturally aligned.
 * Other alignment combinations stay byte based; no overread past count. */
typedef uint32_t alias_word __attribute__((__may_alias__));
void *__wrap_memcpy(void *out,const void *input,size_t count)
{
    unsigned char *d=out;const unsigned char *s=input;
    if((((uintptr_t)d^(uintptr_t)s)&3u)==0) {
        while(count&&((uintptr_t)d&3u)){*d++=*s++;--count;}
        while(count>=16) {
            ((alias_word *)d)[0]=((const alias_word *)s)[0];
            ((alias_word *)d)[1]=((const alias_word *)s)[1];
            ((alias_word *)d)[2]=((const alias_word *)s)[2];
            ((alias_word *)d)[3]=((const alias_word *)s)[3];
            d+=16;s+=16;count-=16;
        }
        while(count>=4){*(alias_word *)d=*(const alias_word *)s;d+=4;s+=4;count-=4;}
    }
    while(count){*d++=*s++;--count;}return out;
}
void *__wrap_memmove(void *out,const void *input,size_t count)
{
    unsigned char *d=out;const unsigned char *s=input;
    if((uintptr_t)d>(uintptr_t)s && (uintptr_t)d-(uintptr_t)s<count) {
        d+=count;s+=count;
        if((((uintptr_t)d^(uintptr_t)s)&3u)==0) {
            while(count&&((uintptr_t)d&3u)){*--d=*--s;--count;}
            while(count>=4){d-=4;s-=4;*(alias_word *)d=*(const alias_word *)s;count-=4;}
        }
        while(count){*--d=*--s;--count;}return out;
    }
    return __wrap_memcpy(out,input,count);
}
void *__wrap_memset(void *out,int value,size_t count)
{
    unsigned char *d=out;unsigned char byte=(unsigned char)value;
    while(count&&((uintptr_t)d&3u)){*d++=byte;--count;}
    uint32_t word=(uint32_t)byte*UINT32_C(0x01010101);
    while(count>=16) {
        ((alias_word *)d)[0]=word;((alias_word *)d)[1]=word;
        ((alias_word *)d)[2]=word;((alias_word *)d)[3]=word;d+=16;count-=16;
    }
    while(count>=4){*(alias_word *)d=word;d+=4;count-=4;}
    while(count){*d++=byte;--count;}return out;
}
int __wrap_memcmp(const void *left,const void *right,size_t count)
{
    const unsigned char *a=left,*b=right;
    if((((uintptr_t)a|(uintptr_t)b)&3u)==0)
        while(count>=4&&*(const alias_word *)a==*(const alias_word *)b){a+=4;b+=4;count-=4;}
    while(count){if(*a!=*b)return (int)*a-(int)*b;++a;++b;--count;}return 0;
}
size_t __wrap_strlen(const char *text)
{size_t count=0;while(text[count])++count;return count;}
int __wrap_strcmp(const char *left,const char *right)
{
    const unsigned char *a=(const unsigned char *)left,*b=(const unsigned char *)right;
    while(*a&&*a==*b){++a;++b;}return (int)*a-(int)*b;
}
char *__wrap_strcpy(char *out,const char *input)
{char *start=out;do {*out++=*input;}while(*input++);return start;}
char *__wrap_strncpy(char *out,const char *input,size_t count)
{
    char *start=out;
    while(count&&*input){*out++=*input++;--count;}
    while(count){*out++=0;--count;}return start;
}
void *__wrap___memcpy_chk(void *out,const void *input,size_t count,size_t capacity)
{if(count>capacity)__builtin_trap();return __wrap_memcpy(out,input,count);}
char *__wrap___strcpy_chk(char *out,const char *input,size_t capacity)
{
    size_t count=0;while(count<capacity&&input[count])++count;
    if(count==capacity)__builtin_trap();
    return __wrap_memcpy(out,input,count+1u);
}

void *__wrap___memset_chk(void *out,int value,size_t count,size_t capacity)
{if(count>capacity)__builtin_trap();return __wrap_memset(out,value,count);}
void *__wrap___memmove_chk(void *out,const void *input,size_t count,size_t capacity)
{if(count>capacity)__builtin_trap();return __wrap_memmove(out,input,count);}
char *__wrap___strcat_chk(char *out,const char *input,size_t capacity)
{size_t used=__wrap_strlen(out),count=0;while(input[count])++count;
 if(used+count+1u>capacity)__builtin_trap();
 return __wrap_strcpy(out+used,input);}
char *__wrap___strncpy_chk(char *out,const char *input,size_t count,size_t capacity)
{if(count>capacity)__builtin_trap();return __wrap_strncpy(out,input,count);}
char *__wrap___strncat_chk(char *out,const char *input,size_t count,size_t capacity)
{size_t used=__wrap_strlen(out),copied=0;
 while(copied<count&&input[copied])++copied;
 if(used+copied+1u>capacity)__builtin_trap();
 __wrap_memcpy(out+used,input,copied);out[used+copied]=0;return out;}
char *__wrap_strcat(char *out,const char *input)
{__wrap_strcpy(out+__wrap_strlen(out),input);return out;}
int __wrap_abs(int value)
{if(value==INT_MIN)__builtin_trap();return value<0?-value:value;}
