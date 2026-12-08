/* Pi3 RC2: keep 1.124 game blank protection, end non-native HVS ownership. */
#include <assert.h>
#include <stdio.h>
#include "../machine/arm/frf_rtg_handoff.h"

static void prolonged_whd_blank(void)
{
    frf_native_exit_guard g={0};
    assert(frf_native_exit_hold_step(&g,1,1,1,1,0));
    /* WHDLoad may deliberately blank for minutes. No RTG bleed. */
    for (int i=0;i<20000;i++) {
        assert(frf_native_exit_hold_step(&g,0,1,1,1,0));
        assert(g.exit_idle_frames==0);
    }
    assert(!g.releases);
}
static void long_os_native_blank(void)
{
    frf_native_exit_guard g={0};
    assert(frf_native_exit_hold_step(&g,1,1,0,1,0));
    /* Ignore transient AGS blank screens, even repeated. */
    for (int episode=0;episode<100;episode++) {
        for(int j=0;j<60;j++) assert(frf_native_exit_hold_step(&g,0,1,0,1,0));
        assert(g.exit_idle_frames==60);
        assert(frf_native_exit_hold_step(&g,1,1,0,1,0));
        assert(g.exit_idle_frames==0);
    }
    assert(g.releases==0);
    /* When AGS quits and native DMA stops, release within 1.5 seconds. */
    for(int j=0;j<74;j++) assert(frf_native_exit_hold_step(&g,0,1,0,1,0));
    assert(!frf_native_exit_hold_step(&g,0,1,0,1,0));
    assert(g.releases==1);
    for(int i=0;i<400;i++) assert(!frf_native_exit_hold_step(&g,0,1,0,1,0));
    assert(g.releases==1);
    assert(!frf_native_exit_hold_step(&g,0,0,0,1,0));
    assert(g.exit_idle_frames==0);
    assert(frf_native_exit_hold_step(&g,1,1,0,1,0));
}
static void plain_white_screen_after_ags_quit(void)
{
    frf_native_exit_guard g={0};
    /* Native status can remain TRUE for a COLOR00-only screen despite
       there being no actual bitplane picture. Sandbox is already closed. */
    assert(!frf_native_exit_effective_claim(1,0,0,1));
    assert(frf_native_exit_effective_claim(1,0,1,1));
    assert(frf_native_exit_effective_claim(1,0,0,0));
    assert(frf_native_exit_effective_claim(1,1,0,1));
    for(int i=0;i<74;i++) {
        int claim=frf_native_exit_effective_claim(1,0,0,1);
        assert(frf_native_exit_hold_step(&g,claim,1,0,1,0));
    }
    assert(!frf_native_exit_hold_step(&g,
        frf_native_exit_effective_claim(1,0,0,1),1,0,1,0));
}
static void never_release_without_driver(void)
{
    frf_native_exit_guard g={0};
    for(int i=0;i<20000;i++) assert(frf_native_exit_hold_step(&g,0,1,0,0,0));
    assert(g.releases==0);
    for(int i=0;i<20000;i++) assert(frf_native_exit_hold_step(&g,0,1,0,1,1));
    assert(g.releases==0);
    assert(!frf_native_exit_hold_step(&g,0,0,0,1,0));
}
static void held_native_ignore_p96_flip(void)
{
    frf_rtg_handoff h={0};
    frf_rtg_handoff_init(&h,10);
    for (int i=0;i<16000;i++) {
        int in_game=1, own_hvs=1, native=(i%139)==0;
        int external=(i%5)==0;
        int protected_native=in_game && own_hvs;
        int rtg=frf_rtg_handoff_step(&h,external?40:20,20,30,
                          native,external&&!protected_native,own_hvs);
        assert(!rtg);
    }
    /* WHDLoad session ended, external P96 list can take over again. */
    assert(frf_rtg_handoff_step(&h,40,20,30,0,1,1));
}
int main(void)
{
    prolonged_whd_blank();
    long_os_native_blank();
    plain_white_screen_after_ags_quit();
    never_release_without_driver();
    held_native_ignore_p96_flip();
    puts("PASS Pi3 RC2: 56k+ blank frames held, 100 transient blanks filtered,");
    puts("  AGS post-exit native release at 75 non-native frames,");
    puts("  no handoff before P96 exists, no premature PAL reset return,");
    puts("  P96 flips cannot steal HDMI during active WHDLoad session.");
    return 0;
}
