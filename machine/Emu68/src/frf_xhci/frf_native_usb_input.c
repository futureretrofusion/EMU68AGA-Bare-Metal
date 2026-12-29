#include "frf_native_usb_input.h"
#include <stdint.h>
extern void frf_vcia_keyboard_raw(uint8_t raw);
extern void aga_virtual_mouse_update(int dx, int dy, unsigned buttons);
extern void aga_virtual_joy_set(int port, uint16_t joydat, int fire);
extern void aga_virtual_pad_buttons(int port,uint32_t buttons);
/* Trace actual decoded USB HID button bits across ARM->Amiga boundary.
 * These values are diagnostics only, no extra input mapping. */
volatile uint32_t frf_r127_legacy_decoded_buttons;
volatile uint32_t frf_r127_legacy_native_buttons;
volatile uint32_t frf_r127_legacy_input_updates;

volatile uint32_t frf_native_usb_key_reports;
volatile uint32_t frf_native_usb_key_events;
volatile uint32_t frf_native_usb_mouse_reports;
volatile uint32_t frf_native_usb_pad_reports;
/* Pi4 ARM host-only hard-reset shortcut: LShift + either Ctrl + F11.
 * CPU1's keyboard parser sets the flag, CPU1 USB worker executes
 * aga_reboot(0) outside the HID report callback. */
volatile uint32_t frf_native_usb_arm_reset_pending;
volatile uint32_t frf_native_usb_pad_resync_pending;
volatile uint32_t frf_native_usb_arm_reset_count;
/* The keyboard goes through the same code as on the Pi 3 (frf_usb/native/
 * frf_native_keyboard.c), so every hotkey is the same on both. */
#include "../frf_usb/native/frf_native_keyboard.h"
static struct frf_native_keyboard keyboard;
static void key_emit(void *ctx,uint8_t raw)
{
    (void)ctx;
    frf_vcia_keyboard_raw(raw);
    __atomic_add_fetch(&frf_native_usb_key_events,1u,__ATOMIC_RELAXED);
}
void frf_native_usb_keyboard_report(const uint8_t report[8])
{
    static uint8_t f10_held;
    if(!report)return;
    uint8_t r[8]; int f10=0;
    for(unsigned i=0;i<8u;i++){ r[i]=report[i]; if(i>=2u && r[i]==0x43u)f10=1; }
    /* Ctrl+Alt+F10 wakes the gamepads up again; the Amiga does not see that F10 */
    if(f10 && !f10_held && (r[0]&0x11u) && (r[0]&0x44u)){
        f10_held=2;
        __atomic_store_n(&frf_native_usb_pad_resync_pending,1u,__ATOMIC_RELEASE);
    }else if(!f10)f10_held=0;
    else if(!f10_held)f10_held=1;
    if(f10_held==2u)for(unsigned i=2;i<8u;i++)if(r[i]==0x43u)r[i]=0;
    frf_native_keyboard_report(&keyboard,r,key_emit,0);
    if(frf_native_keyboard_take_reboot(&keyboard)){
        __atomic_add_fetch(&frf_native_usb_arm_reset_count,1u,__ATOMIC_RELAXED);
        __atomic_store_n(&frf_native_usb_arm_reset_pending,1u,__ATOMIC_RELEASE);
    }
    __atomic_add_fetch(&frf_native_usb_key_reports,1u,__ATOMIC_RELAXED);
}
void frf_native_usb_keyboard_stats(uint32_t out[5])
{
    uint32_t held=0;
    if(!out)return;
    for(unsigned i=0;i<6u;i++)if(keyboard.keys[i]>=4u)++held;
    out[0]=keyboard.reports; out[1]=keyboard.transitions; out[2]=keyboard.modifiers; out[3]=held; out[4]=keyboard.host_reboot_pending;
}
/* HID report-mode mouse (USB interface protocol 2). Boot protocol is
   deliberately kept for devices without a usable wheel-bearing report.
   All bit offsets refer to the full report, including a report ID when
   present. Handles nested Pointer collections, constant padding,
   button usages 1..3, signed X/Y and signed wheel up to 16 bits. */
