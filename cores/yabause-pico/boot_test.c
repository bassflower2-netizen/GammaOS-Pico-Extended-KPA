/* SPDX-License-Identifier: GPL-2.0-or-later; real fragmented FAT16/32 boot probe.
 * Header selection only: no image/BIOS execution or CRC authentication here. */
#include "image_fat_fixture.h"
#include "../../emu/saturn/saturn_boot.h"
#include "../../emu/gba/emu_stack_slots.h"
#include <stdio.h>
static unsigned reservations,header_reads,stack_bytes=EMU_STACK_BYTES;
static void *stack_address=(void *)(uintptr_t)0x80000000u;
void *ayaneo_saturn_stack_reserve(unsigned *size)
{++reservations;*size=stack_bytes;return stack_address;}
static unsigned boot_read(void *context,uint32_t sector,uint32_t n,void *out)
{
    struct disk *d=context;
    /* Boot must read only the first image sector, never stage/execute it. */
    assert(sector<lba(d,7));
    if(sector==lba(d,5)){assert(n==1);++header_reads;}
    return bread(context,sector,n,out);
}
int main(int argc,char **argv)
{
    assert(argc==2);FILE *f=fopen(argv[1],"rb");assert(f&&!fseek(f,0,SEEK_END));
    long length=ftell(f);assert(length>64&&length<20*1024*1024);rewind(f);
    uint8_t *image=malloc((size_t)length);assert(image&&fread(image,1,(size_t)length,f)==(size_t)length);fclose(f);
    for(unsigned bits=0;bits<2;bits++) {
        struct disk d;make_disk(&d,bits,image,(size_t)length);fat_vol volume;
        assert(!fat_mount(&volume,boot_read,&d));uint32_t original=hash(&d);
        uint8_t *h=d.bytes+(size_t)lba(&d,5)*512u,header[64];memcpy(header,h,64);
        unsigned before=reservations;
        if(word(h+16)!=40||word(h+20)!=32)assert(saturn_boot_prepare(&volume)==-1&&reservations==before);
        /* Host builds also exercise the ARM-only structural boot selector.
         * No converted executable is delivered or entered. */
        put32(h+16,40);put32(h+20,32);uint8_t arm_header[64];memcpy(arm_header,h,64);
        assert(!saturn_boot_prepare(&volume)&&reservations==before+1&&header_reads);
        stack_bytes=0;assert(saturn_boot_prepare(&volume)==-1);stack_bytes=EMU_STACK_BYTES;
        stack_address=0;assert(saturn_boot_prepare(&volume)==-1);stack_address=(void *)(uintptr_t)0x80000000u;
        static const uint32_t bad[][2]={{0,0},{8,2},{12,63},{16,62},{20,64},{24,0},{24,0x1000020},
            {24,33},{28,0},{28,0xffffffff},{32,0},{32,0xffffffff},{36,0},{36,65537},{40,65},
            {44,64},{44,0xffffffff},{52,0},{56,1},{60,1}};
        for(unsigned i=0;i<sizeof bad/sizeof bad[0];i++) {
            memcpy(h,arm_header,64);put32(h+bad[i][0],bad[i][1]);before=reservations;
            assert(saturn_boot_prepare(&volume)==-1&&reservations==before);
        }
        memcpy(h,arm_header,64);uint8_t *e=d.bytes+(size_t)d.directory*512;
        static const uint32_t sizes[]={0,63,0xffffffff};
        for(unsigned i=0;i<sizeof sizes/sizeof sizes[0];i++) {
            put32(e+28,sizes[i]);before=reservations;assert(saturn_boot_prepare(&volume)==-1&&reservations==before);
        }
        put32(e+28,(uint32_t)length);e[0]='X';before=reservations;
        assert(saturn_boot_prepare(&volume)==-1&&reservations==before);e[0]='S';
        d.fail_lba=lba(&d,5);before=reservations;assert(saturn_boot_prepare(&volume)==-1&&reservations==before);d.fail_lba=0;
        unsigned reads=d.reads;volume.is_exfat=1;assert(saturn_boot_prepare(&volume)==-1&&d.reads==reads);
        volume.is_exfat=0;volume.mounted=0;assert(saturn_boot_prepare(&volume)==-1&&d.reads==reads);
        assert(saturn_boot_prepare(0)==-1&&d.reads==reads);
        memcpy(h,header,64);assert(hash(&d)==original);free(d.bytes);
    }
    free(image);puts("Saturn real FAT16/32 bounded ARM boot detection, missing/short/malformed rejection, no image execution, read-only media and explicit stack-reservation result passed");return 0;
}
