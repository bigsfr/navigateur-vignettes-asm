#!/bin/sh
# Usage: run.sh /absolute/path/to/unmodified/V83/sources [optional existing work dir]
# Dependencies: NASM, cc, objcopy, Python 3 + NumPy/Pillow. Linux x86-64/AVX2.
set -eu
S=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd); R=$(CDPATH= cd -- "$S/../.." && pwd)
BASE=$(CDPATH= cd -- "$1" && pwd); W=${2:-$(mktemp -d)}
mkdir -p "$W"; W=$(CDPATH= cd -- "$W" && pwd); cd "$W"
A=${NASM:-nasm}
"$A" -I "$BASE/" -f elf64 "$S/wrap.asm" -o base.o
"$A" -I "$R/" -f elf64 "$S/wrap.asm" -o candidate.o
cc -O2 -no-pie "$S/check_rows.c" candidate.o -o rows
./rows
cc -O2 -no-pie "$R/tests/png_stream/probe.c" base.o -o base.probe
cc -O2 -no-pie "$R/tests/png_stream/probe.c" candidate.o -o candidate.probe
python3 "$S/invalid.py" "$W/base.probe" "$W/candidate.probe"
objcopy --redefine-sym DecodePngThumbNative=BaseDecodePngThumbNative --redefine-sym TestUnfilterRow=BaseTestUnfilterRow base.o pair-base.o
cc -O2 -no-pie "$S/pair.c" pair-base.o candidate.o -o pair
python3 "$S/scenes.py" fixtures
python3 "$S/paired.py" "$W/pair" "$W/fixtures" 15 > timings.jsonl
echo "Timings: $W/timings.jsonl"
