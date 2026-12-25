#!/bin/sh
set -eu
[ "$#" -eq 1 ] || { echo "usage: $0 raw-test.jxl"; exit 2; }
input=$(realpath "$1")
root=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
d="$root/tests/jxl/pixels"; tmp=$(mktemp -d)
for pair in 'dc_prefix prefix' 'ac_metadata acmeta' 'ac_group acgroup' 'ac_global acglobal'; do
 set -- $pair; p="$root/tests/jxl/$1"
 nasm -f elf64 -I"$root/" "$p/probe.asm" -o "$tmp/$2.o"
 cc -O2 "$p/probe.c" "$tmp/$2.o" -o "$tmp/$2"
done
nasm -f elf64 -I"$root/" "$root/tests/jxl/dc_group/header.asm" -o "$tmp/header.o"
cc -O2 "$root/tests/jxl/harness_vardct_header.c" "$tmp/header.o" -o "$tmp/header"
nasm -f elf64 -I"$root/" "$d/probe.asm" -o "$tmp/recon.o"
nasm -f win64 -I"$root/" "$d/probe.asm" -o "$tmp/recon.obj"
cc -shared -fPIC "$d/shim.c" "$tmp/recon.o" -o "$tmp/recon.so"
nasm -f elf64 -I"$root/" "$d/filters.asm" -o "$tmp/filters.o"
nasm -f win64 -I"$root/" "$d/filters.asm" -o "$tmp/filters.obj"
cc -shared -fPIC "$d/filtershim.c" "$tmp/filters.o" -o "$tmp/filters.so"
JXL_PROBE_DIR="$tmp" JXL_TEST_FILE="$input" python3 "$d/test_native_pixels.py"
