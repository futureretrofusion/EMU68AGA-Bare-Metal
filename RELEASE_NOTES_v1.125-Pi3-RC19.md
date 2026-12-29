# FRF EMU68AGA Bare Metal Pi 3 v1.125 RC19

**Experimental pre-release — 16 December 2026.**

Standalone bare-metal Raspberry Pi 3A+/3B/3B+ virtual Amiga/AGA.
No physical PiStorm board or Amiga motherboard required.

## USB hub functionality

* Native ARM TinyUSB/DWC2 hub startup improvements: downstream
  power-good scan, deferred attach, configurable hub support.
* Raised DWC2 software endpoint bookkeeping slots from 16 to 64
  (hardware host channels and split timing are unchanged).
* Pi 3B hardware observation on RC18: **USB keyboard and mouse both
  function through an external hub**, after the RC18 capacity fix.
* Joystick hot-plug on a built-in Pi 3 USB port has been observed.
* **Known limitation:** wireless gamepad receivers may work on built-in
  ports but fail when attached to an additional external hub (a similar
  issue exists on the Pi 4 branch). This is NOT a universal hub fix.
* USB mass-storage can enumerate without mounting as an Amiga volume:
  FRF usbmass.device unit 0, USB0 DOSDriver and L:fat95 may require
  installation or configuration. SHARED and USERFAT are independent
  SD-card volumes and need not be removed.

## Experimental LAN9514 Ethernet detection

* Native USB enumeration discovers the Pi 3B LAN9514 (0424:EC00).
* Pi 3B physical test of vendor-specific ID_REV read succeeded:
  IDREV=EC000002 and ERR=00000000.
* **No Ethernet connection:** MAC/PHY configuration, link status,
  Ethernet frame RX/TX, SANA-II bridge, DHCP and wired Internet are
  not implemented or claimed. Passive/read-only detection only.

## Selective upstream AGA-STORM v1.125 integration

* Mid-line DIW comparator correction from AGA-STORM v1.125.
* Reverse-branch budget stop from v1.125.
* Retains FRF native bare-metal chipset, TinyUSB, HDMI, RTG.
* **Not full AGA-STORM v1.125-1 feature parity.** See
  machine/MERGE_PROVENANCE_125.txt for what was ported.
* Emu68 core API version remains 1.1.0-beta.1.

## Automatic version and POST

* FRF v1.125 Pi3 RC19 shown consistently on POST, boot splash and
  revision badge from a single machine/VERSION manifest via CMake.
* Compact POST on the right of the native 1280x720p50 display; no
  redundant central debugging window in normal builds.
* Maintains USB/HID/MSC, hub and endpoint diagnostic counters.

## Test matrix

| Feature | Status |
|---|---|
| Big-endian AArch64 kernel build | Pass |
| Keyboard, XInput, descriptors, endpoint and version host tests | Pass |
| RC18 Pi 3B keyboard and mouse on USB hub | Physically observed |
| RC16 Pi 3B LAN9514 IDREV register read | Physically observed |
| This exact RC19 kernel cold boot on Pi 3B/CaffeineOS | Not yet confirmed |
| Ethernet data traffic, DHCP, wired network | Not implemented |
| Receiver/gamepad operation behind external hub | Unresolved |
| Automatic USB FAT32 volume mounting on Amiga side | Unresolved |

## Installing on an existing Pi 3 boot card

1. Back up your working Pi3 kernel and config.txt.
2. Copy kernel8-pi3-v1125-rc19-auto-post-TEST.img to the FAT32 boot.
3. In [pi3] config.txt, select
   kernel=kernel8-pi3-v1125-rc19-auto-post-TEST.img
4. Keep the correct Kickstart initramfs, overlays, HDMI 720p50,
   and existing Pi4/Pi5 entries.
5. Cold boot and confirm POST: FRF v1.125-Pi3 RC19.
Do not write the kernel to the entire SD card using dd.

## Source, license and disclaimer

This release is an **FRF experimental integration**, not an official
upstream AGA-STORM or Emu68 release. No Kickstart ROM, CaffeineOS,
AmigaOS, third-party HDF, games or WHDLoad titles are included.
See the full source tree at the release tag, LICENSE-FRF.md,
machine/LICENSE and THIRD_PARTY_NOTICES.md.

Kernel SHA256:
ff21c34efeea13e00e335d9b7ce74da1fa0ba5fe9d6755876b33fe3e531b8b5e
