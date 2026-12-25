#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
d="$root/tests/jxl/dc_group"
tmp=$(mktemp -d)
nasm -f elf64 -I"$root/" "$d/probe.asm" -o "$tmp/dcgroup.o"
nasm -f win64 -I"$root/" "$d/probe.asm" -o "$tmp/dcgroup.obj"
cc -O2 "$d/probe.c" "$tmp/dcgroup.o" -o "$tmp/dcgroup"
nasm -f elf64 -I"$root/" "$root/tests/jxl/dc_prefix/probe.asm" -o "$tmp/prefix.o"
cc -O2 "$root/tests/jxl/dc_prefix/probe.c" "$tmp/prefix.o" -o "$tmp/prefix"
nasm -f elf64 -I"$root/" "$d/header.asm" -o "$tmp/header.o"
cc -O2 "$root/tests/jxl/harness_vardct_header.c" "$tmp/header.o" -o "$tmp/probe"
python3 "$d/test_group.py" "$tmp" "$tmp" "$@"
