#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
d="$root/tests/jxl/idct64"; tmp=$(mktemp -d)
nasm -f elf64 -I"$root/" "$d/probe.asm" -o "$tmp/idct.o"
nasm -f win64 -I"$root/" "$d/probe.asm" -o "$tmp/idct.obj"
cc -O2 "$d/probe.c" "$tmp/idct.o" -o "$tmp/idct"
python3 "$d/test_idct.py" "$tmp/idct"
