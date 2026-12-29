#!/bin/bash
# usbmass.device for the ROM board, and its header for the kernel
set -e; cd "$(dirname "$0")"; P=${P:-/opt/amiga/bin/m68k-amigaos-}
${P}gcc -m68020 -Os -fomit-frame-pointer -nostdlib -nostartfiles -noixemul -fno-toplevel-reorder -fno-builtin -std=gnu11 -Wall -Wno-pointer-sign -Wno-incompatible-pointer-types -Wno-discarded-qualifiers -Wno-unused -o usbmass.device usbmass.device.c -s
${P}objdump -h usbmass.device | sed -n 5,20p
