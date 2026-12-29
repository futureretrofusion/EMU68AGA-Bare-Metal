/*
    Copyright © 2019 Michal Schulz <michal.schulz@gmx.de>
    https://github.com/michalsc

    This Source Code Form is subject to the terms of the
    Mozilla Public License, v. 2.0. If a copy of the MPL was not distributed
    with this file, You can obtain one at http://mozilla.org/MPL/2.0/.
*/

#include "globals.h"
#include <stdarg.h>
#include <string.h>
#include <stdint.h>
#include "A64.h"
#include "config.h"
#include "support.h"
#include "tlsf.h"
#include "mmu.h"
#include "devicetree.h"
#include "M68k.h"
#include "HunkLoader.h"
#include "DuffCopy.h"
#include "EmuLogo.h"
#include "EmuFeatures.h"
#include "RegisterAllocator.h"
#include "version.h"
#include "frf_pi4_post_versions.h"
#ifdef FRF_PI4_CIRCUIT_SPLASH
#include "frf_pi4_splash.h"
#endif
#include "logo/logo_emu68.h"
#include "logo/logo_ppc.h"
#include "logo/logo_pistorm.h"
#ifdef AGA_PISTORM
#include "logo/logo_aga.h"      /* "AGA-Pistorm for ECS", tools/mklogo.py */
#include "logo/logo_aga_rgb.h"  /* the colour splash, tools/mklogo_rgb.py */
#endif
#ifdef PISTORM_ANY_MODEL
#include "ps_protocol.h"
#endif

void _start();
void _boot();
void move_kernel(intptr_t from, intptr_t to);
extern uint64_t mmu_user_L1[512];
extern uint64_t mmu_user_L2[4*512];

void M68K_StartEmu(void *addr);

void *framebuffer;
uint32_t pitch;
uint32_t fb_width;
uint32_t fb_height;

extern const uint32_t topaz8_charloc[];
extern const uint8_t topaz8_chardata[];

extern void *firmware_file;
extern uint32_t firmware_size;

uint32_t text_x = 0;
uint32_t text_y = 0;
const int modulo = 192;
int purple = 0;
int black = 0;

void put_char(uint8_t c)
{
    if (framebuffer && pitch)
    {
        uint16_t *pos_in_image = (uint16_t*)((uintptr_t)framebuffer + (text_y * 16 + 5)* pitch);
        pos_in_image += 4 + text_x * 8;

        if (c == 10) {
            text_x = 0;
            text_y++;
        }
        else if (c >= 32) {
            uint32_t loc = (topaz8_charloc[c - 32] >> 16) >> 3;
            const uint8_t *data = &topaz8_chardata[loc];

            for (int y = 0; y < 16; y++) {
                const uint8_t byte = *data;

                for (int x=0; x < 8; x++) {
                    if (byte & (0x80 >> x)) {
#ifdef AGA_PISTORM
                        /* logo=black's grey: AGA-PISTORM's splash is always
                           on black (below), so black text would vanish */
                        pos_in_image[x] = LE16(0x630c);
#else
                        if (purple) {
                            pos_in_image[x] = LE16(0xed51);
                        }
                        else if (black) {
                            pos_in_image[x] = LE16(0x630c);
                        }
                        else {
                            pos_in_image[x] = 0;
                        }
#endif
                    }
                }

                if (y & 1)
                    data += modulo;
                pos_in_image += pitch / 2;
            }
            text_x++;
        }
    }
}

static void __putc(void *data, char c)
{
    (void)data;
    put_char(c);
}

struct EmuLogo *rle_decode(uint8_t *logo_rle, uint32_t length)
{
    uint32_t w = 0;
    uint32_t h = 0;

    while (1) {
        w = (w << 7) | (*logo_rle & 0x7f);
        if ((*logo_rle++ & 0x80) == 0)
            break;
    }

    while (1) {
        h = (h << 7) | (*logo_rle & 0x7f);
        if ((*logo_rle++ & 0x80) == 0)
            break;
    }

    struct EmuLogo *logo = (struct EmuLogo *)tlsf_malloc(tlsf, sizeof(struct EmuLogo) + w * h);
    logo->el_Width = w;
    logo->el_Height = h;
    logo->el_Data = (uint8_t *)((uintptr_t)logo + sizeof(struct EmuLogo));

    uint32_t pos = 0;
    uint32_t outpos = 0;
    while(pos < length) {
        int count = 0;
        int diff = 0;
        unsigned char c = logo_rle[pos++];
        if (c & 0x40) diff = 1;
        count = c & 0x3f;
        while (c & 0x80) {
            count <<= 7;
            c = logo_rle[pos++];
            count |= c & 0x7f;
        }
        if (diff) {
            for (int i = 0; i < count; i++) {
                logo->el_Data[outpos] = logo_rle[pos++];
                outpos++;
            }
        } else {
            uint8_t pix = logo_rle[pos++];

            for (int i=0; i < count; i++) {
                logo->el_Data[outpos] = pix;
                outpos++;
            }
        }
    }

    return logo;
}

void draw_logo(struct EmuLogo *logo, uint32_t start_x, uint32_t start_y)
{
    uint32_t pix_cnt = logo->el_Width * logo->el_Height;
    uint32_t x = 0;
    uint8_t *data = logo->el_Data;
    uint16_t *buff = (uint16_t *)((uintptr_t)framebuffer + pitch*start_y);
    buff += start_x;

    while(pix_cnt > 0) {
        uint8_t gray = *data++;
        uint16_t color;

        if (purple)
        {
            gray = 240 - gray;
            int r=-330,g=-343,b=-91;
            r += (gray * 848) >> 8;
            g += (gray * 768) >> 8;
            b += (gray * 341) >> 8;

            if (r < 0) r = 0;
            if (g < 0) g = 0;
            if (b < 0) b = 0;
            if (r > 255) r = 255;
            if (g > 255) g = 255;
            if (b > 255) b = 255;
            color = (b >> 3) | ((g >> 2) << 5) | ((r >> 3) << 11);
        }
        else if (black)
        {
            int g = ((120 - (int)gray) * 5) / 4;
            if (g < 0)
                g = 0;
            if (g > 255)
                g = 255;

            color = (g >> 3) | ((g >> 2) << 5) | ((g >> 3) << 11);
        }
        else
        {
            color = (gray >> 3) | ((gray >> 2) << 5) | ((gray >> 3) << 11);
        }

        pix_cnt--;
        buff[x++] = LE16(color);
        /* If new line, advance the buffer by pitch and reset x counter */
        if (x >= logo->el_Width) {
            buff += pitch / 2;
            x = 0;
        }
    }
}

#ifdef AGA_PISTORM
/* The AGA-PISTORM splash is a picture, not a tinted greyscale line like
   Emu68's own logos: small palette, runs of indices, its own colours -
   `logo=purple` doesn't touch it. The version number is part of the artwork;
   tools/mklogo_rgb.py bakes it in at release time. */
static void draw_logo_rgb(uint32_t start_x, uint32_t start_y, uint32_t scale)
{
    /* each source pixel becomes a scale x scale block: whole-pixel scaling
       keeps the version's pixel letters sharp, and the kernel only has to
       carry the picture at its small size */
    uint16_t *row = (uint16_t *)((uintptr_t)framebuffer + pitch * start_y) + start_x;
    uint32_t x = 0;
    for (uint32_t i = 0; i + 1 < LOGO_AGA_RGB_LEN; i += 2) {
        uint32_t n = logo_aga_rgb[i];
        uint16_t c = LE16(logo_aga_rgb[i + 1]);
        while (n--) {
            for (uint32_t dy = 0; dy < scale; dy++) {
                uint16_t *p = row + dy * (pitch / 2) + x * scale;
                for (uint32_t dx = 0; dx < scale; dx++) p[dx] = c;
            }
            if (++x >= LOGO_AGA_RGB_WIDTH) { row += scale * (pitch / 2); x = 0; }
        }
    }
}
#endif


#if defined(AGA_PISTORM) && defined(FRF_BOOT_POST) && defined(FRF_PI4_XHCI_HID)
/* R101 small Pi3-style POST on the original 16-bit splash framebuffer.
 * This panel is a *boot* overlay only; no debug HUD is enabled, and no
 * AGA framebuffer is ever modified. Original RLE splash is untouched.
 * The firmware-backed framebuffer persists until native HDMI takes over. */
extern volatile uint8_t frf_usb_boot_ready;
extern volatile uint32_t frf_r76_usb_keyboard_count;
extern volatile uint32_t frf_r76_usb_mouse_count;
extern volatile uint32_t frf_r76_usb_gamepad_count;
#if defined(FRF_PI4_USB_MASS_RO)
extern volatile uint32_t frf_r76_usb_mass_count;
extern volatile uint32_t frf_r112_msc_seen,frf_r112_msc_registered;
extern volatile uint32_t frf_r112_msc_uasp;
extern uint32_t frf_pi4_um_attempts(void);
extern uint32_t frf_pi4_um_last_bot_error(void);
#endif
extern volatile uint32_t frf_r83_hid_count;
extern volatile uint32_t frf_r97_hub_count;
extern volatile uint32_t frf_usb_root_port_max;
extern volatile uint32_t frf_usb_root_port_selected;
extern volatile uint32_t frf_usb_root_port_status;
extern volatile uint32_t frf_usb_port_status_first8[8];
extern volatile uint32_t frf_usb_host_phase;
extern volatile uint32_t frf_sdlog_xhci_stage;
extern volatile uint32_t frf_sdlog_xhci_error;
extern volatile uint32_t frf_r94_last_seen_vidpid;
extern volatile uint32_t frf_r91_last_pad_vidpid;
extern volatile uint32_t frf_r91_pad_candidate,frf_r91_pad_ready;
extern volatile uint32_t frf_r130_pad_discovered,frf_r130_pad_vidpid;
extern volatile uint32_t frf_r91_pad_accepted;
extern volatile uint32_t frf_r127_legacy_report_rx;
static volatile unsigned frf_post_stage = 0u;
static volatile unsigned frf_post_active = 0u;
static volatile unsigned char frf_post_lock = 0u;
static uint64_t frf_post_begin;
static unsigned frf_post_guest_ms;

