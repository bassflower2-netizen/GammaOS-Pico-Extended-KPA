/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ticks.h"
static void *context;
static int (*read_us)(void *,uint64_t *);
/* Only guest time travels in OTIM. The current binding's last raw
 * sample stays in this process, even across a rewind or fresh import. */
static uint64_t ticks,last_source;
static unsigned have_source;
static unsigned sampled,faulted,fraction;
void saturn_ticks_bind(void *ctx,int (*read)(void *,uint64_t *))
{context=ctx;read_us=read;ticks=last_source=0;have_source=sampled=faulted=fraction=0;}
int saturn_ticks_sample(void)
{
    if(faulted)return -1;
    if(read_us) {
        uint64_t next=0;
        if(read_us(context,&next) || (have_source && next<last_source)){faulted=1;return -1;}
        if(!have_source)ticks=next;
        else {
            uint64_t delta=next-last_source;
            ticks=delta>UINT64_MAX-ticks?UINT64_MAX:ticks+delta;
        }
        last_source=next;have_source=sampled=1;
    }
    return 0;
}
int saturn_ticks_fault(void) {return (int)faulted;}
uint64_t SaturnOwnedTicks(void) {return ticks;}
void saturn_ticks_frame(unsigned pal)
{
    if(read_us || faulted)return;
    /* Thirds of a microsecond retain exact NTSC 1001/60000-second frames. */
    unsigned units=(pal?60000u:50050u)+fraction;
    uint64_t delta=units/3u;fraction=units%3u;
    ticks=delta>UINT64_MAX-ticks?UINT64_MAX:ticks+delta;
}
void saturn_ticks_release(void)
{context=0;read_us=0;ticks=last_source=0;have_source=sampled=faulted=fraction=0;}

void saturn_ticks_capture(uint64_t *value,uint32_t fields[3])
{*value=ticks;fields[0]=fraction;fields[1]=sampled;fields[2]=read_us!=0;}
int saturn_ticks_restore_check(uint32_t fields[3])
{
    if(!fields)return -1;
    if(fields[0]>=3u || fields[1]>1u || fields[2]>1u)return -1;
    /* The virtual clock never samples; a sampled claim without an external
     * source is not producible by saturn_ticks_sample/saturn_ticks_frame. */
    if(fields[1] && !fields[2])return -1;
    /* Never rebind: the captured flag must describe the live binding, else
     * the restored value could be silently accepted after a host change. */
    if((read_us!=0)!=(fields[2]!=0))return -1;
    return 0;
}
int saturn_ticks_restore(uint64_t value,uint32_t fields[3])
{
    if(saturn_ticks_restore_check(fields)!=0)return -1;
    ticks=value;fraction=fields[0];sampled=fields[1];return 0;
}
