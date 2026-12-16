/* FRF Amiga HID modifier and latching Caps Lock bridge, SPDX GPL-2.0-only.
 * Classic Amiga Caps Lock is a latching key: first PC HID usage 0x39 MAKE
 * must transmit raw $62, next MAKE must transmit BREAK $E2. A physical PC
 * Caps Lock key-UP must NOT transmit $E2. Both raw paths share this helper.
 * On keyboards without Windows/Amiga keys, RCtrl acts as RIGHT AMIGA.
 * HID Application/Menu (0x65) can act as LEFT AMIGA when present.
 */
#ifndef FRF_AMIGA_KEYMAP_H
#define FRF_AMIGA_KEYMAP_H
#include <stdint.h>
typedef void (*frf_amiga_key_send)(void *context,uint8_t raw);
static inline uint8_t frf_amiga_caps_toggle(uint8_t *latched)
{
    *latched=(uint8_t)(!*latched);
    return *latched?0x62u:0xe2u;
}
static inline void frf_amiga_mod_delta(uint8_t oldmod,uint8_t newmod,
                                       frf_amiga_key_send send,void *ctx)
{
    static const uint8_t ordinary[7] = {
        0x63, /* USB 0 LCtrl -> Amiga Ctrl */
        0x60, /* USB 1 LShift */
        0x64, /* USB 2 LAlt */
        0x66, /* USB 3 LGUI -> Left Amiga */
        0xff, /* USB 4 RCtrl -> Right Amiga, merged with RGUI */
        0x61, /* USB 5 RShift */
        0x65  /* USB 6 RAlt */
    };
    for(unsigned i=0;i<7u;i++){
        uint8_t bit=(uint8_t)(1u<<i);
        if(ordinary[i]!=0xffu && ((oldmod^newmod)&bit))
            send(ctx,(uint8_t)(ordinary[i]|((newmod&bit)?0:0x80u)));
    }
    /* RCtrl and RGUI both represent RIGHT AMIGA. Combine their hold
     * states so releasing one cannot release the other prematurely. */
    uint8_t old_right=(uint8_t)(oldmod&0x90u);
    uint8_t new_right=(uint8_t)(newmod&0x90u);
    if((old_right!=0)!=(new_right!=0))
        send(ctx,(uint8_t)(0x67u|(new_right?0:0x80u)));
}
#endif
