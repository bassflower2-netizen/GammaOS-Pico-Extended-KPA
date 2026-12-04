/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "../../emu/ps1/ps1_video.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static uint16_t canvas[PS1_VIDEO_PIXELS+2];
static void untouched(struct ps1_blob_frame f,uint32_t capacity)
{
    memset(canvas,0x93,sizeof(canvas));
    assert(ps1_video_rgb565(canvas+1,capacity,&f)==PS1_BLOB_ARGUMENT);
    for(unsigned i=0;i<sizeof(canvas)/sizeof(canvas[0]);i++)assert(canvas[i]==0x9393);
}
int main(void)
{
    uint8_t src[]={0x1f,0x00,0xe0,0x03,0x00,0x7c,0xff,0xff};
    struct ps1_blob_frame f={src,sizeof(src),8,0,1,1,4,1,6,3};
    memset(canvas,0x93,sizeof(canvas));assert(!ps1_video_rgb565(canvas+1,PS1_VIDEO_PIXELS,&f));
    uint16_t expected[18]={0};expected[7]=0xf800;expected[8]=0x07e0;expected[9]=0x001f;expected[10]=0xffff;
    assert(canvas[0]==0x9393 && canvas[19]==0x9393 && !memcmp(canvas+1,expected,sizeof(expected)));
    /* All 32768 native colours, including green's replicated sixth bit. */
    for(unsigned c=0;c<32768;c++) {
        src[0]=(uint8_t)c;src[1]=(uint8_t)(c>>8);f=(struct ps1_blob_frame){src,2,2,0,0,0,1,1,1,1};
        assert(!ps1_video_rgb565(canvas+1,1,&f));
        unsigned r=c&31u,g=(c>>5)&31u,b=(c>>10)&31u;
        assert(canvas[1]==((r<<11)|((g*2u+g/16u)<<5)|b));
    }
    uint8_t rgb[]={255,0,0,0,255,0,0,0,255,255,255,255,0x6a,0x95,0xc3};
    f=(struct ps1_blob_frame){rgb,sizeof(rgb),15,1,0,0,5,1,5,1};
    assert(!ps1_video_rgb565(canvas+1,5,&f));
    assert(canvas[1]==0xf800 && canvas[2]==0x07e0 && canvas[3]==0x001f && canvas[4]==0xffff);
    assert(canvas[5]==0x6cb8);
    f.pixels=0;assert(!ps1_video_rgb565(canvas+1,5,&f));for(unsigned i=1;i<=5;i++)assert(!canvas[i]);
    f.pixels=rgb;untouched(f,4);
    struct ps1_blob_frame bad=f;bad.available--;untouched(bad,5);
    bad=f;bad.stride_bytes=14;untouched(bad,5);
    bad=f;bad.stride_bytes=4097;untouched(bad,5);
    bad=f;bad.output_w=1025;untouched(bad,PS1_VIDEO_PIXELS);
    bad=f;bad.output_h=513;untouched(bad,PS1_VIDEO_PIXELS);
    bad=f;bad.x=1;untouched(bad,PS1_VIDEO_PIXELS);
    bad=f;bad.bgr24=2;untouched(bad,PS1_VIDEO_PIXELS);
    bad=f;bad.pixels=canvas+2;bad.available=15;untouched(bad,PS1_VIDEO_PIXELS);
    bad=f;bad.pixels=(void *)(uintptr_t)((uintptr_t)-8);bad.available=15;untouched(bad,PS1_VIDEO_PIXELS);
    uint16_t source[PS1_VIDEO_MAX_W]={0};f=(struct ps1_blob_frame){source,sizeof(source),2048,0,0,0,1024,1,1024,512};
    assert(!ps1_video_rgb565(canvas+1,PS1_VIDEO_PIXELS,&f));
    static const unsigned ps1bit[]={14,15,0,3,4,6,7,5,13,12,10,11,8,9,1,2};
    for(unsigned i=0;i<16;i++)assert(ps1_input_pad((uint16_t)(1u<<i))==(1u<<ps1bit[i]));
    assert(!ps1_input_pad(0) && ps1_input_pad(0xffff)==0xffff);
    assert(ps1_video_fps_milli(0,0)==60000 && ps1_video_fps_milli(1,0)==50000);
    assert(ps1_video_fps_milli(0,1)==59817 && ps1_video_fps_milli(1,1)==49747 && !ps1_video_fps_milli(2,0));
    puts("PS1 native 15/24-bit RGB565 colours/borders/blanking/span-alias rejection, digital pads and four cold refresh profiles passed");
    return 0;
}
