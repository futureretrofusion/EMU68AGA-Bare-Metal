# EMU68AGA Bare Metal 1.128-Pi3 RC50

Release candidate for the Raspberry Pi 3, 29 December 2026, by Future Retro Fusion.

**Experimental: it needs testing.** Keep a backup of your SD card and your old kernel to go back to.

| Part | Version |
|---|---|
| EMU68AGA Bare Metal (our software) | 1.128-Pi3 RC50 |
| Emu68, the processor | 26.0 (commit 3428f78), Michal Schulz |
| AGA-Storm, the chipset | 1.128, selected parts, Astair86 |
| PowerPC | from Emu68 26.0, with powerpc.library 17.15 |

The same numbers are in the menu: F12, then About.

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

## Which Kickstart ROM to use

**We recommend the 2 MB CaffeineOS ROM, with the CaffeineOS system it belongs to.** It is what this version is developed and
tested with, and some features need what is in it:

| | 2 MB CaffeineOS ROM | Kickstart 3.1 (A1200) |
|---|---|---|
| PowerPC | works | crashes at start-up in our emulator test: **put `ppc=off` in `cmdline.txt`** |
| FAT32 drives in AmigaOS from the start | yes, the fat95 file system is in the ROM | only after loading fat95 from disk |
| Starting AmigaOS from a folder on a FAT32 USB drive | yes | no |
| Neptune (Amiga-side USB, optional) | in the ROM | not in the ROM |
| Our own USB, the F12 menu, Bluetooth | yes | should work, not tested |

PowerPC is on by default, so with Kickstart 3.1 the Amiga can keep resetting until `ppc=off` is set. Kickstart 3.2.x has not been
tested. We do not supply any ROM: get CaffeineOS from its own project, and use Kickstart ROMs you own.

## Saving the settings

**Save settings** in the menu keeps everything over switching the power off: Kickstart, start-up drive, chipset,
video, chip RAM, PowerPC, Neptune, picture, HDMI volume, processor speed, controllers and paired gamepads.
F12 > Start-up > Forget saved goes back to the standard ones at the next power-on.

- They are stored in the kernel's own file on the SD card. A new kernel starts with the standard settings.
- **In RC50 the kernel file must be in the root folder of the card's FAT partition**, not in a folder. The next version finds it anywhere.
- The card's FAT partition must be writable for AmigaOS's driver: `dtoverlay=sdhc,unit0=rw` in `config.txt` (Pi 3).
- AmigaOS writes them, so in a WHDLoad game they are saved when the game ends.
- `frf.settings=off` in `cmdline.txt` starts without them.
- After saving, the kernel file no longer matches its published checksum, and it may hold your gamepads' pairing
  keys. Pass on the original file, not that one.

## New since 1.125

- Emu68 26.0 as the processor
- PowerPC for WarpOS programs (experimental)
- Settings kept over power-off
- A list of the alerts AmigaOS has shown, in the menu
- Settings menu on F12 or Ctrl F9, over games and RTG, with mouse, keyboard or gamepad
- Save states for WHDLoad games
- Kickstart, start-up drive, PAL/NTSC, chipset and chip RAM settings
- Bluetooth, pause, safe switching off, RGB lock
- Floppy images and .hdf drives from a USB stick, Greaseweazle for real floppies
- More than five partitions of a USB drive are mounted
- Player 2 no longer moves by itself in games because of the mouse
- With the PowerPC on, showing a picture (iGame, Directory Opus backdrops, MultiView) no longer raises the recoverable
  alert 0100 000F: `FreeVec32()` in powerpc.library leaves an address of 0 alone
- With Neptune on, our USB also tries to take over in a game started right after a reset (experimental, see below)
- AmigaOS can start from a USB drive: from a partition of type 0x76 with an RDB in it, or from a FAT16/FAT32 drive with
  a system on it, either in a folder or directly on the drive. Choose it in F12 > Start-up > Start-up drive

## Starting from a folder on a USB drive

Copy a complete system (C, S, Libs, Devs, L, ...) into a folder in the root of a FAT32 drive. A folder with
`S/Startup-Sequence` in it appears as `USB_<folder>` in F12 > Start-up. Up to three are offered. It needs a Kickstart
with the fat95 file system in it, such as the 2 MB CaffeineOS one, and Neptune off. FAT does not keep Amiga
protection bits, comments or links; a script that depends on them can behave differently.

## Tested on a real Pi 3, and not

Reported working on a Pi 3 during development: save states, Bluetooth, the menu and a gamepad in games, and
the WarpOS program UltimatePPC (on RC44). iGame no longer raises alert 0100 000F (on RC50).

Still open:

- Sound and USB while the PowerPC is busy need more testing.
- Warp3D does not have a confirmed working setup yet.
- USB MIDI input, .hdf start-up and the USB partitions still need confirming.
- Saving the settings works in the emulator; it needs confirming on a real Pi 3.
- Starting from a USB drive was tested in an emulator only.
- With Neptune on, the menu key in AmigaOS is F11, not F12: Neptune's keyboard driver in CaffeineOS gives F12 as Right Amiga.
- With Neptune on, our USB taking over when a game starts still needs testing on a real Pi 3.
- The ROM's own USB driver (Neptune) is off by default and experimental.

## Installing

Copy `kernel8.img` to the FAT partition of the SD card, or give it another name and set `kernel=` to that
name in `config.txt`. Keep the old kernel to go back to. Kickstart and AmigaOS are not included.

Source, licences and credits: see THIRD_PARTY_NOTICES.md and `machine/MERGE_PROVENANCE*.txt`.
Please support Emu68 and AGA-Storm too.