static void frf_post_box(int x,int y,int w,int h,uint16_t rgb)
{
    if(x<0||y<0||!framebuffer||!pitch||x+w>(int)fb_width||
       y+h>(int)fb_height) return;
    for(int row=0;row<h;row++) {
        uint16_t *line=(uint16_t *)((uintptr_t)framebuffer+
                                  (uintptr_t)(y+row)*pitch)+x;
        for(int col=0;col<w;col++)line[col]=LE16(rgb);
    }
}
static void frf_post_char(int x,int y,unsigned char c,uint16_t rgb)
{
    if(c<32u||c>126u||x<0||y<0||
       (unsigned)(x+8)>fb_width||(unsigned)(y+16)>fb_height)return;
    uint32_t loc=(topaz8_charloc[c-32u]>>16)>>3;
    const uint8_t *glyph=&topaz8_chardata[loc];
    for(unsigned row=0;row<16u;row++) {
        const uint8_t bits=*glyph;
        uint16_t *pixel=(uint16_t *)((uintptr_t)framebuffer+
                                   (uintptr_t)(y+(int)row)*pitch)+x;
        for(unsigned col=0;col<8u;col++)
            if(bits&(0x80u>>col))pixel[col]=LE16(rgb);
        if(row&1u)glyph+=192;
    }
}
static void frf_post_text(int x,int y,const char *msg,uint16_t rgb)
{
    for(unsigned n=0;msg[n] && n<40u;n++)frf_post_char(x+(int)n*8,y,
                                                       (unsigned char)msg[n],rgb);
}
static void frf_post_count(int x,int y,uint32_t v,uint16_t rgb)
{
    const char hex[]="0123456789ABCDEF";
    frf_post_char(x,y,hex[(v>>4u)&15u],rgb);
    frf_post_char(x+8,y,hex[v&15u],rgb);
}
static void frf_post_hex32(int x,int y,uint32_t v,uint16_t rgb)
{
    const char hex[]="0123456789ABCDEF";
    for(unsigned i=0;i<8u;i++)
        frf_post_char(x+(int)i*8,y,hex[(v>>((7u-i)*4u))&15u],rgb);
}
static void frf_post_dec_ms(int x,int y,unsigned v,uint16_t rgb)
{
    char b[11]; unsigned n=0;
    do { b[n++]=(char)('0'+v%10u); v/=10u; } while(v);
    for(unsigned i=0;i<n;i++)frf_post_char(x+(int)i*8,y,b[n-1-i],rgb);
}
#ifdef FRF_POST_EXTRA_DIAG
#include "../frf_xhci/frf_boot_profile.h"
static void frf_post_pcie_timing(void)
{
    extern uint64_t frf_boot_ticks[9];
    static const char *const names[P_DONE+1]={"PROBE ENTRY","DT WINDOWS","LINK TEST","LINK / DMA READY","BRIDGE SETUP","ROOT DONE","EP ID / CLASS","EP MEM/BM OFF","BAR SIZE","BAR PROGRAM","EP MEM/BM ON","PCIE DONE"};
    static const char *const ops[P_OP_COUNT]={"MMIO READ","MMIO WRITE","CFG32 READ","CFG32 WRITE","CFG16 READ","CFG16 WRITE"};
    uint64_t hz,base;
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(hz));
    base=__atomic_load_n(&frf_boot_ticks[5],__ATOMIC_ACQUIRE);
    if(!base||!hz||hz>=2000000000ull||fb_width<1180u||fb_height<660u)return;
    const int x=350,y=18,w=358,h=568;
    frf_post_box(x,y,w,h,0);
    frf_post_box(x,y,w,2,0x07ffu);
    frf_post_box(x,y+h-2,w,2,0x07ffu);
    frf_post_text(x+8,y+6,"PCIE SINCE USB RELEASE (MS)",0x07ffu);
    for(unsigned i=0;i<=P_DONE;i++){
        uint64_t t=__atomic_load_n(&frf_pcie_ticks[i],__ATOMIC_ACQUIRE);
        frf_post_text(x+8,y+26+(int)i*18,names[i],0xffffu);
        if(t>=base)frf_post_dec_ms(x+192,y+26+(int)i*18,(unsigned)((t-base)*1000u/hz),0x07e0u);
        else frf_post_text(x+192,y+26+(int)i*18,"--",0xffc0u);
    }
    frf_post_text(x+8,y+246,frf_pcie_link_live?"LINK ALREADY LIVE":"LINK RECOVERY",0xffc0u);
    frf_post_text(x+8,y+266,"MAX ACCESS MS / REG HEX",0x07ffu);
    for(unsigned i=0;i<P_OP_COUNT;i++){
        uint64_t t=__atomic_load_n(&frf_pcie_op_max[i],__ATOMIC_ACQUIRE);
        uint32_t reg=__atomic_load_n(&frf_pcie_op_addr[i],__ATOMIC_RELAXED);
        frf_post_text(x+8,y+286+(int)i*18,ops[i],0xffffu);
        frf_post_dec_ms(x+128,y+286+(int)i*18,(unsigned)(t*1000u/hz),0x07e0u);
        frf_post_hex32(x+240,y+286+(int)i*18,reg,0x07e0u);
    }
    frf_post_text(x+8,y+404,"ARM TIMER SETTLE (MS)",0x07ffu);
    for(unsigned i=P_PERST_RELEASE;i<=P_SETTLE_DONE;i++){
        uint64_t t=__atomic_load_n(&frf_pcie_ticks[i],__ATOMIC_ACQUIRE);
        int yy=y+424+(int)(i-P_PERST_RELEASE)*18;
        frf_post_text(x+8,yy,i==P_PERST_RELEASE?"PERST RELEASE":"SETTLE DONE",0xffffu);
        if(t>=base)frf_post_dec_ms(x+192,yy,(unsigned)((t-base)*1000u/hz),0x07e0u);
        else frf_post_text(x+192,yy,"--",0xffc0u);
    }
    frf_post_text(x+8,y+466,"RESET TRACE US: ARM / BCM",0x07ffu);
    static const char *const labels[]={"PRECHECK","LINK FLAG","RST READ","RST WRITE","RST MARK"};
    for(unsigned i=0;i<5;i++){
        uint64_t u=__atomic_load_n(&frf_pcie_trace_arm[i],__ATOMIC_ACQUIRE);
        uint64_t v=__atomic_load_n(&frf_pcie_trace_arm[i+1],__ATOMIC_ACQUIRE);
        int yy=y+484+(int)i*16;
        frf_post_text(x+8,yy,labels[i],0xffffu);
        if(u && v>=u){
            uint32_t a=__atomic_load_n(&frf_pcie_trace_bcm[i],__ATOMIC_RELAXED);
            uint32_t b=__atomic_load_n(&frf_pcie_trace_bcm[i+1],__ATOMIC_RELAXED);
            frf_post_dec_ms(x+120,yy,(unsigned)((v-u)*1000000ull/hz),0x07e0u);
            frf_post_dec_ms(x+240,yy,b-a,0x07e0u);
        }else frf_post_text(x+120,yy,"--",0xffc0u);
    }
}
static void frf_post_usb_timing(void)
{
    extern uint64_t frf_boot_ticks[9];
    extern volatile uint32_t frf_r115_scan_budget_hit,frf_r115_scan_child_count;
    static const char *const names[U_COUNT]={
        "WORKER START","TIMER CAL","PCIE / BAR","VL805 FW","XHCI CAPS","CTRL / DMA",
        "ROOT RESET","ROOT ADDRESS","ROOT CONFIG","HUB POWER","HUB STATUS",
        "HUB SCAN DONE","HOST SCAN DONE","HID DONE","FINAL MSC DONE","USB READY"};
    uint64_t hz,base;
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(hz));
    base=__atomic_load_n(&frf_boot_ticks[5],__ATOMIC_ACQUIRE);
    if(!base||!hz||hz>=2000000000ull||fb_width<1000u||fb_height<720u)return;
    const int x=18,y=270,w=312,h=432;
    frf_post_box(x,y,w,h,0);
    frf_post_box(x,y,w,2,0x07ffu);
    frf_post_box(x,y+h-2,w,2,0x07ffu);
    frf_post_text(x+8,y+6,"USB SINCE RELEASE (MS)",0x07ffu);
    for(unsigned i=0;i<U_COUNT;i++){
        uint64_t t=__atomic_load_n(&frf_usb_prof_ticks[i],__ATOMIC_ACQUIRE);
        frf_post_text(x+8,y+26+(int)i*18,names[i],0xffffu);
        if(t>=base)frf_post_dec_ms(x+176,y+26+(int)i*18,(unsigned)((t-base)*1000u/hz),0x07e0u);
        else frf_post_text(x+176,y+26+(int)i*18,"--",0xffc0u);
    }
    frf_post_text(x+8,y+316,"SUBTIMES (OVERLAP)",0x07ffu);
    frf_post_text(x+8,y+334,"INLINE MSC",0xffffu);
    frf_post_dec_ms(x+176,y+334,(unsigned)(__atomic_load_n(&frf_usb_prof_totals[U_INLINE_MSC],__ATOMIC_ACQUIRE)*1000u/hz),0x07e0u);
    frf_post_text(x+8,y+352,"EXT HUB SCAN",0xffffu);
    frf_post_dec_ms(x+176,y+352,(unsigned)(__atomic_load_n(&frf_usb_prof_totals[U_EXT_HUB],__ATOMIC_ACQUIRE)*1000u/hz),0x07e0u);
    for(unsigned j=0;j<4;j++){
        int px=x+8+(j%2)*148,py=y+370+(j/2)*18;
        frf_post_text(px,py,j==0?"P1":j==1?"P2":j==2?"P3":"P4",0xffffu);
        frf_post_dec_ms(px+32,py,(unsigned)(__atomic_load_n(&frf_usb_prof_totals[U_PORT1+j],__ATOMIC_ACQUIRE)*1000u/hz),0x07e0u);
    }
    frf_post_text(x+8,y+406,frf_r115_scan_budget_hit?"12S BUDGET HIT":"12S BUDGET OK",frf_r115_scan_budget_hit?0xffc0u:0x07e0u);
    frf_post_text(x+176,y+406,"PORTS",0xffffu);
    frf_post_dec_ms(x+232,y+406,frf_r115_scan_child_count,0x07e0u);
}
static void frf_post_timing(void)
{
    extern uint64_t frf_boot_ticks[9];
    static const char *const names[]={"ARM ENTRY","MMU / PLATFORM","RAM / RELOCATION","CORES READY","SPLASH / PLATFORM","USB RELEASE","USB READY","POST GATE END","68K HANDOFF"};
    uint64_t hz,base;
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(hz));
    base=__atomic_load_n(&frf_boot_ticks[0],__ATOMIC_ACQUIRE);
    if(!base||!hz||hz>=2000000000ull||fb_width<1000u)return;
    const int x=18,y=18,w=312,h=244;
    frf_post_box(x,y,w,h,0);
    frf_post_box(x,y,w,2,0x07ffu);
    frf_post_box(x,y+h-2,w,2,0x07ffu);
    frf_post_text(x+8,y+8,"ARM BOOT TIMING (MS)",0x07ffu);
    for(unsigned i=0;i<9;i++){
        uint64_t t=__atomic_load_n(&frf_boot_ticks[i],__ATOMIC_ACQUIRE);
        frf_post_text(x+8,y+28+(int)i*22,names[i],0xffffu);
        if(t>=base)frf_post_dec_ms(x+176,y+28+(int)i*22,(unsigned)((t-base)*1000u/hz),0x07e0u);
        else frf_post_text(x+176,y+28+(int)i*22,"PENDING",0xffc0u);
    }
}
#endif /* FRF_POST_EXTRA_DIAG */
static void frf_post_draw(void)
{
    /* R130: preserve R126 fail-closed DMA audit, but add progress and
     * receiver identities to the actual firmware boot POST. The AGA
     * renderer remains unchanged; this draws only to the boot framebuffer.
     * A received HID endpoint is CANDIDATE until descriptor accepted. */
#ifdef FRF_POST_EXTRA_DIAG
    const int h=620;
#else
    const int h=480;
#endif
    if(!__atomic_load_n(&frf_post_active,__ATOMIC_ACQUIRE)||!framebuffer||!pitch||
       fb_width<360u||fb_height<(unsigned)(h+36))return;
    const int w=320,x=(int)fb_width-w-18;
#ifdef FRF_POST_EXTRA_DIAG
    const int y=18;
#else
    /* Bottom-right anchor: keep the official title and subtitle clear,
       and leave the existing version footer below the POST panel. */
    const int y=(int)fb_height-h-32;
#endif
    const uint16_t white=0xffffu,cyan=0x07ffu,green=0x07e0u,
                   yellow=0xffc0u,grey=0x8410u;
    frf_post_box(x,y,w,h,0x0000u);
    frf_post_box(x,y,w,2,cyan);
    frf_post_box(x,y+h-2,w,2,cyan);
    frf_post_box(x,y,2,h,cyan);
    frf_post_box(x+w-2,y,2,h,cyan);
    frf_post_text(x+12,y+8,"EMU68AGA POST " FRF_POST_DATE,white);
    frf_post_text(x+12,y+28,FRF_POST_FRF_LABEL,green);
    frf_post_text(x+12,y+48,FRF_POST_AGA_LABEL,yellow);
    frf_post_text(x+12,y+68,FRF_POST_USB_LABEL,cyan);
    frf_post_box(x+12,y+92,w-24,1,grey);
    const uint32_t k=frf_r76_usb_keyboard_count,
                   m=frf_r76_usb_mouse_count,
                   g=frf_r76_usb_gamepad_count;
    const uint32_t hid=frf_r83_hid_count;
    const uint32_t hubs=frf_r97_hub_count;
    const uint32_t ready=__atomic_load_n(&frf_usb_boot_ready,__ATOMIC_ACQUIRE);
    const uint32_t stage=__atomic_load_n(&frf_post_stage,__ATOMIC_ACQUIRE);
    const uint32_t host_error=__atomic_load_n(&frf_sdlog_xhci_error,__ATOMIC_ACQUIRE);
    const uint32_t host_stage=__atomic_load_n(&frf_sdlog_xhci_stage,__ATOMIC_ACQUIRE);
    const int discovered=(k+m+g)!=0u && hid!=0u;
    const int live=ready && discovered;
    const int failed=(host_stage&0x80000000u)!=0u && host_error!=0u;
    frf_post_text(x+12,y+101,"USB HOST:",white);
    frf_post_text(x+156,y+101,live?"HID READY":failed?"HOST ERROR":
                  discovered?"ENUM HID":ready?"NO HID":"SCANNING",
                  live?green:yellow);
    frf_post_text(x+12,y+121,"KEYBOARD:",white);
    frf_post_count(x+110,y+121,k,k?green:yellow);
    frf_post_text(x+168,y+121,"MOUSE:",white);
    frf_post_count(x+250,y+121,m,m?green:yellow);
    frf_post_text(x+12,y+141,"GAMEPAD:",white);
    frf_post_count(x+110,y+141,g,g?green:yellow);
    frf_post_text(x+168,y+141,"HID:",white);
    frf_post_count(x+250,y+141,hid,hid?green:yellow);
    frf_post_text(x+12,y+161,"EXT HUBS:",white);
    frf_post_count(x+110,y+161,hubs,hubs?cyan:yellow);
    frf_post_text(x+168,y+161,"ROOT:",white);
    frf_post_count(x+270,y+161,frf_usb_root_port_selected,cyan);
    frf_post_text(x+12,y+181,"BOOT STAGE:",white);
    frf_post_count(x+126,y+181,stage,cyan);
    frf_post_text(x+168,y+181,"XHCI ERR:",white);
    frf_post_count(x+270,y+181,host_error,host_error?yellow:green);
    frf_post_text(x+12,y+201,"STATUS:",white);
    frf_post_text(x+110,y+201,live?"USB INPUT OK":failed?"USB HOST FAILED":
                  discovered?"HID DISCOVERED":ready?"ZERO HID":"USB SCAN",
                  live?green:yellow);
    frf_post_text(x+12,y+221,"HOST PHASE:",white);
    frf_post_count(x+126,y+221,frf_usb_host_phase,cyan);
    frf_post_text(x+168,y+221,"PORTS:",white);
    frf_post_count(x+270,y+221,frf_usb_root_port_max,cyan);
    frf_post_text(x+12,y+241,"PORT1:",white);
    frf_post_hex32(x+110,y+241,frf_usb_port_status_first8[0],cyan);
    frf_post_text(x+12,y+261,"SELECTED:",white);
    frf_post_hex32(x+110,y+261,frf_usb_root_port_status,cyan);
    frf_post_text(x+12,y+281,"SDLOG:",white);
    frf_post_hex32(x+110,y+281,host_stage,host_error?yellow:cyan);
#if defined(FRF_PI4_USB_MASS_RO)
    /* R112: show discovery vs endpoints vs SCSI readiness separately.
     * A spinning disk can be SEEN before READY, unlike R111's misleading 0. */
    frf_post_text(x+12,y+301,"MSC SEEN:",white);
    frf_post_count(x+100,y+301,frf_r112_msc_seen,cyan);
    frf_post_text(x+132,y+301,"CFG:",white);
    frf_post_count(x+173,y+301,frf_r112_msc_registered,cyan);
    frf_post_text(x+204,y+301,"READY:",white);
    frf_post_count(x+265,y+301,frf_r76_usb_mass_count,
                   frf_r76_usb_mass_count?green:yellow);
    frf_post_text(x+12,y+323,"UAS:",white);
    frf_post_count(x+57,y+323,frf_r112_msc_uasp,yellow);
    frf_post_text(x+95,y+323,"TRY:",white);
    frf_post_count(x+138,y+323,frf_pi4_um_attempts(),cyan);
    frf_post_text(x+172,y+323,"BOT STAGE:",white);
    frf_post_count(x+271,y+323,frf_pi4_um_last_bot_error(),yellow);
#endif
    frf_post_box(x+12,y+340,w-24,1,grey);
    frf_post_text(x+12,y+345,"LAST USB VIDPID",white);
    frf_post_hex32(x+173,y+345,frf_r94_last_seen_vidpid,cyan);
    frf_post_text(x+12,y+365,"PAD VIDPID",white);
    frf_post_hex32(x+173,y+365,frf_r91_last_pad_vidpid?
                   frf_r91_last_pad_vidpid:frf_r130_pad_vidpid,cyan);
    frf_post_text(x+12,y+385,"PAD SEEN",white);
    frf_post_count(x+104,y+385,frf_r130_pad_discovered,cyan);
    frf_post_text(x+164,y+385,"PAD READY",white);
    frf_post_count(x+262,y+385,frf_r91_pad_ready,
                   frf_r91_pad_ready?green:yellow);
    frf_post_text(x+12,y+405,"PAD RX",white);
    frf_post_hex32(x+85,y+405,frf_r127_legacy_report_rx,cyan);
    frf_post_text(x+173,y+405,"ACCEPT",white);
    frf_post_hex32(x+229,y+405,frf_r91_pad_accepted,cyan);
#ifdef FRF_POST_EXTRA_DIAG
#if defined(FRF_PI4_SAFE_VL805_NOTIFY)
    {
        extern volatile uint64_t frf_r55_dma_cpu_base,frf_r55_dma_bus_base;
        extern volatile uint64_t frf_r55_dma_window_size;
        extern volatile uint64_t frf_r126_dma_bad_pa;
        extern volatile uint64_t frf_r55_phys_cmd;
        extern volatile uint32_t frf_r126_dma_bad_reason,frf_r126_dma_bad_count;
        extern volatile uint32_t frf_r125_fw_phase,frf_r55_dma_bad;
        const uint16_t alert=(host_error==8u)?yellow:cyan;
        frf_post_text(x+12,y+426,"LEGACY VL805 DMA DIAGNOSTIC",alert);
        frf_post_box(x+12,y+444,w-24,1,grey);
        frf_post_text(x+12,y+455,"CPU BASE",white);
        frf_post_hex32(x+118,y+455,(uint32_t)(frf_r55_dma_cpu_base>>32),alert);
        frf_post_hex32(x+182,y+455,(uint32_t)frf_r55_dma_cpu_base,alert);
        frf_post_text(x+12,y+477,"BUS BASE",white);
        frf_post_hex32(x+118,y+477,(uint32_t)(frf_r55_dma_bus_base>>32),alert);
        frf_post_hex32(x+182,y+477,(uint32_t)frf_r55_dma_bus_base,alert);
        frf_post_text(x+12,y+499,"DMA SIZE",white);
        frf_post_hex32(x+118,y+499,(uint32_t)(frf_r55_dma_window_size>>32),alert);
        frf_post_hex32(x+182,y+499,(uint32_t)frf_r55_dma_window_size,alert);
        frf_post_text(x+12,y+521,"BAD PHYS",white);
        frf_post_hex32(x+118,y+521,(uint32_t)(frf_r126_dma_bad_pa>>32),alert);
        frf_post_hex32(x+182,y+521,(uint32_t)frf_r126_dma_bad_pa,alert);
        frf_post_text(x+12,y+543,"CMD PHYS",white);
        frf_post_hex32(x+118,y+543,(uint32_t)(frf_r55_phys_cmd>>32),cyan);
        frf_post_hex32(x+182,y+543,(uint32_t)frf_r55_phys_cmd,cyan);
        frf_post_text(x+12,y+565,"DMA REASON",white);
        frf_post_count(x+125,y+565,frf_r126_dma_bad_reason,alert);
        frf_post_text(x+166,y+565,"COUNT",white);
        frf_post_count(x+231,y+565,frf_r126_dma_bad_count,alert);
        frf_post_text(x+12,y+587,"FW PH",white);
        frf_post_count(x+73,y+587,frf_r125_fw_phase,cyan);
        frf_post_text(x+117,y+587,"DMA BAD",white);
        frf_post_count(x+204,y+587,frf_r55_dma_bad,alert);
    }
#endif
    frf_post_timing();
    frf_post_usb_timing();
    frf_post_pcie_timing();
#ifdef FRF_PI4_BT_PROBE
    {
        extern uint32_t frf_bt_hw_status,frf_bt_hw_identity,frf_bt_hw_buffers,frf_bt_hw_detail;
        unsigned st=__atomic_load_n(&frf_bt_hw_status,__ATOMIC_ACQUIRE);
        static const char *const bt_names[]={"NOT STARTED","PROBING","RADIO FOUND","DT REFUSED","UART BUSY","NO RESPONSE"};
        if(fb_width>=1180u && fb_height>=660u){
            frf_post_box(350,592,358,64,0);
            frf_post_text(358,594,"BT PROBE:",cyan);
            frf_post_text(454,594,st<6?bt_names[st]:"UNKNOWN",st==2?green:yellow);
            frf_post_text(358,614,"ID / BUFFERS:",white);
            frf_post_hex32(470,614,st==2||st==5?frf_bt_hw_identity:0,cyan);
            frf_post_hex32(542,614,st==2||st==5?frf_bt_hw_buffers:0,cyan);
            frf_post_text(358,634,"DETAIL:",white);
            frf_post_hex32(470,634,st==2||st==5?frf_bt_hw_detail:0,cyan);
        }
    }
#endif
    if(frf_post_guest_ms){
        frf_post_text(x+12,y+600,"68K START MS (HEX):",white);
        frf_post_hex32(x+180,y+600,frf_post_guest_ms,green);
    }
#else
    /* One compact POST panel; measurements and USB safety checks remain
       active internally. No independent diagnostic windows on the splash. */
    frf_post_box(x+12,y+425,w-24,1,grey);
#ifdef FRF_PI4_BT_PROBE
    {
        extern uint32_t frf_bt_hw_status;
        unsigned st=__atomic_load_n(&frf_bt_hw_status,__ATOMIC_ACQUIRE);
        static const char *const names[]={"NOT STARTED","PROBING","RADIO FOUND","DT REFUSED","UART BUSY","NO RESPONSE"};
        frf_post_text(x+12,y+433,"BLUETOOTH:",white);
        frf_post_text(x+120,y+433,st<6?names[st]:"UNKNOWN",st==2?green:yellow);
    }
#endif
    frf_post_text(x+12,y+455,"POST TO 68K MS:",white);
    if(frf_post_guest_ms)frf_post_dec_ms(x+180,y+455,frf_post_guest_ms,green);
    else frf_post_text(x+180,y+455,"PENDING",yellow);
#endif /* FRF_POST_EXTRA_DIAG */
    __asm__ volatile("dsb ishst" ::: "memory");
}
void frf_boot_post_devices(void)
{
    if(!__atomic_load_n(&frf_post_active,__ATOMIC_ACQUIRE))return;
    if(__atomic_test_and_set(&frf_post_lock,__ATOMIC_ACQUIRE))return;
    frf_post_draw();
    __atomic_clear(&frf_post_lock,__ATOMIC_RELEASE);
}
/* A late CPU1 callback may have seen active before this call.
 * It must recheck inside frf_post_draw while holding the same lock. */
