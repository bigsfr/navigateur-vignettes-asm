#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
d="$root/tests/jxl/dc_prefix"
tmp=$(mktemp -d)
trap 'rm -f -- "$tmp/probe.o" "$tmp/probe.obj" "$tmp/probe"; rmdir -- "$tmp"' EXIT
nasm -f elf64 -I"$root/" "$d/probe.asm" -o "$tmp/probe.o"
nasm -f win64 -I"$root/" "$d/probe.asm" -o "$tmp/probe.obj"
cc -O2 "$d/probe.c" "$tmp/probe.o" -o "$tmp/probe"
python3 "$d/test_prefix.py" --probe "$tmp/probe" "$@"
