# Pi3 RC16 — AGA-STORM 1.123-1 selective test port

Base Pi3 RC15, donor Pi4 R152C b6e7e4d. This is a Raspberry Pi 3
VC4/TinyUSB/DWC2 build, not a Pi4 xHCI build.
The exact upstream 1.123-1 archive was reviewed. Native TinyUSB
already obtains HID report descriptor length from the configuration
descriptor, equivalent to upstream USBFIND's main change. USBFIND's
Poseidon fallback and upstream installer are not imported. Pi3
already uses three HVS pages and guarded alternate-list presentation,
the principle of the upstream OSD flicker correction.

NEW opt-in same-session snapshot runtime and OSD, ported from R152C:
register game slots via matching FRFSnap; CPU0/core3 rendezvous,
virtual CIA, CPU, AGA, validated Chip/Fast RAM capture and restore,
JIT invalidation and audio/video resync. 1.123-1 BaseMem protection
restricts Chip RAM restore to the slave's declared game region.
Pending or inserted virtual floppy media, active USB mass requests,
AHI, unsafe contexts and incompatible states are refused.
Four slots maximum, allocated from available guest Fast RAM (40 MiB
per slot; 64 MiB spare). No automatic lifecycle, disk persistence,
LAY3 allocation steering or cross-power-cycle load yet.
Guest allocation discovery is heuristic, not a proof of ownership.
Hardware behavior is unverified. TEST ONLY on backed-up media;
do not use with irreplaceable OS/data. Production option defaults OFF.

Cold boot this test kernel. Copy AMIGA/C/FRFSnap to C:.
From game drawer BEFORE starting WHDLoad:
  FRFSnap START
  FRFSnap STATUS
Start the game normally. Ctrl+Left Alt+F12 opens OSD. Select STATE
SLOT (up to registered count), SAVE STATE, play forward, then LOAD
STATE. Test repeated restore and exit to Workbench. After quitting:
  FRFSnap STOP
Slots are RAM-only; a reboot or STOP discards them. Do not expect
states to survive a reboot. If START fails capture exact error.
No automatic .ss files are created in this build.

Host tests passed for discovery, slot checks, readiness, 100000
pause transitions, chipset/CPU-CIA synthetic RAM roundtrips,
64 BaseMem guarded restores preserving a 256 KiB OS tail, and
previous floppy/wheel/OSD/PAL-reset/key regressions. No physical
Pi3 game has been tested. Keep prior working kernel backup.

Credits: AGA-STORM by Astair86, Emu68 by Michal Schulz, respective
contributors; FRF standalone adaptations retain upstream licences.
