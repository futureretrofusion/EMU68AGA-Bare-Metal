#!/bin/bash
# make-kickstarts.sh <output> "<name>" <rom file> ["<name>" <rom file> ...]
# Puts up to 8 Kickstart ROMs (256 KB to 2 MB each, 10 MB together) into one file
# for the "initramfs" line of config.txt. The first one is the one that starts.
set -e
out=$1; shift
list=$'KICKSTARTS\n'; : > "$out"; n=0
while [ $# -ge 2 ]; do
    kb=$(( $(stat -Lc %s "$2") / 1024 ))
    case $kb in 256|512|1024|2048) ;; *) echo "$2: $kb KB is not a Kickstart ROM" >&2; exit 1;; esac
    cat "$2" >> "$out"; list+="$kb $1"$'\n'; n=$((n+1)); shift 2
done
[ $n -ge 1 ] && [ $n -le 8 ] && [ $(stat -c %s "$out") -le 10485760 ] || { echo "1 to 8 ROMs, 10 MB together" >&2; exit 1; }
printf %s "$list" >> "$out"; echo "$out:"; printf %s "$list" | tail -n +2
