# Pi3 RC15 — selective Pi4/AGA-STORM 1.123 feature port

Target: Raspberry Pi 3 (A53, VC4, native FRF TinyUSB/DWC2).
Base: Pi3 RC14 cd63574. Donor: Pi4 R151A/B (2edee7a/51f4992),
R147, R148 and R149A. Do not install Pi4 R151B on a Pi3.

Ported: Paula INTREQ bit14 IPL6, RESET IPL-zero publication,
atomic beam snapshot and same-line interpolation (no Pi4 spin
pacing), adjustable horizontal/vertical Sharp filter via Pi3 OSD,
trusted internal chipset serializer, independent Pi3 snapshot
version, bounded PackBits and WHDLoad range manifest validator.

Retained: Pi3 scroll wheel and HUD, existing expanded OSD including
volume, mute, display detail, disk slots, reset and state slots;
FRF native USB and VC4 HVS, existing PAL/RTG reset path. No xHCI
or PiStormAGA USB imports. RC13 DF1 and RC14 wheel hardware status
remain unverified.

Save-state limitation: serializer/codec/manifest tests pass on the
Pi3 portable core. They are not connected to live capture or restore;
unused routines may be removed by linker GC. SAVE/LOAD remain NO ENGINE.
Still required: WHDLoad startup/cleanup hooks, game allocation
ownership and mapping, coordinated CPU/chipset/CIA pause, CPU/JIT
and RAM restore, atomic persistent .ss files in game directories.
This is a selective 1.123 port, not full parity. Pi4 RTG ownership
heuristics and remaining 1.123 core changes require separate adaptation.

Tests: real core IRQ, beam (142102 CCK), snapshot (50000 CCK replay),
PackBits, range validator, softness (55462 combinations), existing
floppy, wheel, OSD, PAL/RTG reset and reset chords. Pi3 hardware
not tested; keep previous known-working kernel. No SD modifications.
