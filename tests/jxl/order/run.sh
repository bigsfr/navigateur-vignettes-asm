#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
d="$root/tests/jxl/order"; tmp=$(mktemp -d)
nasm -f elf64 -I"$root/" "$d/probe.asm" -o "$tmp/order.o"
nasm -f win64 -I"$root/" "$d/probe.asm" -o "$tmp/order.obj"
cc -O2 "$d/probe.c" "$tmp/order.o" -o "$tmp/order"
python3 "$d/test_order.py" "$tmp/order"
