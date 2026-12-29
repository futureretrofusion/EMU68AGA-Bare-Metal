# EMU68AGA Bare Metal — Pi 3 v1.124 RC4 (Direct RTG Grid Fix)

**Hardware verified 10 December 2026:** Pi 3 user confirmed the fine mesh/grid on direct Picasso96 RTG output is fixed.

## Symptom
- Regular dark grid over direct VideoCore/Picasso96 RTG games, including 1943 and Skate Rock.
- Native RGB and RGB-to-RTG were clean; Pi 4 bare metal was unaffected.
- Scaler tooltype and RC3C kernel experiments did not solve it.

## Working VideoCore fix
- Built VideoCore.card **1.5** from upstream michalsc/VideoCore.card commit e49193a.
- On Pi 3 VC4, initialise the P96 scaling filter from the same eleven verified coefficients as AGA RGB-to-HDMI.
- No change to pixel-format conversion, P96 memory layout, Pi 4 VC6, or native AGA code.
- P96 monitor and existing RTG mode database need no replacement.
- Attribution remains with upstream VideoCore.card; we publish a minimal Pi 3 compatibility patch.

## RC4 POST / soft reset
- Retain RC3B warm-reset and AGA/P96 ownership logic without importing failed RC3C modifications.
- POST identifier changed from 1.124-Pi3 RC3B WR TEST to 1.124-Pi3 RC4 RTG.

## Installation / rollback
Install both files from releases/v1.124-Pi3-RC4-RTG-GridFix/:
1. FAT boot: kernel8-pi3-v1124-rc4-rtg-grid-fix.img.
2. Workbench:Libs/Picasso96/VideoCore.card.
Set only the [pi3] kernel selector in FAT config.txt to the RC4 image.
Rollback: use RC3B kernel and restore original VideoCore.card 1.5.
Leave Kickstart, RDB, Picasso96 modes and Pi4/Pi5 selections unchanged.

## Verification
- User confirmed the patched VideoCore 1.5 driver removes the direct RTG grid on Pi 3 hardware.
- RC4 kernel built and its new POST identifier verified in the binary.
- Regression tests passed: RTG PAL gate, 56k native blank frames, RC3B warm P96 reclaim.
- Hardware verification of RC4 POST label itself requires booting the newly built kernel.
- Unmodified third-party applications receive no FRF branding.
