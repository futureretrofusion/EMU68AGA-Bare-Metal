# Known issues of 1.129-Pi3 RC64

This is an experimental version. What has and has not been tested is in the [release notes](RELEASE_NOTES_v1.129-Pi3-RC64.md).

- **Neptune** (the USB system in the CaffeineOS ROM) is off by default. The hand-over to our USB when a game starts is
  experimental; if input stops in a game, switch Neptune off in F12 > Start-up.
- **PowerPC** is on at power-on. Only WarpOS programs use it. Save states are not available while it is on. Sound and USB
  under a heavy PowerPC load need more testing. Warp3D has no confirmed working setup yet.
- **Starting from a folder on a USB drive** needs a Kickstart with the fat95 file system, and Neptune off.
- **Kickstart 3.1** with the PowerPC on no longer crashes in our emulator test. It is not confirmed on a real Pi yet, and WarpOS
  programs are untested with it. If it crashes, put `ppc=off` in `cmdline.txt`.
- **Early Startup** by key has to be pressed after the reset; keys held down since power-on do not count.
- WHDLoad compatibility varies by game and demo.