void frf_boot_post_finish(void)
{
    while(__atomic_test_and_set(&frf_post_lock,__ATOMIC_ACQUIRE))
        __asm__ volatile("yield");
    uint64_t hz,now;
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(hz));
    __asm__ volatile("mrs %0, cntvct_el0" : "=r"(now));
    if(hz && hz<2000000000ull && frf_post_begin)
        frf_post_guest_ms=(unsigned)(((now-frf_post_begin)*1000u)/hz);
    frf_post_draw();
    __atomic_store_n(&frf_post_active,0u,__ATOMIC_RELEASE);
    __atomic_clear(&frf_post_lock,__ATOMIC_RELEASE);
}
static void frf_boot_post_stage(unsigned stage)
{
    unsigned previous=__atomic_load_n(&frf_post_stage,__ATOMIC_ACQUIRE);
    while(stage>previous &&
         !__atomic_compare_exchange_n(&frf_post_stage,&previous,stage,0,
                    __ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)){}
    frf_boot_post_devices();
}
#else
/* Keep boot stages inert in other variants. */
#endif
/* Boot-stage pixels in the top-left corner, for photo-based diagnosis
 * when no serial adapter is attached. Each square is a distinct milestone:
 * 1 splash, 2 USB released, 3 gate completed, 4 guest input armed, 5 68k jump,
 * 6 CPU1 released, 7 USB environment started, 8 USB init entry,
 * 9 USB init returned, 10 USB input ready.
 * Only written during boot before guest video takes over. */
