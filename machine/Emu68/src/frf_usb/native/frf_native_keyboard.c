/* SPDX-License-Identifier: GPL-2.0-only
 * Independent HID boot keyboard to classic Amiga keyboard translator.
 */
#include "frf_native_keyboard.h"
#include <string.h>
#include "frf_amiga_keymap.h"
static uint8_t usage_to_amiga(uint8_t h)
{
    static const uint8_t letters[] = {
        0x20,0x35,0x33,0x22,0x12,0x23,0x24,0x25,0x17,
        0x26,0x27,0x28,0x37,0x36,0x18,0x19,0x10,0x13,
        0x21,0x14,0x16,0x34,0x11,0x32,0x15,0x31
    };
    if (h >= 4 && h <= 0x1d) return letters[h-4];
    if (h >= 0x1e && h <= 0x26) return h - 0x1d;
    switch (h) {
    case 0x27: return 0x0a; /* zero */
    case 0x28: return 0x44; /* enter */
    case 0x29: return 0x45; /* escape */
    case 0x2a: return 0x41; /* backspace */
    case 0x2b: return 0x42; /* tab */
    case 0x2c: return 0x40; /* space */
    case 0x2d: return 0x0b; case 0x2e: return 0x0c;
    case 0x2f: return 0x1a; case 0x30: return 0x1b;
    case 0x31: return 0x0d;
    case 0x33: return 0x29; case 0x34: return 0x2a;
    case 0x35: return 0x00; case 0x36: return 0x38;
    case 0x37: return 0x39; case 0x38: return 0x3a;
    /* CapsLock 0x39 must NOT pass through the normal press/release path. */
    case 0x49: return 0x5f; /* Insert -> Amiga Help, but not an OSD trigger */
    case 0x48: return 0x7c; /* Pause -> stops and starts the Amiga, no Amiga key */
    case 0x45: return 0x7e; /* F12 -> the settings menu, no Amiga key */
    case 0x4c: return 0x46; /* delete */
    case 0x4f: return 0x4e; case 0x50: return 0x4f;
    case 0x51: return 0x4d; case 0x52: return 0x4c;
    case 0x54: return 0x5c; case 0x55: return 0x5d;
    case 0x56: return 0x4a; case 0x57: return 0x5e;
    case 0x58: return 0x43;
    case 0x59: return 0x1d; case 0x5a: return 0x1e;
    case 0x5b: return 0x1f; case 0x5c: return 0x2d;
    case 0x5d: return 0x2e; case 0x5e: return 0x2f;
    case 0x5f: return 0x3d; case 0x60: return 0x3e;
    case 0x61: return 0x3f; case 0x62: return 0x0f;
    case 0x63: return 0x3c;
    case 0x65: return 0x66; /* PC Application/Menu -> Left Amiga */
    default:
        if (h >= 0x3a && h <= 0x43) return 0x50 + (h - 0x3a);
        return 0xff;
    }
}
/* This event goes to core 0 via an atomic request flag; USB core 1
 * must not manipulate the AGA HVS or its OSD state directly. */
extern void frf_vcia_osd_hotkey(void);
/* Guest 68k reset request is consumed by the emulator execution loop,
 * never executed by the TinyUSB worker. Weak allows host-only key tests. */
