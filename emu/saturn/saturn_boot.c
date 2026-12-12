/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "saturn_boot.h"
#include "saturn_kpa_owner.h"
#include "../gba/emu_stack_slots.h"
#include "../ayaneo_rewind.h"
#include <string.h>
static uint32_t word(const unsigned char *p)
{return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
int saturn_boot_prepare(fat_vol *volume)
{
    if(!volume || !volume->mounted || !volume->rd || volume->is_exfat)return -1;
    fat_file file;unsigned char header[64];
    if(fat_open(volume,SATURN_KPA_PATH,&file))return -1;
    if(file.size<64 || file.size>SATURN_IMAGE_MAX+64u+65536u*8u ||
       file.first_clus<2 || file.first_clus-2u>=volume->total_clusters ||
       fat_read(&file,0,header,sizeof header)!=sizeof header)return -1;
    if(memcmp(header,"SATFLAT1",8) || word(header+8)!=1 || word(header+12)!=64 ||
       word(header+16)!=40 || word(header+20)!=32 || word(header+52)!=1 ||
       word(header+56) || word(header+60))return -1;
    uint32_t image=word(header+24),data=word(header+28),entry=word(header+32),count=word(header+36);
    uint32_t records=word(header+40),payload=word(header+44);
    if(!image || image>SATURN_IMAGE_MAX || (image&31u) || !data || data>image ||
       !entry || entry>=data || !count || count>65536 || records!=64 ||
       payload!=64u+count*8u || payload>file.size || data!=file.size-payload)return -1;
    unsigned bytes=0;void *stack=ayaneo_saturn_stack_reserve(&bytes);
    return stack && bytes==EMU_STACK_BYTES?0:-1;
}