void frf_boot_stage(unsigned stage)
{
#ifdef FRF_RELEASE_QUIET
#if defined(AGA_PISTORM) && defined(FRF_BOOT_POST) && defined(FRF_PI4_XHCI_HID)
    frf_boot_post_stage(stage);
#else
    (void)stage;
#endif
    return;
#else
    if (!framebuffer || !pitch || fb_width < 230 || fb_height < 40 ||
        stage < 1 || stage > 10) return;
    const uint32_t x0 = 6u + (stage - 1u) * 21u;
    const uint16_t color = LE16(stage <= 5 ? 0x07e0u : 0xFFE0u);
    for (uint32_t y = 6; y < 18; ++y) {
        uint16_t *row = (uint16_t *)((uintptr_t)framebuffer + pitch*y);
        for (uint32_t x = x0; x < x0 + 15u; ++x) row[x] = color;
    }
    __asm__ volatile("dsb ishst" ::: "memory");
#endif
}

void display_logo()
{
    uint16_t *fb;
    struct Size sz = get_display_size();
    uint32_t start_x, start_y;
    of_node_t *e = NULL;

    e = dt_find_node("/chosen");
    if (e)
    {
        of_property_t * prop = dt_find_property(e, "bootargs");
        if (prop)
        {
            const char *tok;
            if ((tok = find_token(prop->op_value, "logo=")))
            {
                tok += 5;

                if (strncmp(tok, "purple", 6) == 0)
                    purple = 1;
                else if (strncmp(tok, "black", 5) == 0)
                    black = 1;
            }
        }
    }

    kprintf("[BOOT] Display size is %dx%d\n", sz.width, sz.height);
    fb_width = sz.width;
    fb_height = sz.height;
    init_display(sz, (void**)&framebuffer, &pitch);
    kprintf("[BOOT] Framebuffer @ %08x\n", framebuffer);
    fb = framebuffer;
#ifdef FRF_PI4_CIRCUIT_SPLASH
    if(frf_pi4_draw_splash(framebuffer,pitch,fb_width,fb_height)){
        text_y=(fb_height-16-5)/16;
        unsigned n=strlen("EMU68AGA BARE METAL, ")+strlen(&VERSION_STRING[6]);
        text_x=fb_width/8>n+1?fb_width/8-n-1:0;
        goto frf_splash_footer;
    }
#endif

    struct EmuLogo *emu68logo = rle_decode(logo_emu68, logo_emu68_len);
    uint8_t *data = emu68logo->el_Data;
    start_x = (sz.width - emu68logo->el_Width) / 2;
    start_y = (sz.height - emu68logo->el_Height) / 2;

    kprintf("[BOOT] Logo start coordinate: %dx%d, size: %dx%d\n", start_x, start_y, emu68logo->el_Width, emu68logo->el_Height);

    /* Calculate text coordinate for version string */
    text_y = (fb_height - 16 - 5) / 16;
    text_x = (fb_width - strlen(&VERSION_STRING[6]) * 8 - 1) / 8;

#if defined(PISTORM_ANY_MODEL)
    struct EmuLogo *pistormlogo = rle_decode(logo_pistorm, logo_pistorm_len);
    start_y -= (pistormlogo->el_Height + 10) / 2;
#ifdef AGA_PISTORM
    /* a third line under the PiStorm logo; keep the whole stack centred */
    struct EmuLogo *agalogo = rle_decode(logo_aga, logo_aga_len);
    start_y -= (agalogo->el_Height + 10) / 2;
#endif
#if defined(PISTORM)
    const uint8_t pistorm_model = pistorm_get_model();
    switch(pistorm_model)
    {
        case PISTORM_MODEL_16:
            text_x -= strlen("PiStorm16, ");
            break;
        case PISTORM_MODEL_32:
            text_x -= strlen("PiStorm32lite, ");
            break;
    }
#elif defined(PISTORM_CLASSIC)
    text_x -= strlen("EMU68AGA BARE METAL, ");
#endif
#endif

    /* First clear the screen. Use color in top left corner of RLE image for that */
    {
        uint8_t gray = data[0];
        uint16_t color;

        if (purple)
        {
            gray = 240 - gray;
            int r=-330,g=-343,b=-91;
            r += (gray * 848) >> 8;
            g += (gray * 768) >> 8;
            b += (gray * 341) >> 8;

            if (r < 0) r = 0;
            if (g < 0) g = 0;
            if (b < 0) b = 0;
            if (r > 255) r = 255;
            if (g > 255) g = 255;
            if (b > 255) b = 255;
            color = (b >> 3) | ((g >> 2) << 5) | ((r >> 3) << 11);
        }
        else if (black)
        {
            gray = 0;
            color = (gray >> 3) | ((gray >> 2) << 5) | ((gray >> 3) << 11);
        }
        else
        {
            color = (gray >> 3) | ((gray >> 2) << 5) | ((gray >> 3) << 11);
        }
#ifdef AGA_PISTORM
        /* black behind the AGA-PISTORM splash whatever logo= says - the
           picture has its own colours, and CaffeineOS's logo=purple framed it
           in purple (1.110) */
        color = 0;
#endif

        for (int i=0; i < sz.width * sz.height; i++)
            fb[i] = LE16(color);
    }

    /* Then draw logos according to current settings.
       AGA-PISTORM shows one picture of its own instead of the stack of three
       tinted logos. Everything decoded above gets freed unused - a few
       microseconds once at boot, and it keeps this diff small. */
#ifdef AGA_PISTORM
    {
        /* about three quarters of the screen, in whole pixels: 1:1 it was a
           tenth of a 1080p screen */
        uint32_t sw = (sz.width * 3 / 4) / LOGO_AGA_RGB_WIDTH;
        uint32_t sh = (sz.height * 3 / 4) / LOGO_AGA_RGB_HEIGHT;
        uint32_t sc = sw < sh ? sw : sh;
        if (sc < 1) sc = 1;
        uint32_t lw = LOGO_AGA_RGB_WIDTH * sc, lh = LOGO_AGA_RGB_HEIGHT * sc;
        uint32_t lx = (sz.width > lw) ? (sz.width - lw) / 2 : 0;
        uint32_t ly = (sz.height > lh) ? (sz.height - lh) / 2 : 0;
        draw_logo_rgb(lx, ly, sc);
        tlsf_free(tlsf, emu68logo);
#if defined(PISTORM_ANY_MODEL)
        tlsf_free(tlsf, pistormlogo);
        tlsf_free(tlsf, agalogo);
#endif
    }
#else
    draw_logo(emu68logo, start_x, start_y);

    if (dt_find_property(dt_find_node("/emu68"), "ppc-enable"))
    {
        struct EmuLogo *ppclogo = rle_decode(logo_ppc, logo_ppc_len);
        draw_logo(ppclogo, start_x + emu68logo->el_Width, start_y + 49);
        tlsf_free(tlsf, ppclogo);
    }
    start_y += emu68logo->el_Height + 10;
    tlsf_free(tlsf, emu68logo);

#if defined(PISTORM_ANY_MODEL)
    draw_logo(pistormlogo, (sz.width - pistormlogo->el_Width) / 2, start_y);
    tlsf_free(tlsf, pistormlogo);
#endif
#endif
#ifdef FRF_PI4_CIRCUIT_SPLASH
frf_splash_footer:
#endif
#if defined(PISTORM_ANY_MODEL)
#if defined(PISTORM)
    switch(pistorm_model)
    {
        case PISTORM_MODEL_16:
            kprintf_pc(__putc, NULL, "PiStorm16, ");
            break;
        case PISTORM_MODEL_32:
            kprintf_pc(__putc, NULL, "PiStorm32lite, ");
            break;
    }
#elif defined(PISTORM_CLASSIC)
    kprintf_pc(__putc, NULL, "EMU68AGA BARE METAL, ");
#endif
#endif
    /* Print EMu68 version number and git sha. */
    kprintf_pc(__putc, NULL, &VERSION_STRING[6]);
    
    /* Reset test coordinates for further text printing (e.g. buptest) */
    text_x = 0;
    text_y = 0;
#if defined(AGA_PISTORM) && defined(FRF_BOOT_POST) && defined(FRF_PI4_XHCI_HID)
    __asm__ volatile("mrs %0, cntvct_el0" : "=r"(frf_post_begin));
    __atomic_store_n(&frf_post_active,1u,__ATOMIC_RELEASE);
    frf_boot_post_stage(1u);
#endif

    #if 0
extern unsigned char pistorm_get_model();
    kprintf_pc(__putc, NULL, "PiStorm model: %d\n", pistorm_get_model());
    kprintf_pc(__putc, NULL, "Firmware file: %p\n", firmware_file);
    kprintf_pc(__putc, NULL, "Firmware size: %d\n", firmware_size);
    #endif
}

