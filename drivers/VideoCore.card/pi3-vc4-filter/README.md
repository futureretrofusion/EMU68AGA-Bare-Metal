# Pi 3 VC4 VideoCore.card 1.5 compatibility patch

This is a minimal patch to the original third-party VideoCore.card by michalsc.
Upstream: https://github.com/michalsc/VideoCore.card
Exact base revision: e49193a (VideoCore.card 1.5).
Hardware confirmed: replaces the direct RTG mesh with clean output on Raspberry Pi 3.

Apply against the upstream root:
1. Copy pi3_vc4_filter.h to src/pi3_vc4_filter.h.
2. Run git apply main.c.patch from the upstream root.
3. Build using the normal m68k-amigaos toolchain and CMake configuration.
4. Install resulting VideoCore.card into LIBS:Picasso96/VideoCore.card.

The patch changes only Pi 3 VC4 initial HVS scaling coefficients.
Pi 4 VC6 is unchanged. Source attribution and application name remain upstream.