struct R144MouseField {
    unsigned bit,size,valid;
    int32_t logical_min;
};
struct R144MouseLayout {
    unsigned valid,id,has_id;
    struct R144MouseField button[3],x,y,wheel;
};
static struct R144MouseLayout r144_mouse[8];
static uint32_t r144_bits(const uint8_t *p,unsigned len,unsigned bit,unsigned n)
{
    if(!p || !n || n>16u || (uint64_t)bit+n>(uint64_t)len*8u)return 0u;
    uint32_t v=0u;
    for(unsigned i=0u;i<n;i++)
        if(p[(bit+i)>>3u]&(1u<<((bit+i)&7u)))v|=1u<<i;
    return v;
}
static int32_t r144_sign(uint32_t x,unsigned bits)
{
    if(!bits || bits>32u)return 0;
    if(bits==32u)return (int32_t)x;
    const uint32_t sign=1u<<(bits-1u),mask=(1u<<bits)-1u;
    x&=mask;
    return (int32_t)((x^sign)-sign);
}
static int32_t r144_value(const struct R144MouseField *f,
                          const uint8_t *p,unsigned len)
{
    uint32_t v=r144_bits(p,len,f->bit,f->size);
    return f->logical_min<0?r144_sign(v,f->size):(int32_t)v;
}
int frf_native_usb_mouse_set_descriptor_for(unsigned index,const uint8_t *desc,unsigned len)
{
    if(index>=8u)return 0;
    r144_mouse[index]=(struct R144MouseLayout){0};
    if(!desc || len<12u || len>512u)return 0;
    struct R144MouseLayout m={0};
    uint16_t offsets[256]={0};
    uint32_t page=0u,rsize=0u,rcount=0u,rid=0u;
    int32_t logical_min=0,logical_max=0;
    unsigned usages[32]={0},nusage=0u,umin=0u,umax=0u;
    unsigned depth=0u,active_depth=0u;
    /* HID Global Push/Pop is permitted; fail closed on stack overflow. */
    struct {uint32_t page,size,count,id;int32_t min,max;} globals[4];
    unsigned top=0u;
    for(unsigned at=0;at<len;){
        unsigned prefix=desc[at++];
        if(prefix==0xfeu){
            if(at+2u>len)return 0;
            unsigned skip=desc[at];at+=2u;
            if(skip>len-at)return 0;
            at+=skip;continue;
        }
        unsigned size=prefix&3u;if(size==3u)size=4u;
        if(size>len-at)return 0;
        uint32_t val=0u;
        for(unsigned k=0;k<size;k++)val|=(uint32_t)desc[at+k]<<(8u*k);
        at+=size;
        unsigned type=(prefix>>2u)&3u,tag=prefix>>4u;
        if(type==1u){
            switch(tag){
            case 0:page=val;break;
            case 1:logical_min=r144_sign(val,size*8u);break;
            case 2:logical_max=logical_min<0?r144_sign(val,size*8u):(int32_t)val;break;
            case 7:rsize=val;break;
            case 8:rid=val&255u;break;
            case 9:rcount=val;break;
            case 10:
                if(top>=4u)return 0;
                globals[top].page=page;globals[top].size=rsize;
                globals[top].count=rcount;globals[top].id=rid;
                globals[top].min=logical_min;globals[top].max=logical_max;
                ++top;break;
            case 11:
                if(!top)return 0;
                --top;page=globals[top].page;rsize=globals[top].size;
                rcount=globals[top].count;rid=globals[top].id;
                logical_min=globals[top].min;logical_max=globals[top].max;
                break;
            default:break;
            }
        } else if(type==2u){
            if(tag==0u){if(nusage<32u)usages[nusage++]=val;}
            if(tag==1u)umin=val;
            if(tag==2u)umax=val;
        } else if(type==0u){
            if(tag==10u){
                unsigned usage=nusage?usages[0]:umin;
                ++depth;
                if(!active_depth && page==1u && usage==2u && val==1u)
                    active_depth=depth; /* Mouse application */
            }else if(tag==12u){
                if(active_depth==depth)active_depth=0u;
                if(depth)--depth;
            }else if(tag==8u){
                if(!rsize || rsize>32u || rcount>128u ||
                   (uint64_t)rsize*rcount>512u)return 0;
                unsigned base=offsets[rid];
                if(rid && base==0u)base=8u;
                if((uint64_t)base+(uint64_t)rsize*rcount>512u)return 0;
                offsets[rid]=(uint16_t)(base+rsize*rcount);
                if(active_depth && !(val&1u) && (val&2u)){
                    for(unsigned k=0;k<rcount;k++){
                        unsigned usage=k<nusage?usages[k]:
                                 (umin && umin+k<=umax?umin+k:0u);
                        struct R144MouseField *f=0;
                        if(page==9u && usage>=1u && usage<=3u)
                            f=&m.button[usage-1u];
                        if(page==1u && usage==0x30u)f=&m.x;
                        if(page==1u && usage==0x31u)f=&m.y;
                        if(page==1u && usage==0x38u)f=&m.wheel;
                        /* Require relative X/Y/Wheel before report-mode. */
                        if(f && page==1u && !(val&4u))f=0;
                        if(f && !f->valid && rsize<=16u &&
                           (!m.valid || m.id==rid)){
                            f->bit=base+k*rsize;
                            f->size=rsize;
                            f->logical_min=logical_min;
                            f->valid=1u;
                            m.id=rid;
                            m.has_id=rid!=0u;
                            m.valid=1u;
                        }
                    }
                }
            }
            nusage=umin=umax=0u; /* Local HID usages expire at main item */
        }
    }
    if(!m.valid || !m.x.valid || !m.y.valid || !m.wheel.valid ||
       !m.button[0].valid || m.x.logical_min>=0 ||
       m.y.logical_min>=0 || m.wheel.logical_min>=0)
        return 0;
    r144_mouse[index]=m;
    return 1;
}
int frf_native_usb_mouse_decode_for(unsigned index,const uint8_t *bytes,unsigned len,
                                    uint8_t normalized[4])
{
    if(index>=8u || !bytes || !len || !normalized ||
       !r144_mouse[index].valid)return 0;
    const struct R144MouseLayout *m=&r144_mouse[index];
    if(m->has_id && bytes[0]!=m->id)return 0;
    const struct R144MouseField *fields[6]={
        &m->button[0],&m->button[1],&m->button[2],&m->x,&m->y,&m->wheel
    };
    for(unsigned k=0;k<6u;k++){
        const struct R144MouseField *f=fields[k];
        if(f->valid && ((uint64_t)f->bit+f->size>(uint64_t)len*8u))
            return 0;
    }
    unsigned buttons=0u;
    for(unsigned k=0;k<3u;k++)
        if(m->button[k].valid && r144_value(&m->button[k],bytes,len))
            buttons|=1u<<k;
    int32_t x=r144_value(&m->x,bytes,len);
    int32_t y=r144_value(&m->y,bytes,len);
    int32_t wheel=r144_value(&m->wheel,bytes,len);
    if(x>127)x=127;
    if(x< -127)x=-127;
    if(y>127)y=127;
    if(y< -127)y=-127;
    if(wheel>127)wheel=127;
    if(wheel< -127)wheel=-127;
    normalized[0]=(uint8_t)buttons;
    normalized[1]=(uint8_t)(int8_t)x;
    normalized[2]=(uint8_t)(int8_t)y;
    normalized[3]=(uint8_t)(int8_t)wheel;
    return 1;
}
/* R146-M3825: observed actual Studio Main device 0000:3825 (Nov 24).
 * HID Report ID 1, three button bits, X/Y as packed signed 12-bit
 * relative values, and 8-bit signed wheel: six bytes on the wire.
 *
 * The R145 boot-protocol fallback intentionally keeps every OTHER
 * mouse untouched. Never switch on VID/PID alone: verify the full live
 * descriptor and the decoder's exact expected bit mapping first.
 * A different clone reusing vendor 0000/product 3825 stays on boot. */
