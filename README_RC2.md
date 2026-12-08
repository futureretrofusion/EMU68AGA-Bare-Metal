# FRF Pi 3 v1.124 RC2 — RTG guarded handoff (hardware trial)
Build date: 2026-12-08
Purpose: Keep the AGA-Storm 1.124 clock and audio timing improvements,
while fixing the overly strong native HVS hold observed on Pi 3 in RC1.

Changes against 1.124 RC1:
- WHDLoad native sandbox can hold its HVS plane through arbitrary blank frames
  and blocks background P96 display-list flips from stealing HDMI.
- An exited non-sandbox native screen is allowed to release HDMI after 75
  consecutive inactive/flat COLOR00-only frames (~1.5 seconds at 50 Hz),
  and ONLY if a validated RTG desktop list is available.
- Native video with real picture data continues uninterrupted; normal
  PAL-reset gate, Intuition/P96 screen-claim rules and RTG explicit return
  logic from RC1 are retained.
- Boot label changed to "FRF v1.124-Pi3 RC2".
- NO change to core/src/custom.c, audio.c, arm/aga_glue.c or USB source:
  R159A crystal strap, BEAMCON0 geometry, Paula sample divisor and 50Hz
  frame pacing of v1.124 are identical.
- No WHDLoad or AmigaOS modifications are required for the kernel trial.

Host checks:
- Native blank/exit state machine including COLOR00-only after AGS,
  long WHDLoad game blanking, 100 short blank episodes, PAL reset guard.
- Existing R149B, R149C, R150A, R150B and RC11 RTG-PAL tests.
- 1.124 PAL/NTSC audio and clock test (400 BEAMCON0 toggles) PASS.
- Big-endian AArch64 GCC 15.3.1 kernel built successfully; image checksum
  and release label verified.
NOT yet proven on actual Pi 3 HDMI, AGS and WHDLoad use. A software PASS
does not establish that the white screen is completely resolved.

Use only on Raspberry Pi 3. For testing on an existing FAT boot partition
copy kernel8-pi3-v1124-rc2-rtg-guarded.img to the root and change only
[pi3] kernel=... in config.txt. Retain the known-working 1.123-1P binary.
Rollback: restore [pi3] kernel=kernel8-pi3-v1123-1p.img.
Leave Pi 4 and Pi 5 sections unchanged.
FRF source contributions GPL-compatible, upstream licences and notices
in the corresponding RC1 and v1.123-1P source archives.