uintptr_t top_of_ram;

#ifdef PISTORM_ANY_MODEL
#include "ps_protocol.h"

extern int block_c0;
#endif

// Helper function to map peripheral ranges
void map_peripheral_ranges(char *node_name, uint32_t *start_map)
{
    int is_scb = strcmp(node_name, "/scb") == 0;

    of_node_t *e = dt_find_node(node_name);
    if (!e)
        return;

    of_property_t *p = dt_find_property(e, "ranges");
    if (!p)
        return;

    uint32_t *ranges = p->op_value;
    int32_t len = p->op_length;

    int addr_cpu_len = dt_get_property_value_u32(e->on_parent, "#address-cells", 1, FALSE);
    int addr_bus_len = dt_get_property_value_u32(e, "#address-cells", 1, TRUE);
    int size_bus_len = dt_get_property_value_u32(e, "#size-cells", 1, TRUE);

    int pos_abus = addr_bus_len - 1;
    int pos_acpu = pos_abus + addr_cpu_len;
    int pos_sbus = pos_acpu + size_bus_len;

    while (len > 0)
    {
        uint32_t addr_bus, addr_cpu;
        uint32_t addr_len;

        addr_bus = BE32(ranges[pos_abus]);
        addr_cpu = BE32(ranges[pos_acpu]);
        addr_len = BE32(ranges[pos_sbus]);

        /* Ignore large identity mappings in /scb branch */
        if(is_scb && addr_bus == addr_cpu)
        {
            len -= sizeof(int32_t) * (addr_bus_len + addr_cpu_len + size_bus_len);
            ranges += addr_bus_len + addr_cpu_len + size_bus_len;
            continue;
        }

        mmu_map(addr_cpu, *start_map << 21, addr_len,
                MMU_ACCESS | MMU_ALLOW_EL0 | MMU_ATTR_DEVICE, 0);

        kprintf("bus: %08x, cpu: %08x, len: %08x\n", addr_bus, addr_cpu, addr_len);

        ranges[pos_acpu] = BE32(*start_map << 21);

        if (addr_bus == 0x40000000) {
            extern uintptr_t local_intc_base;
            local_intc_base = *start_map << 21;
        }

        // Round up length to nearest 2 MiB and calculate addend for next mapping
        uint32_t addend = (addr_len + (1 << 21) - 1) >> 21;
        
        *start_map += addend;

        len -= sizeof(int32_t) * (addr_bus_len + addr_cpu_len + size_bus_len);
        ranges += addr_bus_len + addr_cpu_len + size_bus_len;
    }
}

/* Helper to clamp and map PCIe MMIO window and publish DT properties */
static void map_pcie_mmio_window(uint32_t *start_map)
{
    /* Resolve PCIe node via alias pcie0 */
    of_node_t *pcie = NULL;
    of_node_t *aliases = dt_find_node("/aliases");
    if (aliases)
    {
        of_property_t *ap = dt_find_property(aliases, "pcie0");
        if (ap && ap->op_value && ap->op_length > 0)
        {
            pcie = dt_find_node((char *)ap->op_value);
        }
    }

    if (!pcie)
    {
        kprintf("[PCIE] No PCIe node, skipping\n");
        return;
    }

    of_property_t *rp = dt_find_property(pcie, "ranges");
    if (!rp)
    {
        kprintf("[PCIE] FATAL: Unable to find PCIe ranges property\n");
        return;
    }

    uint32_t *ranges = (uint32_t *)rp->op_value;
    int len = rp->op_length;

    int addr_cpu_len = dt_get_property_value_u32(pcie->on_parent, "#address-cells", 2, FALSE);
    int addr_bus_len = dt_get_property_value_u32(pcie, "#address-cells", 3, TRUE);
    int size_bus_len = dt_get_property_value_u32(pcie, "#size-cells", 2, TRUE);

    while (len > 0)
    {
        /* Decode the child (PCI) address space code from the first cell */
        uint32_t space_code = BE32(ranges[0]);
        int is_mem32 = ((space_code & 0x03000000u) == 0x02000000u);
        int is_prefetch = ((space_code & 0x40000000u) != 0);
        kprintf("[PCIE] space_code=%08x mem32=%d prefetch=%d\n", space_code, is_mem32, is_prefetch);

        if (is_mem32 && !is_prefetch)
        {
            uint64_t phys;
            if (addr_cpu_len >= 2)
            {
                phys = BE32(ranges[addr_bus_len + addr_cpu_len - 2]);
                phys = (phys << 32) | BE32(ranges[addr_bus_len + addr_cpu_len - 1]);
            } else if (addr_cpu_len == 1) {
                phys = BE32(ranges[addr_bus_len + addr_cpu_len - 1]);
            } else {
                kprintf("[PCIE] Unsupported addr_cpu_len %d in PCIe ranges\n", addr_cpu_len);
                break;
            }

            /* Clamp size to 64 MiB */
            const uint32_t map_size = 0x04000000u;
            if (size_bus_len >= 2) {
                ranges[addr_bus_len + addr_cpu_len + size_bus_len - 2] = 0;
            }
            ranges[addr_bus_len + addr_cpu_len + size_bus_len - 1] = BE32(map_size);

            /* Map into low virtual 0xF2xxxxxx area - it must fit below 0xff00xxxx which is Zorro3 config space */
            if (*start_map + (map_size >> 21) >= 0xff0 / 2)
            {
                kprintf("[PCIE] FATAL: Out of low-virt address space for PCIe MMIO!\n");
                break;
            }

            uintptr_t virt = (uintptr_t)(*start_map << 21);
            *start_map += map_size >> 21;
            kprintf("[PCIE] Next low-virt addr: %08x\n", (*start_map) << 21);

            mmu_map(phys, virt, (uintptr_t)map_size,
                    MMU_ACCESS | MMU_ALLOW_EL0 | MMU_ATTR_DEVICE, 0);

            kprintf("[PCIE] MMIO: phys=%08x%08x virt=%08x size=%08x\n",
                    (uint32_t)(phys >> 32), (uint32_t)phys, (uint32_t)virt, (uint32_t)map_size);

            /* Expose phys/virt/size as emu68-specific properties for the guest */
            uint32_t buf64[2];
            buf64[0] = BE32((uint32_t)(phys >> 32));
            buf64[1] = BE32((uint32_t)(phys & 0xffffffffu));
            dt_add_property(pcie, "emu68,pci-mmio-phys", buf64, sizeof(buf64));

            buf64[0] = BE32(virt);
            dt_add_property(pcie, "emu68,pci-mmio-virt", buf64, sizeof(buf64[0]));

            buf64[0] = BE32(map_size);
            dt_add_property(pcie, "emu68,pci-mmio-size", buf64, sizeof(buf64[0]));

            /* Only adjust/map the first non-prefetchable mem32 window */
            break;
        }

        len -= sizeof(int32_t) * (addr_bus_len + addr_cpu_len + size_bus_len);
        ranges += addr_bus_len + addr_cpu_len + size_bus_len;
    }
}

