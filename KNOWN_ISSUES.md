# Known issues of 1.128-Pi3 RC50

This is an experimental version. What has and has not been tested is in the [release notes](RELEASE_NOTES_v1.128-Pi3-RC50.md).

- **Neptune** (the USB system in the CaffeineOS ROM) is off by default. With it on, the keyboard did not get
  its hotkeys (F12) back on a real Pi 3. Being worked on; leave Neptune off. `usb.neptune` in `cmdline.txt` must be gone too.
- **PowerPC** is on at power-on. Only WarpOS programs use it. Save states are not available while it is on. Sound and USB
  under a heavy PowerPC load need more testing. Warp3D has no confirmed working setup yet.
- **Starting from a folder on a USB drive** needs a Kickstart with the fat95 file system, and Neptune off.
- **Save settings** needs a writable FAT partition: `dtoverlay=sdhc,unit0=rw` in `config.txt`.
- WHDLoad compatibility varies by game and demo.
