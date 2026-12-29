#!/bin/bash
# FRFFolder with the m68k-amigaos gcc
set -e; cd "$(dirname "$0")"; P=/opt/amiga/bin/m68k-amigaos
$P-gcc -m68020 -Os -fomit-frame-pointer -Wall -nostdlib -fno-builtin -fno-toplevel-reorder -o FRFFolder FRFFolder.c
ls -la FRFFolder
