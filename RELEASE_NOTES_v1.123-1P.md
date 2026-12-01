# FRF EMU68AGA Bare Metal — Pi 3 v1.123-1P

## USB mouse wheel, expanded POST and AGA-Storm update

Future Retro Fusion's standalone Raspberry Pi 3 bare-metal release, based on the hardware-tested RC22 mouse-wheel implementation and the final expanded POST build. This is an FRF release, not an official Emu68 or AGA-Storm distribution.

### New features and improvements

- USB mouse wheel operation confirmed on a physical Raspberry Pi 3B with the user's wireless mouse receiver in RC22.
- Pi 4-derived HID mouse decoding, including standard four-byte and packed 12-bit X/Y reports, improved receiver identification, descriptor-validated report mode and automatic boot-protocol fallback.
- NewMouse-compatible wheel events ($7A/$7B), with bounded keyboard queue insertion.
- Expanded Pi 4-style POST: version/date, AGA and ROM readiness, keyboard/mouse/gamepad/HID counts, DWC2 host status, USB identities, storage capacity, mouse report mode and wheel events, boot timing from splash to handoff. Compact display retained at smaller framebuffer sizes.
- Correct FRF v1.123-1P version in POST and boot footer; existing two-second POST hold preserved.
- Partial AGA-Storm 1.123-1 integration, native AGA rendering, display scaling/scanline controls and accumulated OSD improvements.
- Virtual floppy and guest reset improvements; experimental WHDLoad snapshot/save-state controls.

### Installation (existing working FRF Pi 3 SD card)

1. Download the ZIP and verify it against SHA256SUMS.txt.
2. Back up the existing FAT boot partition, particularly kernel8.img and config.txt.
3. Extract kernel8.img from the ZIP to the FAT boot partition, replacing only the Pi 3 kernel. Ensure your existing [pi3] configuration selects kernel=kernel8.img.
4. Retain the existing boot firmware, config.txt, ROMs and Amiga partitions. For a shared Pi 3/Pi 4 card, leave the [pi4] kernel and configuration unchanged.
5. Safely eject, insert into the Pi 3 and boot. The POST should identify FRF v1.123-1P.
6. Use an AmigaOS NewMouse-compatible wheel handler (such as FreeWheel) and a wheel-aware application, e.g. a Directory Opus lister, to test scrolling.
7. If necessary, restore your backed-up kernel.

This is a kernel upgrade, not a complete bootable SD image. No Kickstart ROM, AmigaOS, commercial games or Amiga disk images are supplied.

OSD: Left Ctrl + Left Alt + F12 (or Left Ctrl + Left Shift + F12). Arrow keys navigate; Enter selects; Escape/F12 closes. Host reset: Ctrl + Left Shift + F11. Enable MONITOR for mouse diagnostic counters.

### Known limitations and testing

Save states remain experimental and are not consistently reliable across WHDLoad titles. AGA-Storm 1.123-1 integration is partial. USB compatibility varies by device. RC22 wheel operation is hardware-confirmed; the final POST build has passed compilation, checksum and mouse decoder regression tests. Not every peripheral, title or display mode has been tested.

### Downloads and source

- EMU68AGA-Pi3-v1.123-1P.zip — kernel8.img, release notes and licence notices.
- FRF_EMU68AGA_v1.123-1P_SOURCE.tar.gz — matching source, build instructions and notices.
- SHA256SUMS.txt — SHA-256 verification of both archives.

Build configuration: AArch64 big-endian, Pi 3 DWC2 / TinyUSB on CPU1, distribution build enabled, USPi not linked, AGA diagnostic/profiling flags off. See docs/BUILD_1.123-1P.md for details.

### Acknowledgements

AGA-Storm / AGA-PiStorm by Astair86 and contributors; Emu68 by Michal Schulz and contributors; UAE/WinUAE/E-UAE, PiStorm and TinyUSB authors and testers. Original notices and licences are retained; FRF claims only its own contributions. See THIRD_PARTY_NOTICES.md and USB-LICENSING.md.

Please support the upstream projects independently:
- https://astair86.itch.io/aga-storm
- https://github.com/michalsc/Emu68
- https://github.com/michalsc/VideoCore.card
- https://github.com/hathach/tinyusb

Future Retro Fusion — https://www.futureretrofusion.com
