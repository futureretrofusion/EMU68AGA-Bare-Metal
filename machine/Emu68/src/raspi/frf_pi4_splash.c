/* SPDX-License-Identifier: MPL-2.0
 * Original FRF artwork supplied by project owner. Embedded bytes are
 * little-endian RGB565, identical to the firmware framebuffer format. */
#include <stdint.h>
#include <string.h>
#include "frf_pi4_splash.h"
#define SW 1280u
#define SH 720u
#ifndef FRF_PI4_SPLASH_PATH
#error FRF_PI4_SPLASH_PATH required
#endif
#define STR1(x) #x
#define STR(x) STR1(x)
__asm__(".pushsection .rodata.frf_pi4_splash,\"a\",%progbits\n"
        ".balign 16\n"
        ".global frf_pi4_splash_pixels\n"
        "frf_pi4_splash_pixels:\n"
        ".incbin " STR(FRF_PI4_SPLASH_PATH) "\n"
        ".popsection\n");
extern const uint16_t frf_pi4_splash_pixels[SW*SH];
int frf_pi4_draw_splash(void *fb,uint32_t pitch,uint32_t w,uint32_t h)
{
    if(!fb||!w||!h||w>8192u||h>8192u||pitch<w*2u||
       (pitch&1u)||((uintptr_t)fb&1u)||pitch>65536u)return 0;
    uint32_t dw=w,dh=h;
    if(w*SH>h*SW)dw=h*SW/SH;
    else dh=w*SH/SW;
    if(!dw||!dh)return 0;
    uint32_t x0=(w-dw)/2u,y0=(h-dh)/2u;
    /* Exact native size: no scaling, no colour conversion on the ARM. */
    if(w==SW&&h==SH){
        for(uint32_t y=0;y<SH;y++)
            memcpy((uint8_t*)fb+(uintptr_t)y*pitch,frf_pi4_splash_pixels+y*SW,SW*2u);
        return 1;
    }
    /* Clear only active pixels, never row padding. */
    for(uint32_t y=0;y<h;y++)memset((uint8_t*)fb+(uintptr_t)y*pitch,0,w*2u);
    /* Fixed-point nearest-neighbour aspect-fit for other firmware modes.
     * Copy native uint16_t values unchanged, so byte order is preserved
     * on both the big-endian target and little-endian host. */
    const uint32_t sx_step=(SW<<16)/dw,sy_step=(SH<<16)/dh;
    uint32_t sy=0;
    for(uint32_t y=0;y<dh;y++,sy+=sy_step){
        const uint16_t *s=frf_pi4_splash_pixels+(sy>>16)*SW;
        uint16_t *d=(uint16_t*)((uint8_t*)fb+(uintptr_t)(y+y0)*pitch)+x0;
        uint32_t sx=0;
        for(uint32_t x=0;x<dw;x++,sx+=sx_step)d[x]=s[sx>>16];
    }
    return 1;
}
