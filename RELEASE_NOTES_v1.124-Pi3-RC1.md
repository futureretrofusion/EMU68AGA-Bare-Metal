# FRF EMU68AGA Bare Metal — Pi 3 v1.124 RC1

## Frame blanking, RTG handoff and AGA-Storm 1.124 timing update

This public pre-release builds on the stable FRF v1.123-1P Pi 3 release. It incorporates selected Pi 4 video improvements and the AGA-Storm 1.124 crystal-clock correction. This is a partial integration, not a complete upstream merge or official Emu68/AGA-Storm distribution.

### Changes

- R149B: retain native HDMI ownership through intentional bitplane blanking; continue presenting completed frames, including COLOR00, instead of exposing the RTG desktop or freezing a page.
- R149C: detect restoration of desktop VBR and Copper context when leaving WHDLoad, including NoVBRMove cases; support explicit display-only return.
- R150A/B: qualify native takeover to preserve WHDLoad launch requesters and allow native application screens sharing desktop Copper context.
- R159A: separate PAL/NTSC frame geometry from the reset-selected crystal clock. BEAMCON0 changes geometry without incorrectly changing the emulated clock or Paula audio sample divisor.
- Retain Pi 3 warm-reset PAL protection, expanded POST display, working RC22 mouse wheel decoder, existing USB keyboard/gamepad/mass-storage support and experimental save-state controls.
- POST and boot footer identify v1.124-Pi3 RC1.

### Verification

Host software tests passed: 27,000 blank/native-frame observations across three suites, 10,000 requester frames, four simulated launch/exit cycles, native-screen visibility and PAL warm-reset regressions, 400 PAL/NTSC geometry changes preserving the crystal/audio divisor, 50,000 colour clocks of deterministic save-state replay, and RC22 mouse decoding. The ARM64 big-endian distribution kernel compiled successfully and its SHA-256 was verified after installation on the development card.

Physical HDMI, WHDLoad and audio verification of this candidate remains pending. The previous RC22 mouse-wheel implementation was confirmed on real Pi 3B hardware; USB source is unchanged in this candidate.

### Installation (existing working FRF Pi 3 card)

1. Download the kernel ZIP and verify its checksum against SHA256SUMS.txt.
2. Back up the FAT boot partition, particularly kernel8.img and config.txt.
3. Extract kernel8.img into the FAT boot partition; replace only the Pi 3 kernel.
4. Retain config.txt, firmware, ROMs and Amiga storage. On shared Pi 3/Pi 4/Pi 5 cards, retain the Pi 4 and Pi 5 kernels and their configuration.
5. Safely eject and boot the Pi 3; check POST for v1.124-Pi3 RC1.
6. Test previously affected games/demos, WHDLoad launch and exit to Workbench, PAL/NTSC scrolling and audio, and the mouse wheel.
7. Restore the backed-up kernel if any regression occurs.

This is a kernel upgrade, not a bootable SD image. No commercial Kickstart ROMs, AmigaOS or game disk images are included. Save states remain experimental. USB device compatibility varies.

OSD: Left Ctrl + Left Alt + F12, alternatively Left Ctrl + Left Shift + F12. Host reset: Ctrl + Left Shift + F11.

### Source and licences

Matching source and build instructions are included as a separate archive. The build uses the independent DWC2/TinyUSB host with distribution mode enabled, USPi not linked and AGA diagnostic/profiling modes disabled. Build instructions follow docs/BUILD_1.123-1P.md (same configuration).

Thanks to Astair86 and AGA-Storm contributors, Michal Schulz and Emu68 contributors, UAE/WinUAE/E-UAE authors, PiStorm, TinyUSB and the Amiga community. Original notices and licences are retained; FRF claims only its own contributions.

- https://astair86.itch.io/aga-storm
- https://github.com/michalsc/Emu68
- https://github.com/michalsc/VideoCore.card
- https://github.com/hathach/tinyusb

Previous stable release: [v1.123-1P](https://github.com/futureretrofusion/EMU68AGA-Bare-Metal/releases/tag/v1.123-1P).

Future Retro Fusion — https://www.futureretrofusion.com
