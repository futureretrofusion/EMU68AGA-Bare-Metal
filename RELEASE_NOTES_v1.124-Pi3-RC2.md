# FRF EMU68AGA Bare Metal — Pi 3 v1.124 RC2 (RTG guarded handoff)

**Release status:** Pi 3 hardware test candidate, 8 December 2026. Based on the RC1 chipset-timing update. This is a community development release, not an official upstream Emu68/AGA-Storm release.

## Symptoms addressed

On v1.123-1P, **RTG desktop pixels could briefly show through native AGA/WHDLoad video**, especially during game blank frames and screen transitions. RC1 held the native video plane more aggressively to prevent this, but **sometimes held it too long after a game or AGS exited**, causing a blank/flat native screen to remain instead of returning to RTG Workbench. RC2 balances those cases.

## RC2 fix

- **Protect native WHDLoad output during blank frames:** while the native-game sandbox is active, background P96/RTG page flips cannot take the HDMI display away from AGA, including during extended blanking.
- **Release after an actual native exit:** once the sandbox has ended and a validated RTG desktop is present, allow the native display to yield after 75 consecutive inactive or flat COLOR00-only frames (approximately 1.5 seconds at PAL 50 Hz). Genuine native picture data resets the countdown.
- Retain the PAL-reset gate, explicit RTG return handling and the existing screen-claim safeguards.
- Preserve RC1's **AGA-Storm 1.124 PAL/NTSC clock, BEAMCON0 geometry, Paula sample-divisor and frame-pacing work** unchanged. No USB, core chipset or audio source changes in RC2 relative to RC1.

## WHDLoadWrapper: optional compatibility tool, not a requirement

**WHDLoadWrapper is not absolutely necessary** for this build. Many games and AGS/WHDLoad setups run without it. Use it **only when a particular game or setup exhibits a problem** that a compatibility workaround can address. It should not be installed or enabled indiscriminately.

The long-term goal is **original Amiga chipset behaviour and timing parity within AGA-Storm itself**—including Copper, blitter, DMA, raster/video and audio timing—so that compatibility wrappers and per-game workarounds become progressively redundant. This is a development goal, **not a claim of cycle-exact chipset parity today**. Lionheart's scrolling/water timing defects are useful regression cases for this effort.

## Pi 3B video performance

On the **stock-clock Raspberry Pi 3B, without overclocking**, testing has shown **noticeably smoother native video rendering** than earlier builds. The practical improvement is in perceived frame stability and handoff behaviour, not a claim that the Pi 3 CPU has become faster or that every title runs perfectly. No controlled frame-time benchmark is supplied with this release, so this observation should be treated as user-reported hardware experience rather than a quantified performance guarantee. The 1.124 timing and 50 Hz frame-pacing work provides a basis for further verification.

## Verification and limits

- Big-endian AArch64 Pi 3 kernel built successfully.
- Six RTG/native handoff regression suites pass, including long blanking, RTG flip protection, native exit and PAL reset scenarios.
- 400 PAL/NTSC timing/audio mode transitions passed the host test.
- RC2 was selected on the Pi 3 test SD card and its kernel bytes verified; full on-hardware video/AGS regression results remain pending.
- During a separate AGS test cycle, the SD card's **Work:** and **WHDLoad:** PFS3 metadata became unreadable. Six metadata sectors were restored from verified backups and the card booted again. **The cause was not established; there is no evidence identifying RC2 as the cause.** Do not claim this video fix repairs filesystem corruption.

## Install / rollback

Copy `kernel8-pi3-v1124-rc2-rtg-guarded.img` to the FAT boot partition and set only:

```ini
[pi3]
kernel=kernel8-pi3-v1124-rc2-rtg-guarded.img
```

Retain `kernel8-pi3-v1123-1p.img` for rollback. Do not change the Pi 4 or Pi 5 configuration sections.

The release ZIP includes the Pi 3 binary, source delta and test. All original upstream/third-party licence obligations remain applicable.
