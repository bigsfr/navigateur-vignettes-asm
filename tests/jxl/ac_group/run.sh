#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
tmp=$(mktemp -d)
for pair in 'dc_prefix prefix' 'ac_metadata acmeta' 'ac_group acgroup' 'ac_global acglobal'; do
 set -- $pair
 d="$root/tests/jxl/$1"
 nasm -f elf64 -I"$root/" "$d/probe.asm" -o "$tmp/$2.o"
 nasm -f win64 -I"$root/" "$d/probe.asm" -o "$tmp/$2.obj"
 cc -O2 "$d/probe.c" "$tmp/$2.o" -o "$tmp/$2"
done
nasm -f elf64 -I"$root/" "$root/tests/jxl/dc_group/header.asm" -o "$tmp/header.o"
cc -O2 "$root/tests/jxl/harness_vardct_header.c" "$tmp/header.o" -o "$tmp/probe"
python3 "$root/tests/jxl/ac_group/test_ac.py" "$tmp" "$tmp"