int frf_native_usb_mouse_3825_report_ready_for(unsigned index,
       uint32_t vid,uint32_t pid,const uint8_t *desc,unsigned len)
{
    static const uint8_t exact_desc[66]={
        0x05u, 0x01u, 0x09u, 0x02u, 0xa1u, 0x01u, 0x85u, 0x01u, 0x09u, 0x01u, 0xa1u, 0x00u,
        0x05u, 0x09u, 0x19u, 0x01u, 0x29u, 0x03u, 0x15u, 0x00u, 0x25u, 0x01u, 0x95u, 0x03u,
        0x75u, 0x01u, 0x81u, 0x02u, 0x95u, 0x01u, 0x75u, 0x05u, 0x81u, 0x01u, 0x05u, 0x01u,
        0x09u, 0x30u, 0x09u, 0x31u, 0x16u, 0x00u, 0xf8u, 0x26u, 0xffu, 0x07u, 0x75u, 0x0cu,
        0x95u, 0x02u, 0x81u, 0x06u, 0x09u, 0x38u, 0x15u, 0x81u, 0x25u, 0x7fu, 0x75u, 0x08u,
        0x95u, 0x01u, 0x81u, 0x06u, 0xc0u, 0xc0u
    };
    if(vid!=0u || pid!=0x3825u || !desc ||
       len!=sizeof exact_desc || index>=8u)return 0;
    for(unsigned i=0;i<sizeof exact_desc;i++)
        if(desc[i]!=exact_desc[i])return 0;
    if(!frf_native_usb_mouse_set_descriptor_for(index,desc,len))return 0;
    /* Synthetic Report ID 1, L+R, X+25, Y-13, wheel +1;
       X/Y packed as 0xff3019 (little-endian 24-bit). */
    static const uint8_t probe[6]={1u,3u,0x19u,0x30u,0xffu,1u};
    uint8_t n[4]={0u};
    return frf_native_usb_mouse_decode_for(index,probe,sizeof probe,n) &&
           n[0]==3u && (int8_t)n[1]==25 && (int8_t)n[2]==-13 &&
           (int8_t)n[3]==1;
}
/* R144 NewMouse compatible CIA raw-key bridge. The NewMouse wheel
   assignments are 0x7A (up) and 0x7B (down); each detent is a
   make+break pair. These enter the existing CPU1->CPU3 virtual CIA
   keyboard queue, not the mouse button bits or a Poseidon handler. */
