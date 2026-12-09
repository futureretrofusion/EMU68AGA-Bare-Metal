/* Pi 3 VC4: reuse known-good AGA RGB HVS filter coefficients. */
static void vc4_safe_filter_init(ULONG offset)
{
    static const ULONG kernel[11] = {
        0x07f40000, 0x07e7f1fa, 0x00600ffd, 0x01fcb035,
        0x036988a4, 0x0001c6e3, 0x036988a4, 0x01fcb035,
        0x00600ffd, 0x07e7f1fa, 0x07f40000
    };
    volatile ULONG *dlist = (volatile ULONG *)0xf2402000;
    for (int i=0; i<11; i++) dlist[offset+i] = LE32(kernel[i]);
}