extern void frf_vcia_guest_soft_reset_request(void) __attribute__((weak));
/* Ctrl+Shift+F12 before Kickstart runs asks for Early Startup. 1 = taken, 0 = the Amiga already runs. */
extern int frf_native_early_startup_request(void) __attribute__((weak));
/* F12 alone before Kickstart runs: the menu, before it chooses a drive. 1 as above. */
extern int frf_native_boot_menu_request(void) __attribute__((weak));
static int contains(const uint8_t *keys, uint8_t key)
{
    for (unsigned i=0; i<6; ++i) if (keys[i] == key) return 1;
    return 0;
}
static void output(struct frf_native_keyboard *state, frf_key_emit_fn emit,
                   void *ctx, uint8_t raw, int release)
{
    if (raw != 0xff) {
        emit(ctx, raw | (release ? 0x80u : 0u));
        state->transitions++;
    }
}
static void emit_modifier(void *context,uint8_t raw)
{
    struct {
        struct frf_native_keyboard *s;
        frf_key_emit_fn emit;
        void *ctx;
    } *link=context;
    output(link->s,link->emit,link->ctx,raw,0);
}
void frf_native_keyboard_disconnect(struct frf_native_keyboard *s,
                                    frf_key_emit_fn emit,void *ctx)
{
    if(!s||!emit)return;
    uint8_t empty[8]={0};
    frf_native_keyboard_report(s,empty,emit,ctx);
    /* Disconnect must not leave the Amiga CapsLock latched indefinitely. */
    if(s->caps_latched){
        s->caps_latched=0;
        output(s,emit,ctx,0xe2u,0);
    }
}
int frf_native_keyboard_take_reboot(struct frf_native_keyboard *s)
{
    if (!s || !s->host_reboot_pending) return 0;
    s->host_reboot_pending=0;
    return 1;
}
void frf_native_keyboard_report(struct frf_native_keyboard *s,
                                const uint8_t report[8],
                                frf_key_emit_fn emit, void *ctx)
{
    if (!s || !report || !emit) return;
    const uint8_t modifiers = report[0];
    const uint8_t *keys = report + 2;
    /* RCtrl is an independent HID modifier and emulates RIGHT AMIGA,
       not Left Ctrl. Right-GUI remains an alias for the same Amiga key. */
    /* HID error rollover: do not release all keys on a corrupt report. */
    for (unsigned i=0; i<6; ++i)
        if (keys[i] >= 1 && keys[i] <= 3) return;
    /* Host-only Pi reboot: CTRL (either side) + LEFT SHIFT + F11.
       USB HID modifier bits: LCTRL=0x01, LSHIFT=0x02, RCTRL=0x10;
       F11 usage=0x44. Edge-triggered: holding the chord cannot
       repeatedly reboot the Pi. Do not send F11 to Amiga guest. */
    const uint8_t chord=(uint8_t)(((modifiers & 0x11u)!=0u) &&
                           ((modifiers & 0x02u)!=0u) &&
                           ((modifiers & 0x04u)==0u) &&
                           contains(keys,0x44u));
    if(chord && !s->host_reboot_held) s->host_reboot_pending=1u;
    s->host_reboot_held=chord;
    /* RC9: detect directly from the actual TinyUSB HID report.
     * Either Ctrl (bits 0/4), either Shift (bits 1/5), or Left Alt
     * (bit 2), plus F12 (0x45). Right Ctrl keeps its normal
     * independent Amiga modifier mapping outside the private OSD chord. */
    const uint8_t osd_chord=(uint8_t)(((modifiers & 0x11u)!=0u) &&
                     ((modifiers & 0x26u)!=0u) && contains(keys,0x45u));
    if(osd_chord && !s->osd_hotkey_held &&
       !((modifiers & 0x22u) && frf_native_early_startup_request &&
         frf_native_early_startup_request())) frf_vcia_osd_hotkey();
    s->osd_hotkey_held=osd_chord;
    /* Ctrl (either) + F9 and nothing else held: the menu too, for keyboards
       without F12. The Amiga gets neither the press nor the release of F9. */
    const uint8_t f9_was=s->osd_f9_held;
    if(!contains(keys,0x42u))s->osd_f9_held=0;
    else if(!contains(s->keys,0x42u) && (modifiers&0x11u) && !(modifiers&0xeeu)){
        s->osd_f9_held=1;
        if(!frf_native_boot_menu_request || !frf_native_boot_menu_request())frf_vcia_osd_hotkey();
    }
    /* Guest reset: real LCtrl + Left Amiga (LGUI or PC Menu)
     * + Right Amiga (RGUI or independently mapped RCtrl).
     * Legacy Ctrl+LeftAlt+F11 is retained even for keyboard-only users.
     * This is separate from Ctrl+LShift+F11 Pi host reboot. */
    const uint8_t left_amiga=(uint8_t)((modifiers&0x08u)||
                                       contains(keys,0x65u));
    const uint8_t right_amiga=(uint8_t)((modifiers&0x90u)!=0u);
    const uint8_t soft_reset=(uint8_t)(
        ((modifiers&0x01u)&&left_amiga&&right_amiga) ||
        (((modifiers&0x11u)!=0u)&&(modifiers&0x04u)&&contains(keys,0x44u)));
    if(soft_reset && !s->guest_soft_reset_held &&
       frf_vcia_guest_soft_reset_request)
        frf_vcia_guest_soft_reset_request();
    s->guest_soft_reset_held=soft_reset;
    struct {
        struct frf_native_keyboard *s;
        frf_key_emit_fn emit;
        void *ctx;
    } link={s,emit,ctx};
    frf_amiga_mod_delta(s->modifiers,modifiers,emit_modifier,&link);
    for (unsigned i=0; i<6; ++i) {
        uint8_t k = s->keys[i];
        if(k==0x42 && f9_was)continue;
        if (k>=4 && !contains(keys,k) && k!=0x53 && k!=0x47 && k!=0x39) {
            if(k==0x45 && (s->modifiers & 0x11u) && (s->modifiers & 0x26u)) continue;
            if(k==0x44 && ((s->modifiers & 0x11u)!=0u) &&
                 ((s->modifiers & 0x06u)!=0u)) continue;
            output(s,emit,ctx,usage_to_amiga(k),1);
        }
    }
    for (unsigned i=0; i<6; ++i) {
        uint8_t k=keys[i];
        if (k>=4 && !contains(s->keys,k) && k!=0x53 && k!=0x47) {
            if(k==0x39){
                output(s,emit,ctx,frf_amiga_caps_toggle(&s->caps_latched),0);
                continue;
            }
            if(k==0x45 && osd_chord)continue;
            if(k==0x45 && (modifiers & 0x22u) && !(modifiers & 0xddu)){ output(s,emit,ctx,0x7c,0); continue; }   /* Shift+F12: pause */
            if(k==0x45 && frf_native_boot_menu_request && frf_native_boot_menu_request())continue;
            if(k==0x42 && s->osd_f9_held)continue;
            if(k==0x44 && ((modifiers & 0x11u)!=0u) &&
                 ((modifiers & 0x06u)!=0u))continue;
            output(s,emit,ctx,usage_to_amiga(k),0);
        }
    }
    s->modifiers=modifiers;
    memcpy(s->keys,keys,6);
    s->reports++;
}
