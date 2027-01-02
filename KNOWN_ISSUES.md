# Known issues of 1.129-Pi3 RC68

This is an experimental version. What has and has not been tested is in the [release notes](RELEASE_NOTES_v1.129-Pi3-RC68.md).

- **Neptune** (the USB system in the CaffeineOS ROM) is off by default. The hand-over to our USB when a game starts is
  experimental; if input stops in a game, switch Neptune off in F12 > Start-up.
- **PowerPC** is on at power-on. Only WarpOS programs use it. Save states are not available while it is on. Sound and USB
  under a heavy PowerPC load need more testing. Warp3D has no confirmed working setup yet.
- **Starting from a folder on a USB drive** needs a Kickstart with the fat95 file system, and Neptune off.
- **Kickstart 3.1** with the PowerPC on no longer crashes in our emulator test. It is not confirmed on a real Pi yet, and WarpOS
  programs are untested with it. If it crashes, put `ppc=off` in `cmdline.txt`.
- **Early Startup** by key has to be pressed after the reset; keys held down since power-on do not count.
- **Check for updates** needs AmigaOS with a network connection, the right date and AmiSSL 5. It changes only the `kernel=` line of your
  Pi in `config.txt`, and leaves the file alone when it is set up in a way it does not know.
- **.hdf files** work with Neptune off only. A plain one over 4 GB, without a partition table of its own, needs a newer file system than
  the one in Kickstart 3.1.
- **GPIO joysticks** are for 3.3 V only, see [the wiring](docs/GPIO_JOYSTICKS.md).
- WHDLoad compatibility varies by game and demo.
