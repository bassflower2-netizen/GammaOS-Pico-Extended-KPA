/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ps1_video.h"
#include <string.h>
static int apart(uintptr_t a,uint32_t an,uintptr_t b,uint32_t bn)
{
    return a && b && an<=(uintptr_t)-1-a && bn<=(uintptr_t)-1-b && (a+an<=b || b+bn<=a);
}
int ps1_video_rgb565(uint16_t *dst,uint32_t capacity,const struct ps1_blob_frame *f)
{
    if (!dst || ((uintptr_t)dst&1u) || !f || !f->output_w || !f->output_h ||
        f->output_w>PS1_VIDEO_MAX_W || f->output_h>PS1_VIDEO_MAX_H || f->bgr24>1u ||
        !f->w || !f->h || f->x>f->output_w || f->w>f->output_w-f->x ||
        f->y>f->output_h || f->h>f->output_h-f->y || capacity<f->output_w*f->output_h)
        return PS1_BLOB_ARGUMENT;
    uint32_t bytes=f->output_w*f->output_h*2u;
    if (bytes>(uintptr_t)-1-(uintptr_t)dst ||
        !apart((uintptr_t)dst,bytes,(uintptr_t)f,sizeof(*f))) return PS1_BLOB_ARGUMENT;
    if (f->pixels) {
        uint32_t row=f->w*(f->bgr24 ? 3u : 2u);
        if (f->stride_bytes<row || f->stride_bytes>4096u ||
            f->available<(f->h-1u)*f->stride_bytes+row ||
            !apart((uintptr_t)dst,bytes,(uintptr_t)f->pixels,f->available)) return PS1_BLOB_ARGUMENT;
    }
    memset(dst,0,bytes);
    if (!f->pixels) return 0;
    for (uint32_t y=0;y<f->h;y++) {
        const uint8_t *p=(const uint8_t *)f->pixels+y*f->stride_bytes;
        uint16_t *out=dst+(y+f->y)*f->output_w+f->x;
        for (uint32_t x=0;x<f->w;x++) {
            if (f->bgr24) {
                /* PS1 BGR888 word order stores R,G,B bytes on little endian. */
                out[x]=(uint16_t)(((uint16_t)(p[0]&0xf8u)<<8)|((uint16_t)(p[1]&0xfcu)<<3)|(p[2]>>3));
                p+=3;
            } else {
                uint16_t c=(uint16_t)(p[0]|(uint16_t)p[1]<<8);
                out[x]=(uint16_t)(((c&31u)<<11)|((c&0x3e0u)<<1)|((c&0x200u)>>4)|((c>>10)&31u));
                p+=2;
            }
        }
    }
    return 0;
}
uint32_t ps1_video_fps_milli(uint32_t region,uint32_t fractional)
{
    if (region>1 || fractional>1) return 0;
    if (!fractional) return region ? 50000u : 60000u;
    /* psxcounters.c FPS_FRACTIONAL_PAL/NTSC, without runtime floating point. */
    return region ? (uint32_t)((53203425000ull+314u*3406u/2u)/(314u*3406u))
                  : (uint32_t)((53693175000ull+263u*3413u/2u)/(263u*3413u));
}
uint16_t ps1_input_pad(uint16_t pj)
{
    static const uint8_t bit[16]={14,15,0,3,4,6,7,5,13,12,10,11,8,9,1,2};
    uint16_t ps1=0;
    for (unsigned i=0;i<16;i++) if (pj&(1u<<i)) ps1|=(uint16_t)(1u<<bit[i]);
    return ps1;
}