void platform_init()
{
    uint32_t start_map = 0xf20 / 2;

    /*
        Prepare mapping for peripherals. Use and update the data from device tree here
        All peripherals are mapped in the lower 4G address space so that they can be
        accessed from m68k.
    */
    map_peripheral_ranges("/soc", &start_map);
    map_peripheral_ranges("/scb", &start_map);

    /* 
        Map PCIe MMIO window if PCIe is present.
        Reduces the window size to 64 MiB to fit into the low-virt area.
        Exposes the phys/virt/size as emu68,pci-mmio-phys/virt/size properties.
        The mapping in ranges remains using physical address.
        The PCIe driver needs both the physical and virtual address.
    */
    map_pcie_mmio_window(&start_map);
}

#if defined(FRF_WIFI_GUEST_COMPAT)
extern void frf_wifi_guest_compat(void);
#endif
#if defined(FRF_WIFI_HW_PROBE)
extern void frf_wifi_hw_probe(void);
#endif
#if defined(FRF_WIFI_SD1_ENUM)
extern void frf_wifi_sd1_identify(void);
static int frf_wifi_opted_in(void)
{
    of_node_t *node=dt_find_node("/chosen");
    of_property_t *prop=node?dt_find_property(node,"bootargs"):0;
    const char opt[]="frf_armwifi=1";
    if(!prop || !prop->op_value) return 0;
    const char *p=(const char*)prop->op_value;
    for(unsigned i=0;i+sizeof(opt)-1 <= prop->op_length;i++)
       if(!memcmp(p+i,opt,sizeof(opt)-1)) return 1;
    return 0;
}
#endif

void platform_post_init()
{
    void *base_vcmem;
    uint32_t size_vcmem;

    kprintf("[BOOT] Platform post init\n");

    if (get_max_clock_rate(3) != get_clock_rate(3)) {
        kprintf("[BOOT] Changing ARM clock from %d MHz to %d MHz\n", get_clock_rate(3)/1000000, get_max_clock_rate(3)/1000000);
        set_clock_rate(3, get_max_clock_rate(3));
    }
    kprintf("[BOOT] ARM Clock at %d MHz\n", get_clock_rate(3) / 1000000);  
    kprintf("[BOOT] CORE Clock at %d MHz\n", get_clock_rate(4) / 1000000);

    get_vc_memory(&base_vcmem, &size_vcmem);
    kprintf("[BOOT] VC4 memory: %p-%p\n", (intptr_t)base_vcmem, (intptr_t)base_vcmem + size_vcmem - 1);

    if (base_vcmem && size_vcmem)
    {
        mmu_map((uintptr_t)base_vcmem, (uintptr_t)base_vcmem, size_vcmem,
                MMU_ACCESS | MMU_ISHARE | MMU_ALLOW_EL0 | MMU_ATTR_WRITETHROUGH, 0);
    }

    display_logo();
#if defined(FRF_WIFI_GUEST_COMPAT)
    frf_wifi_guest_compat();
#endif
#if defined(FRF_WIFI_HW_PROBE)
    frf_wifi_hw_probe();
#endif
#if defined(FRF_WIFI_SD1_ENUM)
    if(frf_wifi_opted_in())
        frf_wifi_sd1_identify();
    else
        kprintf("[FRFNET] ARM SD1 hardware initialization DISABLED. Add frf_armwifi=1 to bootargs for experimental test.\n");
#endif
    frf_boot_stage(1);

#ifdef PISTORM_ANY_MODEL
#ifndef FRF_VIRTUAL_AGA

#if defined(PISTORM_CLASSIC)
    int usercode = 0;

    if (firmware_file && firmware_size) {
        kprintf("[BOOT] Flashing CPLD firmware...\n");
        ps_cpld_load(firmware_file, firmware_size, 1, 0);
    }
    usercode =ps_cpld_load(firmware_file, firmware_size, 0, 0);

    (void)usercode; //suppress warning for now...for later inclusion in DT
#endif

    kprintf("[BOOT] sending RESET signal to Amiga\n");
    ps_pulse_reset();

    block_c0 = 0;

    ps_write_8_int(0xde1000, 0);
    if (ps_read_8_int(0xde1000) & 0x80)
    {
        if (ps_read_8_int(0xde1000) & 0x80)
        {
            if (!(ps_read_8_int(0xde1000) & 0x80))
            {
                if (ps_read_8_int(0xde1000) & 0x80)
                {
                    kprintf("[BOOT] Gayle appears to be present\n");
                    block_c0 = 1;
                }
            }
        }
    }

    if (block_c0 == 0)
    {
        kprintf("[BOOT] Gayle not detected\n");
    }

    of_node_t *e = dt_find_node("/emu68");
    if (e)
    {
        if (dt_find_property(e, "beamcon0-pal-clear")) {
            ps_write_16_int(0xdff1dc, 0x00);
        }
        else if (dt_find_property(e, "beamcon0-pal-set")) {
            ps_write_16_int(0xdff1dc, 0x20);
        }
    }

#else
    kprintf("[BOOT] FRF virtual AGA: skipped physical PiStorm reset/CPLD/Gayle startup\n");
    block_c0 = 0;
#endif
#endif

    //*(volatile uint32_t *)0xf3000034 = LE32((7680000) | 0x30000000);
}

#if defined(__BCM2708A0__)
   #define UNICAM_CTRL    0x000
   #define UNICAM_STA     0x004
   #define UNICAM_ANA     0x008
   #define UNICAM_PRI     0x00c
   #define UNICAM_CLK     0x010
   #define UNICAM_DAT0    0x014
   #define UNICAM_DAT1    0x018
   #define UNICAM_DAT2    0x01c
   #define UNICAM_DAT3    0x020
   #define UNICAM_CMP0    0x024
   #define UNICAM_CMP1    0x028
   #define UNICAM_CAP0    0x02c
   #define UNICAM_CAP1    0x030
   #define UNICAM_DBG0    0x0f0
   #define UNICAM_DBG1    0x0f4
   #define UNICAM_DBG2    0x0f8
   #define UNICAM_ICTL    0x100
   #define UNICAM_ISTA    0x104
   #define UNICAM_IDI     0x108
   #define UNICAM_IPIPE   0x10c
   #define UNICAM_IBSA    0x110
   #define UNICAM_IBEA    0x114
   #define UNICAM_IBLS    0x118
   #define UNICAM_IBWP    0x11c
   #define UNICAM_IHWIN   0x120
   #define UNICAM_IHSTA   0x124
   #define UNICAM_IVWIN   0x128
   #define UNICAM_IVSTA   0x12c
   #define UNICAM_DCS     0x200
   #define UNICAM_DBSA    0x204
   #define UNICAM_DBEA    0x208
   #define UNICAM_DBWP    0x20c
#else
   #define UNICAM_CTRL    0x000
   #define UNICAM_STA     0x004
   #define UNICAM_ANA     0x008
   #define UNICAM_PRI     0x00c
   #define UNICAM_CLK     0x010
   #define UNICAM_CLT     0x014
   #define UNICAM_DAT0    0x018
   #define UNICAM_DAT1    0x01c
   #define UNICAM_DAT2    0x020
   #define UNICAM_DAT3    0x024
   #define UNICAM_DLT     0x028
   #define UNICAM_CMP0    0x02c
   #define UNICAM_CMP1    0x030
   #define UNICAM_CAP0    0x034
   #define UNICAM_CAP1    0x038
   #define UNICAM_ICTL    0x100
   #define UNICAM_ISTA    0x104
   #define UNICAM_IDI0    0x108
   #define UNICAM_IPIPE   0x10c
   #define UNICAM_IBSA0   0x110
   #define UNICAM_IBEA0   0x114
   #define UNICAM_IBLS    0x118
   #define UNICAM_IBWP    0x11c
   #define UNICAM_IHWIN   0x120
   #define UNICAM_IHSTA   0x124
   #define UNICAM_IVWIN   0x128
   #define UNICAM_IVSTA   0x12c
   #define UNICAM_ICC     0x130
   #define UNICAM_ICS     0x134
   #define UNICAM_IDC     0x138
   #define UNICAM_IDPO    0x13c
   #define UNICAM_IDCA    0x140
   #define UNICAM_IDCD    0x144
   #define UNICAM_IDS     0x148
   #define UNICAM_DCS     0x200
   #define UNICAM_DBSA0   0x204
   #define UNICAM_DBEA0   0x208
   #define UNICAM_DBWP    0x20c
   #define UNICAM_DBCTL   0x300
   #define UNICAM_IBSA1   0x304
   #define UNICAM_IBEA1   0x308
   #define UNICAM_IDI1    0x30c
   #define UNICAM_DBSA1   0x310
   #define UNICAM_DBEA1   0x314
   #define UNICAM_MISC    0x400
#endif

