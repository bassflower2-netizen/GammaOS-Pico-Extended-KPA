/* SPDX-License-Identifier: GPL-2.0-or-later; bounded pinned MemState provider. */
#include "state_io.h"
#include <stdint.h>
#include <string.h>
static struct {unsigned mode,fault;unsigned char *base;size_t cap,pos,used;} state;
static int span(const void *p,size_t n)
{return p&&n<=((uintptr_t)-1)-(uintptr_t)p;}
static int alias(const void *p,size_t n,const void *q,size_t m)
{uintptr_t a=(uintptr_t)p,b=(uintptr_t)q;return n&&m&&a<b+m&&b<a+n;}
int saturn_state_begin(unsigned mode,void *base,size_t cap)
{
    if(state.mode)return -2;
    if(mode<SATURN_STATE_COUNT||mode>SATURN_STATE_READ||
       (mode==SATURN_STATE_COUNT?(base||cap):(!cap||cap>SATURN_STATE_MAX||!span(base,cap)||alias(base,cap,&state,sizeof state))))return -1;
    state.mode=mode;state.base=base;state.cap=mode==SATURN_STATE_COUNT?SATURN_STATE_MAX:cap;
    state.pos=0;state.used=mode==SATURN_STATE_READ?cap:0;state.fault=0;return 0;
}
int saturn_state_fault(void) {return !state.mode||state.fault;}
int saturn_state_end(void)
{
    int rc=saturn_state_fault()?-1:(int)state.pos;
    memset(&state,0,sizeof state);return rc;
}
static int bytes(size_t width,size_t count,size_t *n)
{
    if(saturn_state_fault())return -1;
    if(width&&count>((size_t)-1)/width){state.fault=1;return -1;}
    *n=width*count;return 0;
}
static int range(const void *p,size_t n,size_t at)
{
    if((n&&(!span(p,n)||alias(p,n,&state,sizeof state)||alias(p,n,state.base,state.mode==SATURN_STATE_COUNT?0:state.cap)))||at>state.cap||n>state.cap-at){state.fault=1;return -1;}
    return 0;
}
void MemStateWrite(void *p,size_t width,size_t count,void **stream)
{
    size_t n;if(bytes(width,count,&n))return;
    if(state.mode==SATURN_STATE_READ||(state.mode==SATURN_STATE_COUNT?stream!=0:(!stream||*stream!=state.base))||range(p,n,state.pos)){state.fault=1;return;}
    if(state.mode==SATURN_STATE_WRITE&&n)memcpy(state.base+state.pos,p,n);
    state.pos+=n;if(state.pos>state.used)state.used=state.pos;
}
void MemStateWriteOffset(void *p,size_t width,size_t count,void **stream,int offset)
{
    size_t n;if(bytes(width,count,&n))return;
    if(state.mode==SATURN_STATE_READ||offset<0||(size_t)offset>state.used||n>state.used-(size_t)offset||
       (state.mode==SATURN_STATE_COUNT?stream!=0:(!stream||*stream!=state.base))||range(p,n,(size_t)offset)){state.fault=1;return;}
    if(state.mode==SATURN_STATE_WRITE&&n)memcpy(state.base+(unsigned)offset,p,n);
}
int MemStateWriteHeader(void **stream,const char *name,int version)
{
    MemStateWrite((void *)name,1,4,stream);MemStateWrite(&version,4,1,stream);MemStateWrite(&version,4,1,stream);
    return saturn_state_fault()?-1:(int)state.pos;
}
int MemStateFinishHeader(void **stream,int offset)
{
    if(saturn_state_fault()||offset<12||(size_t)offset>state.pos){state.fault=1;return -1;}
    int size=(int)state.pos-offset;MemStateWriteOffset(&size,4,1,stream,offset-4);return saturn_state_fault()?-1:size+12;
}
void MemStateReadOffset(void *p,size_t width,size_t count,const void *stream,int offset)
{
    size_t n;if(bytes(width,count,&n))return;
    if(state.mode!=SATURN_STATE_READ||stream!=state.base||offset<0||range(p,n,(size_t)offset)){state.fault=1;return;}
    if(n)memcpy(p,state.base+(unsigned)offset,n);
}
void MemStateRead(void *p,size_t width,size_t count,const void *stream)
{
    size_t n;if(bytes(width,count,&n))return;
    MemStateReadOffset(p,width,count,stream,(int)state.pos);if(!saturn_state_fault())state.pos+=n;
}
int MemStateCheckRetrieveHeader(const void *stream,const char *name,int *version,int *size)
{
    char id[4];int v=0,n=0;MemStateRead(id,1,4,stream);MemStateRead(&v,4,1,stream);MemStateRead(&n,4,1,stream);
    if(saturn_state_fault()||!name||!version||!size||memcmp(name,id,4)||n<0||(size_t)n>state.cap-state.pos){state.fault=1;return -2;}
    *version=v;*size=n;return 0;
}
void MemStateSetOffset(int offset)
{
    if(saturn_state_fault()||offset<0||(size_t)offset>state.used){state.fault=1;return;}
    state.pos=(unsigned)offset;
}
int MemStateGetOffset(void) {return saturn_state_fault()?-1:(int)state.pos;}
