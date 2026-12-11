/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "errors.h"
#include "diagnostic.h"
#include "error.h"
#include "sh2core.h"
#include <stddef.h>
#include <stdint.h>
struct text {char bytes[SATURN_DIAGNOSTIC_TEXT+1u];size_t used;};
static void character(struct text *out,char c)
{if(out->used<SATURN_DIAGNOSTIC_TEXT)out->bytes[out->used++]=c;}
static void string(struct text *out,const char *s)
{
    if(!s)s="(none)";
    while(out->used<SATURN_DIAGNOSTIC_TEXT && *s)character(out,*s++);
}
static void number(struct text *out,uint64_t value,unsigned base,unsigned width,int zero,int negative,int upper)
{
    char digits[64];unsigned used=0;
    const char *alphabet=upper?"0123456789ABCDEF":"0123456789abcdef";
    do {digits[used++]=alphabet[value%base];value/=base;}while(value);
    unsigned length=used+(negative!=0);
    if(!zero)while(width>length){character(out,' ');--width;}
    if(negative)character(out,'-');
    if(zero)while(width>length){character(out,'0');--width;}
    while(used)character(out,digits[--used]);
}
static void publish(struct text *out)
{
    /* Keep a 256th content byte so the diagnostic queue can mark truncation. */
    out->bytes[out->used]=0;SaturnOwnedDiagnostic(out->bytes);
}
void SaturnOwnedError(int type,const void *extra)
{
    struct text out={.used=0};const char *prefix=0;
    switch(type) {
    case YAB_ERR_FILENOTFOUND:prefix="File not found: ";break;
    case YAB_ERR_FILEREAD:prefix="Error reading file: ";break;
    case YAB_ERR_FILEWRITE:prefix="Error writing file: ";break;
    case YAB_ERR_CANNOTINIT:prefix="Cannot initialize ";break;
    case YAB_ERR_SDL:prefix="SDL Error: ";break;
    case YAB_ERR_MEMORYALLOC:string(&out,"Error allocating memory\n");break;
    case YAB_ERR_SH2READ:string(&out,"SH2 read error\n");break;
    case YAB_ERR_SH2WRITE:string(&out,"SH2 write error\n");break;
    case YAB_ERR_OTHER:if(!extra)return;string(&out,extra);break;
    case YAB_ERR_SH2INVALIDOPCODE: {
        if(!extra || (extra!=MSH2 && extra!=SSH2)) {
            string(&out,"SH2 invalid opcode (missing context)\n");break;
        }
        SH2_struct *sh=(SH2_struct *)extra;sh2regs_struct regs;
        SH2GetRegisters(sh,&regs);
        string(&out,sh==SSH2?"Slave":"Master");string(&out," SH2 invalid opcode\nPC=");
        number(&out,regs.PC,16,8,1,0,1);string(&out," SR=");number(&out,regs.SR.all,16,8,1,0,1);character(&out,'\n');
        for(unsigned i=0;i<16;i++) {
            character(&out,'R');number(&out,i,10,0,0,0,0);character(&out,'=');
            number(&out,regs.R[i],16,8,1,0,1);character(&out,i==15?'\n':' ');
        }
        break;
    }
    default:string(&out,"Unknown error occurred\n");break;
    }
    if(prefix){string(&out,prefix);string(&out,extra);character(&out,'\n');}
    publish(&out);
}
void SaturnOwnedErrorV(const char *format,va_list args)
{
    struct text out={.used=0};
    if(!format){SaturnOwnedDiagnostic("Missing Saturn diagnostic format");return;}
    size_t bound=0;while(bound<SATURN_DIAGNOSTIC_TEXT && format[bound])++bound;
    if(bound==SATURN_DIAGNOSTIC_TEXT){SaturnOwnedDiagnostic("Saturn diagnostic format too long");return;}
    while(*format && out.used<SATURN_DIAGNOSTIC_TEXT) {
        if(*format!='%'){character(&out,*format++);continue;}
        ++format;if(*format=='%'){character(&out,*format++);continue;}
        int zero=*format=='0';if(zero)++format;
        unsigned width=0;
        while(*format>='0'&&*format<='9') {
            width=width*10u+(unsigned)(*format++-'0');if(width>32)goto unsupported;
        }
        unsigned length=0;
        if(*format=='l'){length=1;++format;if(*format=='l'){length=2;++format;}}
        else if(*format=='z'){length=3;++format;}
        char spec=*format;if(!spec)goto unsupported;++format;
        if(spec=='s'&&!length&&!width&&!zero){string(&out,va_arg(args,const char *));continue;}
        if(spec=='c'&&!length&&!width&&!zero){character(&out,(char)va_arg(args,int));continue;}
        if(spec=='d'||spec=='i') {
            int64_t value=length==0?va_arg(args,int):length==1?va_arg(args,long):length==2?va_arg(args,long long):va_arg(args,ptrdiff_t);
            number(&out,value<0?UINT64_C(0)-(uint64_t)value:(uint64_t)value,10,width,zero,value<0,0);continue;
        }
        if(spec=='u'||spec=='x'||spec=='X') {
            uint64_t value=length==0?va_arg(args,unsigned):length==1?va_arg(args,unsigned long):length==2?va_arg(args,unsigned long long):va_arg(args,size_t);
            number(&out,value,spec=='u'?10:16,width,zero,0,spec=='X');continue;
        }
        goto unsupported;
    }
    publish(&out);return;
unsupported:
    SaturnOwnedDiagnostic("Unsupported Saturn diagnostic format");
}