/*
 * The following bitmasks are from the kernel released by Broadcom
 * for Android - https://android.googlesource.com/kernel/bcm/
 * The Rhea, Hawaii, and Java chips all contain the same VideoCore4
 * Unicam block as BCM2835, as defined in eg
 * arch/arm/mach-rhea/include/mach/rdb_A0/brcm_rdb_cam.h and similar.
 * Values reworked to use the kernel BIT and GENMASK macros.
 *
 * Some of the bit mnenomics have been amended to match the datasheet.
 */
/* UNICAM_CTRL Register */
#define UNICAM_CPE BIT(0)
#define UNICAM_MEM BIT(1)
#define UNICAM_CPR BIT(2)
#define UNICAM_CPM_MASK GENMASK(3, 3)
#define UNICAM_CPM_CSI2 0
#define UNICAM_CPM_CCP2 1
#define UNICAM_SOE BIT(4)
#define UNICAM_DCM_MASK GENMASK(5, 5)
#define UNICAM_DCM_STROBE 0
#define UNICAM_DCM_DATA 1
#define UNICAM_SLS BIT(6)
#define UNICAM_PFT_MASK GENMASK(11, 8)
#define UNICAM_OET_MASK GENMASK(20, 12)

/* UNICAM_STA Register */
#define UNICAM_SYN BIT(0)
#define UNICAM_CS BIT(1)
#define UNICAM_SBE BIT(2)
#define UNICAM_PBE BIT(3)
#define UNICAM_HOE BIT(4)
#define UNICAM_PLE BIT(5)
#define UNICAM_SSC BIT(6)
#define UNICAM_CRCE BIT(7)
#define UNICAM_OES BIT(8)
#define UNICAM_IFO BIT(9)
#define UNICAM_OFO BIT(10)
#define UNICAM_BFO BIT(11)
#define UNICAM_DL BIT(12)
#define UNICAM_PS BIT(13)
#define UNICAM_IS BIT(14)
#define UNICAM_PI0 BIT(15)
#define UNICAM_PI1 BIT(16)
#define UNICAM_FSI_S BIT(17)
#define UNICAM_FEI_S BIT(18)
#define UNICAM_LCI_S BIT(19)
#define UNICAM_BUF0_RDY BIT(20)
#define UNICAM_BUF0_NO BIT(21)
#define UNICAM_BUF1_RDY BIT(22)
#define UNICAM_BUF1_NO BIT(23)
#define UNICAM_DI BIT(24)

#define UNICAM_STA_MASK_ALL                                                    \
  (UNICAM_DL + UNICAM_SBE + UNICAM_PBE + UNICAM_HOE + UNICAM_PLE +             \
   UNICAM_SSC + UNICAM_CRCE + UNICAM_IFO + UNICAM_OFO + UNICAM_PS +            \
   UNICAM_PI0 + UNICAM_PI1)

/* UNICAM_ANA Register */
#define UNICAM_APD BIT(0)
#define UNICAM_BPD BIT(1)
#define UNICAM_AR BIT(2)
#define UNICAM_DDL BIT(3)
#define UNICAM_CTATADJ_MASK GENMASK(7, 4)
#define UNICAM_PTATADJ_MASK GENMASK(11, 8)

/* UNICAM_PRI Register */
#define UNICAM_PE BIT(0)
#define UNICAM_PT_MASK GENMASK(2, 1)
#define UNICAM_NP_MASK GENMASK(7, 4)
#define UNICAM_PP_MASK GENMASK(11, 8)
#define UNICAM_BS_MASK GENMASK(15, 12)
#define UNICAM_BL_MASK GENMASK(17, 16)

/* UNICAM_CLK Register */
#define UNICAM_CLE BIT(0)
#define UNICAM_CLPD BIT(1)
#define UNICAM_CLLPE BIT(2)
#define UNICAM_CLHSE BIT(3)
#define UNICAM_CLTRE BIT(4)
#define UNICAM_CLAC_MASK GENMASK(8, 5)
#define UNICAM_CLSTE BIT(29)

/* UNICAM_CLT Register */
#define UNICAM_CLT1_MASK GENMASK(7, 0)
#define UNICAM_CLT2_MASK GENMASK(15, 8)

/* UNICAM_DATn Registers */
#define UNICAM_DLE BIT(0)
#define UNICAM_DLPD BIT(1)
#define UNICAM_DLLPE BIT(2)
#define UNICAM_DLHSE BIT(3)
#define UNICAM_DLTRE BIT(4)
#define UNICAM_DLSM BIT(5)
#define UNICAM_DLFO BIT(28)
#define UNICAM_DLSTE BIT(29)

#define UNICAM_DAT_MASK_ALL (UNICAM_DLSTE + UNICAM_DLFO)

/* UNICAM_DLT Register */
#define UNICAM_DLT1_MASK GENMASK(7, 0)
#define UNICAM_DLT2_MASK GENMASK(15, 8)
#define UNICAM_DLT3_MASK GENMASK(23, 16)

/* UNICAM_ICTL Register */
#define UNICAM_FSIE BIT(0)
#define UNICAM_FEIE BIT(1)
#define UNICAM_IBOB BIT(2)
#define UNICAM_FCM BIT(3)
#define UNICAM_TFC BIT(4)
#define UNICAM_LIP_MASK GENMASK(6, 5)
#define UNICAM_LCIE_MASK GENMASK(28, 16)

/* UNICAM_IDI0/1 Register */
#define UNICAM_ID0_MASK GENMASK(7, 0)
#define UNICAM_ID1_MASK GENMASK(15, 8)
#define UNICAM_ID2_MASK GENMASK(23, 16)
#define UNICAM_ID3_MASK GENMASK(31, 24)

/* UNICAM_ISTA Register */
#define UNICAM_FSI BIT(0)
#define UNICAM_FEI BIT(1)
#define UNICAM_LCI BIT(2)

#define UNICAM_ISTA_MASK_ALL (UNICAM_FSI + UNICAM_FEI + UNICAM_LCI)

/* UNICAM_IPIPE Register */
#define UNICAM_PUM_MASK GENMASK(2, 0)
/* Unpacking modes */
#define UNICAM_PUM_NONE 0
#define UNICAM_PUM_UNPACK6 1
#define UNICAM_PUM_UNPACK7 2
#define UNICAM_PUM_UNPACK8 3
#define UNICAM_PUM_UNPACK10 4
#define UNICAM_PUM_UNPACK12 5
#define UNICAM_PUM_UNPACK14 6
#define UNICAM_PUM_UNPACK16 7
#define UNICAM_DDM_MASK GENMASK(6, 3)
#define UNICAM_PPM_MASK GENMASK(9, 7)
/* Packing modes */
#define UNICAM_PPM_NONE 0
#define UNICAM_PPM_PACK8 1
#define UNICAM_PPM_PACK10 2
#define UNICAM_PPM_PACK12 3
#define UNICAM_PPM_PACK14 4
#define UNICAM_PPM_PACK16 5
#define UNICAM_DEM_MASK GENMASK(11, 10)
#define UNICAM_DEBL_MASK GENMASK(14, 12)
#define UNICAM_ICM_MASK GENMASK(16, 15)
#define UNICAM_IDM_MASK GENMASK(17, 17)

/* UNICAM_ICC Register */
#define UNICAM_ICFL_MASK GENMASK(4, 0)
#define UNICAM_ICFH_MASK GENMASK(9, 5)
#define UNICAM_ICST_MASK GENMASK(12, 10)
#define UNICAM_ICLT_MASK GENMASK(15, 13)
#define UNICAM_ICLL_MASK GENMASK(31, 16)

/* UNICAM_DCS Register */
#define UNICAM_DIE BIT(0)
#define UNICAM_DIM BIT(1)
#define UNICAM_DBOB BIT(3)
#define UNICAM_FDE BIT(4)
#define UNICAM_LDP BIT(5)
#define UNICAM_EDL_MASK GENMASK(15, 8)

/* UNICAM_DBCTL Register */
#define UNICAM_DBEN BIT(0)
#define UNICAM_BUF0_IE BIT(1)
#define UNICAM_BUF1_IE BIT(2)

/* UNICAM_CMP[0,1] register */
#define UNICAM_PCE BIT(31)
#define UNICAM_GI BIT(9)
#define UNICAM_CPH BIT(8)
#define UNICAM_PCVC_MASK GENMASK(7, 6)
#define UNICAM_PCDT_MASK GENMASK(5, 0)

/* UNICAM_MISC register */
#define UNICAM_FL0 BIT(6)
#define UNICAM_FL1 BIT(9)


#define BIT(n) (UINT32_C(1) << (n))
#define u32 uint32_t
#define AARCH 32
#define GENMASK(h, l) ((~0 - (1 << (l)) + 1) & (~0 >> (AARCH - 1 - (h))))

#define ARM_IO_BASE (uintptr_t)0xf2000000
#define ARM_CSI0_BASE (ARM_IO_BASE + 0x800000)
#define ARM_CSI0_END (ARM_CSI0_BASE + 0x7FF)
#define ARM_CSI0_CLKGATE (ARM_IO_BASE + 0x802000) // 4 bytes
#define ARM_CSI1_BASE (ARM_IO_BASE + 0x801000)
#define ARM_CSI1_END (ARM_CSI1_BASE + 0x7FF)
#define ARM_CSI1_CLKGATE (ARM_IO_BASE + 0x802004) // 4 bytes
#define ARM_CM_BASE (ARM_IO_BASE + 0x101000)
#define ARM_CM_CAM0CTL (ARM_CM_BASE + 0x40)
#define ARM_CM_CAM0DIV (ARM_CM_BASE + 0x44)
#define ARM_CM_CAM1CTL (ARM_CM_BASE + 0x48)
#define ARM_CM_CAM1DIV (ARM_CM_BASE + 0x4C)
#define ARM_CM_PASSWD (0x5A << 24)

static void usleep(uint64_t delta)
{
    volatile struct
    {
        uint32_t LO;
        uint32_t HI;
    } *CLOCK = (volatile void *)0xf2003004;

    uint64_t hi = CLOCK->HI;
    uint64_t lo = CLOCK->LO;
    uint64_t t1, t2;

    if (unlikely(hi != CLOCK->HI))
    {
        hi = CLOCK->HI;
        lo = CLOCK->LO;
    }

    t1 = LE64(hi) | LE32(lo);
    t1 += delta;
    t2 = 0;

    do
    {
        hi = CLOCK->HI;
        lo = CLOCK->LO;
        if (unlikely(hi != CLOCK->HI))
        {
            hi = CLOCK->HI;
            lo = CLOCK->LO;
        }
        t2 = LE64(hi) | LE32(lo);
    } while (t2 < t1);
}

