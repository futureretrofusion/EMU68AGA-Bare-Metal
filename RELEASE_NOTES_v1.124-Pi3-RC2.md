# FRF EMU68AGA — Pi 3 v1.124 RC2 (RTG Guarded)
Release candidate / hardware trial — 8 December 2026

## Symptoms addressed
- **v1.123-1P:** While WHDLoad/native AGA video briefly blanked (for example, zero-DMA frames), the P96/RTG desktop could become visible through the game.
- **v1.124 RC1:** The stronger native HVS hold prevented those RTG flashes, but could keep the native/blank/white display selected *after* AGS or a native application exited, preventing the expected return to RTG Workbench.

## RC2 fix
- While the WHDLoad/native sandbox is active, preserve native HVS ownership through arbitrarily long temporary blank periods; ignore offscreen P96 display-list flips as a reason to take over HDMI.
- After the sandbox has ended, permit hand-back to a **validated** P96 desktop only after **75 consecutive inactive/flat native frames** (about 1.5 seconds at 50 Hz). Reset the counter when real native picture data returns.
- A flat COLOR00-only native screen without bitplane picture data is no longer sufficient by itself to hold the native output forever once the sandbox is closed and a validated RTG desktop is available.
- Retain explicit RTG return and warm-reset/PAL-gate protection. No changes to AGA-Storm 1.124 clock, BEAMCON0 geometry, Paula audio divisor or USB implementation.
- Boot version string updated to `1.124-Pi3 RC2`.

## Validation and status
- Cross-compiled the Pi 3 AArch64 big-endian kernel successfully.
- RC2 native blank/exit guard and R149B/R149C/R150A/R150B/RC11 RTG regression tests pass; 400 PAL/NTSC clock/audio transitions pass.
- Installed and selected on the user's Pi 3 test SD card, with v1.123-1P retained for rollback. **RC2 gameplay/HDMI exit behaviour is not yet confirmed by a completed on-device test**. Please report AGS exit, WHDLoad long blank frames, RTG desktop return and Lionheart sea scrolling.
- During the same testing period, Work and WHDLoad PFS3 root metadata became unreadable. Six damaged sectors were restored from matching backups, and the card booted normally again on v1.123-1P. **No causal connection to RC2 has been established**; this incident is not claimed as an RC2 fix.

## Installation
For **Raspberry Pi 3 only**: copy `kernel8-pi3-v1124-rc2-rtg-guarded.img` to the FAT boot partition and set `[pi3]` `kernel=kernel8-pi3-v1124-rc2-rtg-guarded.img` in `config.txt`. Retain the working `kernel8-pi3-v1123-1p.img` for rollback. Do not change the Pi 4/Pi 5 sections. Kickstart ROM and AmigaOS/AGS files are not distributed.

Kernel SHA-256: `c322b5d819fce3652f1f8006e2047dc02b2569933e392daec14099797640bc16`.

Source changes: `machine/arm/aga_hvs.c`, `machine/arm/frf_rtg_handoff.h`, `machine/Emu68/src/raspi/start_rpi64.c`; new regression test in `tests/test_pi3_v1124_rc2_handoff.c`. The included `PI3_RC2_VS_RC1.patch` shows the exact changes against RC1.
