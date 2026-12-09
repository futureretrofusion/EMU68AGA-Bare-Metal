# EMU68AGA Bare Metal — Pi 3 v1.124 RC3 Soft Reset Fix

**Status:** Pi 3 hardware soft-reset fix, 9 December 2026; based on RC2.
The packaged kernel retains the exact identifying label `1.124-Pi3 RC3B WR TEST`.

## Reported symptoms
Guest soft reset could freeze RTG output, remain black until AGS displayed its menu, and fail to return to RTG Workbench after quitting AGS.
Cold boot and full ARM reset were not affected.

## Fix
- Revoke stale pre-reset P96 display ownership and saved HVS lists.
- Present native AGA/RGB framebuffer, including early COLOR00-only boot screens, rather than forcing black.
- Accept a fresh validated Picasso96 display-list claim after the reset-native phase.
- Require genuine native picture data before re-taking HDMI from the returned RTG desktop.
- Log when the reset PAL handoff gate releases to P96.

## Verification
- Built successfully for big-endian ARM64 Pi 3 / PiStorm Classic.
- Host regression tests passed: reset PAL gate, RC2 native blank-frame guard, and RC3B fresh-P96 re-claim.
- Pi 3 user confirmed soft reset now shows native RGB boot video rather than a frozen/black RTG screen.
- **Not separately confirmed:** quitting AGS back to RTG Workbench after warm reset. Do not treat this remaining case as hardware-verified.
- No changes to JIT, USB, Kickstart, AmigaOS picture datatypes, Pi 4 or Pi 5.

## Install / rollback
Copy `kernel8-pi3-v1124-rc3b-warmreset-handoff-TEST.img` into the FAT boot partition.
Set `[pi3]` to `kernel=kernel8-pi3-v1124-rc3b-warmreset-handoff-TEST.img` in `config.txt`.
For rollback, use `kernel=kernel8-pi3-v1124-rc2-rtg-guarded.img`.
Keep the existing Pi4/Pi5 sections and all Amiga RDB partitions untouched.
The original RC2 kernel should remain available.

This is a focused soft-reset display fix. The separate Workbench background/picture.datatype issue is not part of this change.