void setup_csiclk()
{
    *(volatile uint32_t *)(ARM_CM_CAM1CTL) = LE32(ARM_CM_PASSWD | (1 << 5));
    usleep(100);
    while ((*(volatile uint32_t *)(ARM_CM_CAM1CTL)) & LE32(1 << 7)) {}
    usleep(100);
    *(volatile uint32_t *)(ARM_CM_CAM1DIV) =
        LE32(ARM_CM_PASSWD | (4 << 12)); // divider , 12=100MHz on pi3 ??
    usleep(100);
    *(volatile uint32_t *)(ARM_CM_CAM1CTL) =
        LE32(ARM_CM_PASSWD | 6 | (1 << 4)); // pll? 6=plld, 5=pllc
    usleep(100);
    while (((*(volatile uint32_t *)(ARM_CM_CAM1CTL)) & LE32(1 << 7)) == 0) {}
    usleep(100);
}

void ClockWrite(uint32_t nValue)
{
    *(volatile uint32_t *)(ARM_CSI1_CLKGATE) = LE32(ARM_CM_PASSWD | nValue);
}


void SetField(uint32_t *pValue, uint32_t nValue, uint32_t nMask)
{
    uint32_t nTempMask = nMask;
    while (!(nTempMask & 1)) {
        nValue <<= 1;
        nTempMask >>= 1;
    }

    *pValue = (*pValue & ~nMask) | nValue;
}

uint32_t ReadReg(uint32_t nOffset)
{
    uint32_t temp;
    temp = LE32(*(volatile uint32_t *)(ARM_CSI1_BASE + nOffset));

    return temp;
}

void WriteReg(uint32_t nOffset, uint32_t nValue)
{
    *(volatile uint32_t *)(ARM_CSI1_BASE + nOffset) = LE32(nValue);
}

void WriteRegField(uint32_t nOffset, uint32_t nValue, uint32_t nMask)
{
    uint32_t nBuffer = ReadReg(nOffset);
    SetField(&nBuffer, nValue, nMask);
    WriteReg(nOffset, nBuffer);
}


void unicam_run(uintptr_t address , uint8_t lanes, uint8_t datatype, uint32_t width , uint32_t height , uint8_t bbp)
{
    //enable power domain
    enable_unicam_domain();

    //enable to clock to unicam
    setup_csiclk();

    // Enable lane clocks (2 lanes)
    ClockWrite(0b010101);

    // Basic init
    WriteReg(UNICAM_CTRL, UNICAM_MEM);

    // Enable analogue control, and leave in reset.
    uint32_t nValue = UNICAM_AR;
    SetField(&nValue, 7, UNICAM_CTATADJ_MASK);
    SetField(&nValue, 7, UNICAM_PTATADJ_MASK);
    WriteReg(UNICAM_ANA, nValue);

    usleep(1000);

    // Come out of reset
    WriteRegField(UNICAM_ANA, 0, UNICAM_AR);

    // Peripheral reset
    WriteRegField(UNICAM_CTRL, 1, UNICAM_CPR);
    WriteRegField(UNICAM_CTRL, 0, UNICAM_CPR);

    WriteRegField(UNICAM_CTRL, 0, UNICAM_CPE);

    // Enable Rx control (CSI2 DPHY)
    nValue = ReadReg(UNICAM_CTRL);
    SetField(&nValue, UNICAM_CPM_CSI2, UNICAM_CPM_MASK);
    SetField(&nValue, UNICAM_DCM_STROBE, UNICAM_DCM_MASK);

    // Packet framer timeout
    SetField(&nValue, 0xf, UNICAM_PFT_MASK);
    SetField(&nValue, 128, UNICAM_OET_MASK);
    WriteReg(UNICAM_CTRL, nValue);

    WriteReg(UNICAM_IHWIN, 0);
    WriteReg(UNICAM_IVWIN, 0);

    // AXI bus access QoS setup
    nValue = ReadReg(UNICAM_PRI);
    SetField(&nValue, 0, UNICAM_BL_MASK);
    SetField(&nValue, 0, UNICAM_BS_MASK);
    SetField(&nValue, 0xe, UNICAM_PP_MASK);
    SetField(&nValue, 8, UNICAM_NP_MASK);
    SetField(&nValue, 2, UNICAM_PT_MASK);
    SetField(&nValue, 1, UNICAM_PE);
    WriteReg(UNICAM_PRI, nValue);

    WriteRegField(UNICAM_ANA, 0, UNICAM_DDL);

    uint32_t nLineIntFreq = height >> 2;
    nValue = UNICAM_FSIE | UNICAM_FEIE | UNICAM_IBOB;
    SetField(&nValue, nLineIntFreq >= 128 ? nLineIntFreq : 128, UNICAM_LCIE_MASK);
    WriteReg(UNICAM_ICTL, nValue);
    WriteReg(UNICAM_STA, UNICAM_STA_MASK_ALL);
    WriteReg(UNICAM_ISTA, UNICAM_ISTA_MASK_ALL);

    WriteRegField(UNICAM_CLT, 2, UNICAM_CLT1_MASK); // tclk_term_en
    WriteRegField(UNICAM_CLT, 6, UNICAM_CLT2_MASK); // tclk_settle
    WriteRegField(UNICAM_DLT, 2, UNICAM_DLT1_MASK); // td_term_en
    WriteRegField(UNICAM_DLT, 6, UNICAM_DLT2_MASK); // ths_settle
    WriteRegField(UNICAM_DLT, 0, UNICAM_DLT3_MASK); // trx_enable

    WriteRegField(UNICAM_CTRL, 0, UNICAM_SOE);

    // Packet compare setup - required to avoid missing frame ends
    nValue = 0;
    SetField(&nValue, 1, UNICAM_PCE);
    SetField(&nValue, 1, UNICAM_GI);
    SetField(&nValue, 1, UNICAM_CPH);
    SetField(&nValue, 0, UNICAM_PCVC_MASK);
    SetField(&nValue, 1, UNICAM_PCDT_MASK);
    WriteReg(UNICAM_CMP0, nValue);

    // Enable clock lane and set up terminations (CSI2 DPHY, non-continous clock)
    nValue = 0;
    SetField(&nValue, 1, UNICAM_CLE);
    SetField(&nValue, 1, UNICAM_CLLPE);
    WriteReg(UNICAM_CLK, nValue);

    // Enable required data lanes with appropriate terminations.
    // The same value needs to be written to UNICAM_DATn registers for
    // the active lanes, and 0 for inactive ones.
    // (CSI2 DPHY, non-continous clock, 2 data lanes)
    nValue = 0;
    SetField(&nValue, 1, UNICAM_DLE);
    SetField(&nValue, 1, UNICAM_DLLPE);
    WriteReg(UNICAM_DAT0, nValue);
    if (lanes == 1)
        WriteReg(UNICAM_DAT1, 0);
    if (lanes == 2)
        WriteReg(UNICAM_DAT1, nValue);

    WriteReg(UNICAM_IBLS, width*(bbp/8));

    // Write DMA buffer address

    WriteReg(UNICAM_IBSA0, ((u32)(address) & ~0xC0000000) | 0xC0000000);
    WriteReg(UNICAM_IBEA0,
            ((uint32_t)(address + (width * height * (bbp/8))) & ~0xC0000000) | 0xC0000000);

    // Set packing configuration
    uint32_t nUnPack = UNICAM_PUM_NONE;
    uint32_t nPack = UNICAM_PPM_NONE;

    nValue = 0;
    SetField(&nValue, nUnPack, UNICAM_PUM_MASK);
    SetField(&nValue, nPack, UNICAM_PPM_MASK);
    WriteReg(UNICAM_IPIPE, nValue);

    // CSI2 mode, hardcode VC 0 for now.
    WriteReg(UNICAM_IDI0, (0 << 6) | datatype);

    nValue = ReadReg(UNICAM_MISC);
    SetField(&nValue, 1, UNICAM_FL0);
    SetField(&nValue, 1, UNICAM_FL1);
    WriteReg(UNICAM_MISC, nValue);

    // Clear ED setup
    WriteReg(UNICAM_DCS, 0);

    // Enable peripheral
    WriteRegField(UNICAM_CTRL, 1, UNICAM_CPE);

    // Load image pointers
    WriteRegField(UNICAM_ICTL, 1, UNICAM_LIP_MASK);
}

#define UNICAM_MODE     0x22
#define UNICAM_WIDTH    720
#define UNICAM_HEIGHT   576
#define UNICAM_BPP      16

/* 
    Report stealth mode - in normal cases add a text on the screen, unless user requested 
    framethrower support during boot. In that case, set the framethrower output.
*/
void platform_report_stealth()
{
    int unicam_initialized = 0;
    of_property_t *prop = dt_find_property(dt_find_node("/emu68/unicam"), "status");

    if (prop && strcmp(prop->op_value, "okay") == 0)
    {
        struct Size sz = { 720, 576 };
        void *framebuffer = NULL;
        uint32_t pitch = 0;

        init_display(sz, &framebuffer, &pitch);

        setup_csiclk();
        unicam_run((uintptr_t)framebuffer, 1, UNICAM_MODE, 720, 576, UNICAM_BPP);
        
        unicam_initialized = 1;
    }

    if (!unicam_initialized)
    {
        struct Size sz = get_display_size();
        uint32_t last_x = text_x;
        uint32_t last_y = text_y;

        /* Get the logo height for stealth mode. Assume PiStorm */
        uint32_t logo_h = 10;
        logo_h += (logo_emu68[2] << 8) + logo_emu68[3];
        logo_h += logo_pistorm[2] << 8 | logo_pistorm[3];

        uint32_t start_y = (sz.height + logo_h) / 2;
        
        text_y = start_y / 16;
        text_x = (sz.width - 20 * 8) / 16;

        kprintf_pc(__putc, NULL, "!!! STEALTH MODE !!!");

        text_x = last_x;
        text_y = last_y;
    }
}
