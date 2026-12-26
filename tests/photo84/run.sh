#!/usr/bin/env bash
# Cloud/CI x86-64 AVX2, NASM, cc, nm, Python 3 + NumPy/Pillow (WebP/LCMS).
# OLD = unmodified V83 tree; NEW = patched tree containing this test directory.
set -euo pipefail
[ "$#" -eq 2 ] || { echo "usage: $0 V83_ROOT V84_ROOT"; exit 2; }
old=$(realpath "$1"); new=$(realpath "$2")
t=$(mktemp -d); trap 'rm -rf -- "$t"' EXIT
cd "$new"; h="$new/tests/photo84"
python3 "$h/fixtures.py" "$t/fixtures"
python3 "$h/alpha_fixtures.py" "$t/fixtures"
python3 "$h/build.py" "$old" "$t/base"
python3 "$h/build.py" "$new" "$t/candidate"
python3 "$h/verify.py" "$t/base/entry" "$t/candidate/entry" "$t/fixtures" 7
(cd tests/webp && nasm -f elf64 -I "$new/" harness_vp8.asm -o "$t/raw.o")
cc -O2 -no-pie tests/webp/harness.c "$t/raw.o" -o "$t/raw"
cc -O2 -no-pie "$h/guard.c" "$t/raw.o" -o "$t/guard"
python3 "$h/raw_verify.py" "$t/raw" "$t/fixtures"
for param in "normal 1" "tiny-budget 0" "alpha-budget 0" "expired 0" "work-cap 3" "output-cap 2" "short-header 0" "partial-file 4"; do
    read -r mode status <<<"$param"
    "$t/guard" "$t/fixtures/extended2048.webp" "$mode" "$status"
done
python3 tests/test_webp_alph_reserved.py
python3 tests/png_thumbnail/test_entry.py
