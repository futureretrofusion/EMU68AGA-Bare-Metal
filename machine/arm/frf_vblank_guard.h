/* EMU68AGA: the display's refresh interrupt of VideoCore.card 2.x, and games.
 * The driver has the display interrupt the 68k at the end of a frame while a program waits for it, and each time the mouse
 * pointer moves. If a WHDLoad game takes the machine over, or the Amiga is reset, just then, nobody answers any more and the
 * interrupt comes again for ever. So: only the AmigaOS that switched it on gets it.
 * That AmigaOS is known by its ExecBase, the long at address 4, for only the driver switches the interrupt on. While
 * something else is there the interrupt is off; when it is back, on again.
 * Called some thousand times a second by the core of the chipset. exec: the long at address 4.
 * The includer gives vbg_on() (is it switched on?), vbg_off() (off, and what waits is dropped) and vbg_set() (on). */
#ifndef FRF_VBLANK_GUARD_H
#define FRF_VBLANK_GUARD_H
#include <stdint.h>
static uint32_t vbg_exec;                       /* of the AmigaOS that uses it; 0: none has yet */
static uint8_t vbg_was, vbg_held, vbg_reset;
volatile uint32_t frf_vblank_held;              /* how often it was taken away, for the menu and tests */
/* any core: the Amiga is being reset */
void frf_vblank_reset(void) { __atomic_store_n(&vbg_reset, 1, __ATOMIC_RELEASE); }
static inline int vbg_plausible(uint32_t e) { return e >= 0x100u && e < 0xf0000000u && !(e & 1u); }
static void vbg_service(uint32_t exec)
{
    if (__atomic_exchange_n(&vbg_reset, 0, __ATOMIC_ACQ_REL)) {
        if (vbg_exec || vbg_on()) vbg_off();
        vbg_exec = 0; vbg_was = vbg_held = 0;
        return;
    }
    if (vbg_held) {
        if (exec == vbg_exec) { vbg_held = 0; vbg_set(); vbg_was = 1; }
        else if (vbg_on()) {
            if (vbg_plausible(exec)) { vbg_exec = exec; vbg_held = 0; vbg_was = 1; }       /* another AmigaOS with a driver */
            else vbg_off();
        }
        return;
    }
    const int on = vbg_on();
    if (on && exec != vbg_exec) {
        if (!vbg_was && vbg_plausible(exec)) vbg_exec = exec;           /* just switched on: this one has the driver */
        else if (vbg_exec) { vbg_off(); vbg_held = 1; frf_vblank_held++; return; }
    }
    vbg_was = (uint8_t)on;
}
#endif