volatile uint32_t frf_r144_wheel_up,frf_r144_wheel_down;
volatile uint32_t frf_r144_wheel_last,frf_r144_wheel_reports;
static void frf_r144_emit_wheel(int wheel)
{
    if(!wheel)return;
    __atomic_store_n(&frf_r144_wheel_last,(uint32_t)(int32_t)wheel,__ATOMIC_RELAXED);
    __atomic_add_fetch(&frf_r144_wheel_reports,1u,__ATOMIC_RELAXED);
    /* Never monopolise the 64-byte CIA keyboard queue if a high
       resolution HID device reports many detents in one packet. */
    if(wheel>8)wheel=8;
    if(wheel< -8)wheel=-8;
    /* R146: hardware test on Pi4 showed the physical wheel direction
       reversed relative to the NewMouse/FreeWheel up/down semantics.
       Keep NewMouse keycodes intact, reverse ONLY HID wheel sign. */
    const uint8_t key=wheel>0?0x7bu:0x7au;
    const unsigned steps=wheel>0?(unsigned)wheel:(unsigned)-wheel;
    for(unsigned n=0;n<steps;n++){
        frf_vcia_keyboard_raw(key);
        frf_vcia_keyboard_raw((uint8_t)(key|0x80u));
    }
    if(wheel<0)
        __atomic_add_fetch(&frf_r144_wheel_up,steps,__ATOMIC_RELAXED);
    else
        __atomic_add_fetch(&frf_r144_wheel_down,steps,__ATOMIC_RELAXED);
}
void frf_native_usb_mouse_report(const uint8_t *r,unsigned length)
{
    if(!r || length<3u)return;
    /* Normalized mouse report: buttons, signed X, signed Y,
       optional signed vertical wheel in byte 3. Boot 3B still works. */
    const unsigned buttons=(unsigned)(r[0]&7u);
    aga_virtual_mouse_update((int8_t)r[1],(int8_t)r[2],buttons);
    { extern void frf_pi4_mouse_seen(unsigned); frf_pi4_mouse_seen(buttons); }
    __atomic_add_fetch(&frf_native_usb_mouse_reports,1u,__ATOMIC_RELAXED);
    if(length>=4u)frf_r144_emit_wheel((int8_t)r[3]);
}
void frf_native_usb_pad_release(void)
{
    /* Wireless disconnect: release held stick/fire without incrementing
       report counters or modifying unrelated keyboard/mouse input. */
    aga_virtual_joy_set(1,0u,0);
    aga_virtual_pad_buttons(1,0u);
    __atomic_store_n(&frf_r127_legacy_native_buttons,0u,__ATOMIC_RELEASE);
    __atomic_store_n(&frf_r127_legacy_decoded_buttons,0u,__ATOMIC_RELEASE);
}
void frf_native_usb_pad_update_axes(int x,int y,int x2,int y2,
                                    unsigned buttons,int hat)
{
    /* Match the working Pi3 v0.10.56 axis 0/1 plus D-pad axis 2/3:
       20% deflection threshold, OR with HID hat. */
    int l=x<-32 || x2<-32,rr=x>32 || x2>32;
    int u=y<-32 || y2<-32,d=y>32 || y2>32;
    if(hat>=0 && hat<8) {
        u|=(hat==0||hat==1||hat==7);
        rr|=(hat==1||hat==2||hat==3);
        d|=(hat==3||hat==4||hat==5);
        l|=(hat==5||hat==6||hat==7);
    }
    /* Exactly the working Pi3 JOY1DAT quadrature encoding. */
    uint16_t joy=0;
    if(l) joy|=0x0200u;
    if(rr)joy|=0x0002u;
    if(!!l != !!u) joy|=0x0100u;
    if(!!rr != !!d)joy|=0x0001u;
    /* Native Amiga joystick port 2 exposes exactly THREE buttons:
       B1 CIA-A PRA7 active low, B2 POTGOR bit14 active low,
       B3 POTGOR bit12 active low. Fourth and higher HID button bits
       are not silently collapsed to the first button.
       Preserve *unmodified* HID bits in diagnostics so we can tell
       decoder mismatch from actual POTGOR register behavior. */
    const unsigned amiga_buttons=buttons&7u;
    __atomic_store_n(&frf_r127_legacy_decoded_buttons,buttons,__ATOMIC_RELEASE);
    __atomic_store_n(&frf_r127_legacy_native_buttons,amiga_buttons,__ATOMIC_RELEASE);
    __atomic_add_fetch(&frf_r127_legacy_input_updates,1u,__ATOMIC_RELAXED);
    aga_virtual_joy_set(1,joy,(amiga_buttons&1u)!=0u);
    aga_virtual_pad_buttons(1,amiga_buttons);
    __atomic_add_fetch(&frf_native_usb_pad_reports,1u,__ATOMIC_RELAXED);
}
void frf_native_usb_pad_update(int x,int y,unsigned buttons,int hat)
{
    frf_native_usb_pad_update_axes(x,y,0,0,buttons,hat);
}
