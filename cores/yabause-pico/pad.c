/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "pad.h"
#include "peripheral.h"
#include <string.h>
static void *context;
static int (*read_input)(void *,uint16_t [2]);
static unsigned connected,faulted;
/* Saturn digital-pad wire order differs from the public pressed-bit order.
 * Second-byte bits 0..2 are reserved and always remain high. */
static const unsigned char k_positions[]={4,5,6,7,3,2,0,1,14,13,12,11,15};
uint16_t saturn_pad_wire_decode(uint16_t wire)
{
    uint16_t pressed=0;
    for(unsigned i=0;i<13u;i++)if(!(wire&(1u<<k_positions[i])))pressed|=(uint16_t)(1u<<i);
    return pressed;
}
static void publish(PortData_struct *port,unsigned plugged,uint16_t pressed)
{
    uint16_t wire=0xffffu;
    for(unsigned i=0;i<13u;i++)if(pressed&(1u<<i))wire&=(uint16_t)~(1u<<k_positions[i]);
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
int saturn_pad_connected(unsigned port)
{
    if(port>1u)return -1;
    return (int)((connected&(1u<<port))!=0u);
}
/* Decode one published record, enforcing every invariant publish() creates.
 * Returns 0 with *plugged and *pressed set; -1 on any violation. */
static int capture_record(const PortData_struct *port,int *plugged,uint16_t *pressed)
{
    if(!port||!plugged||!pressed||port->offset!=0u)return -1;
    if(port->data[0]==0xf0u) {
        unsigned i;
        if(port->size!=1u)return -1;
        for(i=1u;i<sizeof(port->data);i++)if(port->data[i]!=0)return -1;
        *plugged=0;*pressed=0;return 0;
    }
    if(port->data[0]==0xf1u) {
        uint16_t wire;
        if(port->size!=4u||port->data[1]!=0x02u)return -1;
        wire=(uint16_t)(port->data[2]|((unsigned)port->data[3]<<8));
        /* Bits 8..10 are reserved and never mapped by k_positions. */
        if((wire&0x0700u)!=0x0700u)return -1;
        *plugged=1;*pressed=saturn_pad_wire_decode(wire);return 0;
    }
    return -1;
}
int saturn_pad_restore_pressed(unsigned port,uint16_t pressed)
{
    PortData_struct *rec;
    if(port>1u||faulted||!(connected&(1u<<port))||(pressed&SATURN_PAD_ALL)!=pressed)return -1;
    rec=port==0u?&PORTDATA1:&PORTDATA2;
    publish(rec,1,pressed);return 0;
}
int saturn_pad_capture(uint16_t pressed[2],unsigned *connected_mask)
{
    int p0,p1;
    if(!pressed||!connected_mask)return -1;
    if(capture_record(&PORTDATA1,&p0,&pressed[0])<0||capture_record(&PORTDATA2,&p1,&pressed[1])<0)return -1;
    /* The published records must agree with the live plug configuration. */
    if((unsigned)p0!=(connected&1u)||(unsigned)p1!=((connected>>1)&1u))return -1;
    *connected_mask=(unsigned)(p0|(p1<<1));return 0;
}
void saturn_pad_release(void)
{deinit();context=0;read_input=0;connected=faulted=0;}
