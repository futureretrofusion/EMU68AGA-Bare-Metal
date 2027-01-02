<p align="center">
  <img src="assets/EMU68AGA_Pi3_README_Banner.webp" alt="EMU68AGA Baremetal Pi3 splash banner" width="100%">
</p>

# EMU68AGA BARE METAL AMIGA

**Future Retro Fusion** — standalone, bare-metal Amiga/AGA system for the Raspberry Pi 3, integrating Emu68 and the AGA-Storm (formerly AGA-PiStorm) virtual chipset. No physical Amiga or PiStorm adapter required.

## What we are doing

PiStorm and AGA-PiStorm have already shown how much of an Amiga can run in software on a Raspberry Pi. In the PiStorm setup, the original Amiga can still be used for native RGB/HAM6 video output and audio playback through Paula.

**EMU68AGA Bare Metal builds on that work to run without an Amiga motherboard or PiStorm adapter.** The Raspberry Pi provides the standalone system, with HDMI for video and sound, USB for input and SD card storage.

Our role is to adapt and integrate the existing emulation for standalone use, and improve compatibility as development continues. Credit for the underlying work belongs to **Emu68, AGA-PiStorm and their contributors**, with further acknowledgements below.

## Latest version: 1.129-Pi3 RC68 (experimental)

> **This is an experimental test version.** Expect faults, keep a backup of your SD card and keep your old kernel to
> go back to. We need people to test it: please
> [report what works and what does not](https://github.com/futureretrofusion/EMU68AGA-Bare-Metal/issues).

**[Download the kernel](https://github.com/futureretrofusion/EMU68AGA-Bare-Metal/releases/tag/v1.129-Pi3-RC68)** | **[Source of this version](https://github.com/futureretrofusion/EMU68AGA-Bare-Metal/tree/v1.129-Pi3-RC68)**

| Part | Version |
|---|---|
| EMU68AGA Bare Metal (our software) | 1.129-Pi3 RC68, 2 January 2027 |
| Emu68, the processor | **26.0**, by Michal Schulz and contributors |
| AGA-Storm, the chipset | **1.129**, selected parts, by Astair86 |
| PowerPC | from Emu68 26.0, `powerpc.library` 17.15 |

**New since RC64**

- **Check for updates**: F12 > System > **Check for updates** looks for a newer version here on GitHub, shows what is new and can
  install it. It looks only when you ask. The download is checked against GitHub's checksum, your old kernel stays on the card, and
  `config.txt` is kept as `config.before-update.txt`. It needs AmigaOS with a network connection and AmiSSL 5.
- **Two joysticks on the GPIO pins**: plain 9-pin joysticks wired to the Pi, with up to three buttons. Switch them on in
  F12 > Controllers. Wiring: [GPIO joysticks](docs/GPIO_JOYSTICKS.md).
- **Hard disk files**: a page of their own in the menu, with a write-protect switch and eject for each .hdf.
- **A larger menu window**.

**Fixed since RC64**

- **Neptune**: a Neptune setup saved on another machine no longer makes it drop the Pi's USB controller and lock up.
- **PAL/NTSC, Shape and Look** are right from power-on, not only after a warm reset. Your saved picture settings also win over
  those a start-up script sets.

**Fixed in RC64**

- **PowerPC with Kickstart 3.1** no longer crashes at start-up (alert 8000 0006). The PowerPC library called an exec function,
  `NewMinList()`, that Kickstart 3.1 does not have.
- **`ppc=on` in `cmdline.txt` works.** It was read as off.
- **A FAT32 partition on the same USB drive as Amiga partitions** is mounted again. This needs the CaffeineOS ROM, with Neptune off.
- **With Neptune on, F12 opens the menu** and F11 does not.
- **VideoCore.card 2.x**: its screen interrupt is switched off while its AmigaOS is not running.
- **Save settings** no longer needs the `sdhc` overlay in `config.txt`.
- **A USB device that fails to start** no longer holds up the others.

**New in RC64**

- **Early Startup**: press Ctrl + Shift + F12 just after a reset, or choose F12 > Start-up > **Early Startup menu**. Before, the
  keys counted only in the moment before AmigaOS started.
- **Save for this game** keeps the picture settings for each WHDLoad game, without agaboot.
- **Wired Xbox 360 pads**.

**What is new since 1.125**

- **PowerPC** for WarpOS programs, next to the 68040. No extra library to install; switch in the menu.
- **F12 menu** in Amiga style, over games and RTG screens, with mouse, keyboard or gamepad. It sets the Kickstart,
  start-up drive, chipset, PAL/NTSC, chip RAM, picture, sound, disks and controllers, and can keep the settings.
- **Bluetooth** for Xbox-type gamepads (Bluetooth LE).
- **Neptune** from the CaffeineOS ROM: its Amiga-side USB can be switched on. Off by default.
- **Save states** for WHDLoad games, pause, and safe switching off.
- **USB drives**: floppy images, .hdf drives, all partitions of a drive, and starting AmigaOS from a USB drive or from
  a folder on it.
- **Real floppies** with a Greaseweazle, **USB MIDI**, RGB lock, processor speed and interpreter settings.
- A list of the **alerts** AmigaOS has shown, with the program that caused them.

**How far it is tested**

| Works on a real Pi 3 | Tested in an emulator only, or not confirmed yet |
|---|---|
| This version (RC68) starts and runs | Some of its fixes, see the release notes |
| GPIO joysticks | Installing an update from the menu |
| | Save settings with the kernel in a folder |
| Menu on F12, also in games (Neptune off) | Neptune on: our USB taking over when a game starts |
| PowerPC: the WarpOS program UltimatePPC (RC44) | Starting from a USB drive or a folder on it |
| Bluetooth gamepad | .hdf start-up, all USB partitions, USB MIDI input |
| Save states | Keeping the settings over power-off |
| Pictures with the PowerPC on (no more alert 0100 000F) | Warp3D; sound and USB while the PowerPC is busy |

Everything else about this version is in the [release notes](RELEASE_NOTES_v1.129-Pi3-RC68.md); how to build it is in
[docs/BUILD_1.129-Pi3-RC68.md](docs/BUILD_1.129-Pi3-RC68.md).

### Keys

| Key | What it does |
|---|---|
| F12 or Ctrl + F9 | The menu, with Neptune on too |
| F12 at power-on | The menu before AmigaOS starts: Kickstart and start-up drive |
| Ctrl + Shift + F12 just after a reset | Early Startup |
| Shift + F12, or Pause | Stops the Amiga, and goes on |
| Ctrl + Left Shift + F1 to F4 | Disk 1 to 4 into DF0 |
| Ctrl + Amiga + Amiga, or Ctrl + Left Alt + F11 | Resets the Amiga |
| Ctrl + Left Shift + F11 | Restarts the Pi |

### Which Kickstart ROM to use

**We recommend the 2 MB CaffeineOS ROM, with the CaffeineOS system it belongs to.** It is what this version is developed and
tested with, and some features need what is in it:

| | 2 MB CaffeineOS ROM | Kickstart 3.1 (A1200) |
|---|---|---|
| PowerPC | works | no longer crashes in our emulator test; not confirmed on a real Pi yet |
| FAT32 drives in AmigaOS from the start | yes, the fat95 file system is in the ROM | only after loading fat95 from disk |
| Starting AmigaOS from a folder on a FAT32 USB drive | yes | no |
| Neptune (Amiga-side USB, optional) | in the ROM | not in the ROM |
| Our own USB, the F12 menu, Bluetooth | yes | should work, not tested |

PowerPC is on by default. If an older Kickstart or Workbench crashes, put `ppc=off` in `cmdline.txt` first. Kickstart 3.2.x has not been
tested. We do not supply any ROM: get CaffeineOS from its own project, and use Kickstart ROMs you own.

### Neptune

Neptune is the Amiga-side USB system in the 2 MB CaffeineOS ROM. **We do not supply that ROM.** With Neptune off, our own
USB on the ARM side runs all the time, in AmigaOS and in games. With it on (F12 > Start-up, then reset the Amiga),
Neptune has the USB port while AmigaOS runs, and our USB should take over some seconds after a game has stopped
AmigaOS. That hand-over is experimental and still needs testing on a real Pi 3.

F12 is the menu with Neptune on as well. If input stops in a game, switch Neptune off.

## How it works

The Raspberry Pi starts this program and nothing else. There is no Linux under it, no Amiga and no PiStorm
adapter. The Pi's four processor cores share the work:

| Core | PowerPC off | PowerPC on |
|---|---|---|
| 0 | 68040: Emu68 translates Amiga code into ARM code and keeps the result | the same |
| 1 | USB and Bluetooth | USB and Bluetooth, and the HDMI sound's upkeep |
| 2 | the HDMI sound's upkeep | the PowerPC |
| 3 | the AGA chipset: picture, blitter, copper, sound | the same |

When an Amiga program uses a chipset register, the ARM catches the access and our software chipset answers
instead of a real one. HDMI shows the chipset's picture or the RTG Workbench. The menu is a separate layer
over both, which is why it also opens in games.

## How the PowerPC fits in

All four cores had a job already. Core 2 only had a small one, keeping the HDMI sound supplied, so core 1 now
does that between its USB work. This leaves core 2 free for the PowerPC translator of Emu68 26.0, which runs
next to the 68040:

- 32 MB of memory are set aside at power-on for translated PowerPC code.
- The PowerPC and the 68040 call each other through an Amiga interrupt.
- powerpc.library is built in, so WarpOS programs find it without installing anything.

**Switch:** F12 > Start-up > PowerPC, then reset the Amiga. It is on at power-on; `ppc=off` in `cmdline.txt`
makes it start switched off. Off, core 2 goes back to the HDMI sound.

Only WarpOS programs use the PowerPC. Ordinary Amiga programs and games do not get faster, and save states are
not available while it is on.

## Support the original projects

This standalone FRF build depends on the original work of **AGA-Storm
(previously AGA-PiStorm)** by Astair86 and **Emu68** by Michal Schulz
and collaborators. Please visit their official pages, credit their work
and consider supporting ongoing development independently of FRF:

- [AGA-Storm by Astair86 — official project and optional contribution](https://astair86.itch.io/aga-storm)
- [Emu68 — official source, issues and contributors](https://github.com/michalsc/Emu68)
- [VideoCore.card — official Michal Schulz source](https://github.com/michalsc/VideoCore.card)
- [Emu68-tools — official driver and utility distribution](https://github.com/michalsc/Emu68-tools)

**VideoCore.card** is the Picasso96 RTG display driver associated with
Emu68, credited to Michal Schulz and contributors. We preserve RTG
handoff compatibility work in FRF, but **do not bundle or claim to own
VideoCore.card** in the kernel. On an Amiga with PiStorm,
the official AGA-Storm installer manages the matching driver; do not
install that package on this independent FRF bare-metal system.

## Other Raspberry Pi models

- [Raspberry Pi 4](https://github.com/futureretrofusion/EMU68AGA-Pi4-Bare-Metal), now at 1.129 RC68
- [Raspberry Pi 5](https://github.com/futureretrofusion/EMU68AGA-Pi5-Bare-Metal)

## Start here

- [Releases](https://github.com/futureretrofusion/EMU68AGA-Bare-Metal/releases) — ready-made kernels.
- **[Use the latest CaffeineOS and replace its Emu68 kernel](docs/INSTALL_CAFFEINEOS.md)** — easiest complete-system route. Keep the CaffeineOS Amiga partitions and Raspberry Pi firmware, replace the selected Emu68 kernel with the current EMU68AGA `kernel8.img`, and use our known-good **1280×720p 50 Hz** HDMI configuration.
- [Installation and AGS 3.1 Classic SD-card guide](docs/INSTALL_AGS31_CLASSIC.md) — complete partition layout, boot files, Kickstart, AGS and troubleshooting.
- [Bare Metal splash and embedded artwork](docs/BARE_METAL_SPLASH.md) — exact source/build instructions.

### Older versions

- [v1.129 RC64](RELEASE_NOTES_v1.129-Pi3-RC64.md) — notes.
- [v1.129 RC52](RELEASE_NOTES_v1.129-Pi3-RC52.md) — notes.
- [v1.128 RC50](RELEASE_NOTES_v1.128-Pi3-RC50.md) — notes.
- [v1.125 RC19](RELEASE_NOTES_v1.125-Pi3-RC19.md), [v1.124 RC4](RELEASE_NOTES_v1.124-Pi3-RC4-RTG-GridFix.md),
  [v1.123-1P](RELEASE_NOTES_v1.123-1P.md) and [v1.121 RC8](RELEASE_NOTES_v1.121_rc8.md) — notes.
- [v0.1-alpha notes](RELEASE_NOTES_v0.1-alpha.md) — historical early tester release; not the current hardware-verified kernel.
- [v0.10.25 hardware-tested boot pairing](docs/BOOT_COMBINATION_v0.10.25.md) — exact boot-file provenance, SHA-256 and tests.
- [v0.10.25 ROM-free boot support ZIP](distribution/EMU68AGA_BARE_METAL_v0.10.25_BOOT_SUPPORT_ROM_FREE.zip) — exact v0.10.22 configuration; **does not contain a kernel or Kickstart ROM and is not bootable by itself**.
- [Older public v0.10.23 diagnostic ZIP](distribution/FRF_EMU68AGA_BARE_METAL_PUBLIC_BOOT_ALPHA_v0.10.23.zip) — USB is disabled; not the tested combination.
- [v0.10.25 preparation notes](RELEASE_NOTES_v0.10.25.md)

### Development, licensing and credits

- [USB integration source](docs/USB_SOURCE.md) — FRF adapter only, not bundled USPi and not a redistributable combined binary.
- [USB redistribution status](USB-LICENSING.md)

The native USB implementation remains under active development. Source-file notices and third-party attribution are preserved.

## Contributors and testers

- **Balfourd**: USB testing on the Pi 3 and Pi 4
- **D Vogel**: AGS bare metal testing
- **Gennaro gtv3000**: kernel and USB joypad testing
- **RetroPsyche**: PiStorm and TheA1200 testing

Thank you all for your help with EMU68AGA.

## Project credits and licensing

This is a hobby project, **but non-commercial use does not remove redistribution licence obligations**. FRF credits its own standalone integration to **Future Retro Fusion**, and preserves upstream credits and source-file licences.

Emu68: Michal Schulz and contributors; AGA-PiStorm: Astair86 and contributors; PiStorm: Claude Schwarz and contributors; UAE/WinUAE: their respective contributors. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md), [LICENSE-FRF.md](LICENSE-FRF.md), and source headers.

No Kickstart ROM, AmigaOS/AGS software, WHDLoad games or third-party disk images are distributed here.
