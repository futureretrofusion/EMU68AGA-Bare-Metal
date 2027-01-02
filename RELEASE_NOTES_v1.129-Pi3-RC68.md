# EMU68AGA Bare Metal 1.129-Pi3 RC68 (experimental)

**Experimental pre-release, not a stable release.** Keep a backup of your SD card, and your old kernel to go back to.

## New since RC64

- **Check for updates**: F12 > System > **Check for updates** looks for a newer version here on GitHub, shows what is new and can
  install it. It looks only when you ask. The download is checked against GitHub's checksum, your old kernel stays on the card, and
  `config.txt` is kept as `config.before-update.txt`. It needs AmigaOS with a network connection and AmiSSL 5.
- **Two joysticks on the GPIO pins**: plain 9-pin joysticks wired to the Pi, with up to three buttons. Switch them on in
  F12 > Controllers. Wiring: [GPIO joysticks](https://github.com/futureretrofusion/EMU68AGA-Bare-Metal/blob/main/docs/GPIO_JOYSTICKS.md).
- **Hard disk files**: a page of their own in the menu, with a write-protect switch and eject for each .hdf.
- **A larger menu window**.

## Fixed since RC64

- **Neptune**: a Neptune setup saved on another machine no longer makes it drop the Pi's USB controller and lock up.
- **PAL/NTSC, Shape and Look** are right from power-on, not only after a warm reset. Your saved picture settings also win over
  those a start-up script sets.

## Large hard disk files

Put `.hdf` files in a folder called `HDF` on a USB drive. Up to four are mounted at power-on and can be chosen in the Early Startup menu
or in F12 > Start-up > Start from. An **exFAT** drive works too, so a file can be larger than 4 GB. Neptune has to be off for this. In our
Pi 4 emulator, AmigaOS started from a 6 GB file on exFAT; that has not been tried on a real Pi.

## Confirmed on real hardware

- This version runs well on our own hardware.
- GPIO joysticks work.

## Not yet confirmed on real hardware

- Check for updates on a real Amiga network. The same code found and checked our releases from a PC, and installing worked in our
  Pi 4 emulator. If it fails, the old kernel is still on the card.
- The .hdf write-protect switch and eject, and PAL/NTSC from power-on: tested in our Pi 4 emulator only.
- Shape and Look from power-on: we could not reproduce the reported fault, so please tell us if you still see it.
- Neptune with a setup saved on another machine.

Please report what works and what does not.

## Installing

Copy `kernel8.img` to the FAT partition of the card and name it in the `kernel=` line of `config.txt`. Versions before this one cannot update themselves, so install it by hand this once.
Settings saved in the old kernel are not taken over: set them again in the menu and choose Save settings.

We recommend the 2 MB CaffeineOS ROM with the CaffeineOS system it belongs to. No Kickstart ROM, AmigaOS files or games are included.

## Contributors and testers

- **Balfourd**: USB testing on the Pi 3 and Pi 4
- **D Vogel**: AGS bare metal testing
- **Gennaro gtv3000**: kernel and USB joypad testing
- **RetroPsyche**: PiStorm and TheA1200 testing

Thank you all for your help with EMU68AGA.

Emu68 26.0 is by Michal Schulz and contributors (MPL-2.0), AGA-Storm 1.129 by Astair86 (GPL-2.0). The source of this version is
under its tag.
