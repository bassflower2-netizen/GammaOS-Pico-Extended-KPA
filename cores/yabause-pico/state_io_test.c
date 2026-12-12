/* SPDX-License-Identifier: GPL-2.0-or-later; no game/BIOS data. */
#include "state_io.h"
#include "memory.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
int main(void)
{
    unsigned char guard[66],out[32];void *stream=guard+1;int version=0,length=0;
    memset(guard,0xa5,sizeof guard);memset(out,0xcc,sizeof out);
    assert(saturn_state_end()==-1&&saturn_state_begin(0,0,0)==-1);
    assert(saturn_state_begin(SATURN_STATE_WRITE,0,64)==-1);
    assert(saturn_state_begin(SATURN_STATE_WRITE,(void *)(UINTPTR_MAX-3),8)==-1);
    assert(saturn_state_begin(SATURN_STATE_WRITE,stream,SATURN_STATE_MAX+1u)==-1);
    assert(!saturn_state_begin(SATURN_STATE_COUNT,0,0));
    assert(saturn_state_begin(SATURN_STATE_COUNT,0,0)==-2);
    int offset=MemStateWriteHeader(0,"TEST",7);assert(offset==12);
    MemStateWrite(out,1,20,0);assert(MemStateFinishHeader(0,offset)==32&&saturn_state_end()==32);
    assert(!saturn_state_begin(SATURN_STATE_WRITE,stream,64));
    offset=MemStateWriteHeader(&stream,"TEST",7);MemStateWrite(out,1,20,&stream);
    assert(MemStateFinishHeader(&stream,offset)==32&&saturn_state_end()==32);
    assert(guard[0]==0xa5&&guard[65]==0xa5);
    assert(!saturn_state_begin(SATURN_STATE_READ,stream,32));
    assert(!MemStateCheckRetrieveHeader(stream,"TEST",&version,&length)&&version==7&&length==20);
    memset(out,0,sizeof out);MemStateRead(out,1,20,stream);assert(out[0]==0xcc&&out[19]==0xcc);
    assert(saturn_state_end()==32);
    for(unsigned mode=SATURN_STATE_COUNT;mode<=SATURN_STATE_READ;mode++) {
        assert(!saturn_state_begin(mode,mode==SATURN_STATE_COUNT?0:stream,mode==SATURN_STATE_COUNT?0:32));
        if(mode==SATURN_STATE_READ)MemStateRead(out,SIZE_MAX,2,stream);
        else MemStateWrite(out,SIZE_MAX,2,mode==SATURN_STATE_COUNT?0:&stream);
        assert(saturn_state_fault()&&MemStateGetOffset()==-1);
        MemStateSetOffset(0);assert(saturn_state_end()==-1);
    }
    assert(!saturn_state_begin(SATURN_STATE_WRITE,stream,32));
    MemStateWrite(out,1,33,&stream);assert(saturn_state_end()==-1);
    assert(!saturn_state_begin(SATURN_STATE_WRITE,stream,32));
    MemStateWriteOffset(out,1,1,&stream,-1);assert(saturn_state_end()==-1);
    assert(!saturn_state_begin(SATURN_STATE_WRITE,stream,32));
    MemStateWriteOffset(out,1,1,&stream,1);assert(saturn_state_end()==-1);
    assert(!saturn_state_begin(SATURN_STATE_WRITE,stream,32));
    MemStateWrite(stream,1,1,&stream);assert(saturn_state_end()==-1); /* overlapping copy */
    assert(!saturn_state_begin(SATURN_STATE_READ,stream,32));
    MemStateSetOffset(31);unsigned char byte=0x5a;
    MemStateRead(&byte,2,1,stream);assert(byte==0x5a);
    MemStateRead(&byte,1,1,stream);assert(byte==0x5a&&saturn_state_end()==-1);
    assert(!saturn_state_begin(SATURN_STATE_READ,stream,11));
    version=length=99;assert(MemStateCheckRetrieveHeader(stream,"TEST",&version,&length)==-2);
    assert(version==99&&length==99&&saturn_state_end()==-1);
    assert(!saturn_state_begin(SATURN_STATE_READ,stream,31));
    assert(MemStateCheckRetrieveHeader(stream,"TEST",&version,&length)==-2&&saturn_state_end()==-1);
    assert(!saturn_state_begin(SATURN_STATE_COUNT,0,0));
    MemStateWrite(out,1,SATURN_STATE_MAX,0);MemStateWrite(out,1,1,0);assert(saturn_state_end()==-1);
    puts("Saturn bounded MemState count/write/read, headers, overflow, short buffers, aliases, fault latch and retired borrow passed");
    return 0;
}
