/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "rtc.h"
#include <string.h>
static uint64_t seconds;
static unsigned fraction;
static unsigned leap(unsigned year)
{return !(year%4u) && ((year%100u) || !(year%400u));}
static unsigned char bcd(unsigned n)
{return (unsigned char)((n/10u)*16u+n%10u);}
int saturn_rtc_encode(uint64_t value,unsigned char out[7])
{
    if(value>SATURN_RTC_MAX || !out)return -1;
    uint64_t days=value/86400u;
    unsigned weekday=(unsigned)((days+4u)%7u),year=1970,month=0;
    unsigned day_seconds=(unsigned)(value%86400u);
    while(days>=365u+leap(year)){days-=365u+leap(year);++year;}
    static const unsigned char lengths[]={31,28,31,30,31,30,31,31,30,31,30,31};
    for(;;) {
        unsigned length=lengths[month]+(month==1u?leap(year):0u);
        if(days<length)break;
        days-=length;++month;
    }
    unsigned char next[7]={bcd(year/100u),bcd(year%100u),
        (unsigned char)((weekday<<4)|(month+1u)),bcd((unsigned)days+1u),
        bcd(day_seconds/3600u),bcd((day_seconds/60u)%60u),bcd(day_seconds%60u)};
    memcpy(out,next,sizeof next);return 0;
}
void saturn_rtc_begin(uint64_t value) {seconds=value;fraction=0;}
void saturn_rtc_frame(unsigned pal)
{
    /* Common 1/60000-second units retain the fraction across format changes.
     * PAL=50 Hz; NTSC=60000/1001 Hz. Saturate at the last encodable second. */
    fraction+=pal?1200u:1001u;
    if(fraction>=60000u){fraction-=60000u;if(seconds<SATURN_RTC_MAX)++seconds;}
}
void saturn_rtc_release(void) {seconds=0;fraction=0;}
void SaturnOwnedRtc(unsigned char *out) {(void)saturn_rtc_encode(seconds,out);}

void saturn_rtc_capture(uint64_t *value,uint32_t *subsecond)
{*value=seconds;*subsecond=fraction;}
int saturn_rtc_restore_check(uint64_t value,uint32_t subsecond)
{
    return (value>SATURN_RTC_MAX || subsecond>=60000u)?-1:0;
}
int saturn_rtc_restore(uint64_t value,uint32_t subsecond)
{
    if(saturn_rtc_restore_check(value,subsecond)!=0)return -1;
    seconds=value;fraction=subsecond;return 0;
}
