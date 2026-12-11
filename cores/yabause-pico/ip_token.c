/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ip_token.h"
#include <string.h>
static int whitespace(unsigned char c)
{return c==' ' || c=='\t' || c=='\r' || c=='\n' || c=='\v' || c=='\f';}
void SaturnOwnedIPToken(char *out,size_t capacity,const char *source,size_t bytes)
{
    size_t at=0,used=0;
    if(!out || !capacity)return;
    memset(out,0,capacity);
    if(!source)return;
    while(at<bytes && whitespace((unsigned char)source[at]))++at;
    while(at<bytes && used<capacity-1u) {
        unsigned char c=(unsigned char)source[at];
        if(!c || whitespace(c))break;
        out[used++]=(char)c;++at;
    }
}
