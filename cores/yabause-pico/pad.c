/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "pad.h"
#include "peripheral.h"
#include <string.h>
static void *context;
static int (*read_input)(void *,uint16_t [2]);
static unsigned connected,faulted;
static void publish(PortData_struct *port,unsigned plugged,uint16_t pressed)
{
    /* Saturn digital-pad wire order differs from the public pressed-bit order.
     * Second-byte bits 0..2 are reserved and always remain high. */
    static const unsigned char positions[]={4,5,6,7,3,2,0,1,14,13,12,11,15};
    uint16_t wire=0xffffu;
    for(unsigned i=0;i<13;i++)if(pressed&(1u<<i))wire&=(uint16_t)~(1u<<positions[i]);
    memset(port,0,sizeof(*port));port->data[0]=plugged?0xf1:0xf0;port->size=plugged?4:1;
    if(plugged){port->data[1]=0x02;port->data[2]=(unsigned char)wire;port->data[3]=(unsigned char)(wire>>8);}
}
static int init(void)
{publish(&PORTDATA1,connected&1u,0);publish(&PORTDATA2,connected&2u,0);return 0;}
static void deinit(void)
{publish(&PORTDATA1,0,0);publish(&PORTDATA2,0,0);}
static int events(void) {return -1;} /* Engine samples at its own guarded entry. */
static uint32_t scan(uint32_t flags) {(void)flags;return 0;}
static void flush(void) {}
static void keyname(uint32_t key,char *name,int size)
{(void)key;if(name&&size>0)name[0]=0;}
PerInterface_struct SaturnOwnedPad={SATURN_PERCORE_OWNED,"GammaOS owned digital pads",init,deinit,events,scan,0,flush,keyname};
void saturn_pad_bind(void *ctx,int (*read)(void *,uint16_t [2]),unsigned ports)
{context=ctx;read_input=read;connected=ports;faulted=0;}
int saturn_pad_sample(void)
{
    if(faulted)return -1;
    uint16_t next[2]={0,0};
    if((read_input && read_input(context,next)) || (next[0]&~SATURN_PAD_ALL) ||
       (next[1]&~SATURN_PAD_ALL) || (!(connected&1u)&&next[0]) || (!(connected&2u)&&next[1])) {
        faulted=1;return -1;
    }
    publish(&PORTDATA1,connected&1u,next[0]);publish(&PORTDATA2,connected&2u,next[1]);return 0;
}
int saturn_pad_fault(void) {return (int)faulted;}
void saturn_pad_release(void)
{deinit();context=0;read_input=0;connected=faulted=0;}
