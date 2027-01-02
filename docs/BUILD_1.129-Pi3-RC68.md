# Building 1.129-Pi3 RC68

You need an AArch64 **big-endian** GCC (the published build used Arm GNU Toolchain 15.3.Rel2, `aarch64_be-none-linux-gnu`),
CMake and Emu68's usual build tools. From the root of the repository:

```sh
export SOURCE_DATE_EPOCH=1798243200
cmake -S machine/Emu68 -B build \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/machine/Emu68/toolchains/aarch64_be-arm-gnu.cmake" \
  -DVARIANT=pistorm-classic -DAGA_PI3=ON -DAGA_PISTORM="$PWD/machine" -DFRF_VIRTUAL_AGA=ON \
  -DFRF_PPC_TRIAL=ON -DFRF_USB_HOST=ON -DFRF_USB_NATIVE_DWC2=ON -DFRF_USB_TINYUSB=ON -DFRF_TINYUSB_MSC_WRITE=ON \
  -DFRF_DISTRIBUTION_BUILD=ON -DFRF_RTG_HANDOFF=ON -DFRF_SNAP_DEV_CAPTURE=ON \
  -DAGA_DIAG=OFF -DAGA_PROBES=OFF -DFRF_USB_DIAG_HOLD=OFF
cmake --build build -j8
gzip -dc build/Emu68.img.gz > kernel8.img
```

The Amiga programs inside the kernel are included ready-made. Their sources are in `amiga/usbmass` and `amiga/usbfolder`;
their `build.sh` needs `m68k-amigaos-gcc`
and, for `update.c`, the AmiSSL 5 SDK.

`firmware_ps32_bcm2712.bin.gz` of Emu68 26.0 is left out: its licence covers official Emu68 only. It is for a Raspberry Pi 5
on a PiStorm32, which this version is not for.
