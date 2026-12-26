#!/bin/bash
set -euo pipefail
# Usage: bash reproduce.sh /path/to/clean/V82/sources /new/private/workdir
here=$(cd "$(dirname "$0")" && pwd)
src=$(realpath "$1")
mkdir "$2"; cd "$2"
( cd "$src"; sha256sum -c "$here/base-sha256.txt" )
mkdir aa dd
cp -R "$src" v83
( cd v83; patch -p1 < "$here/changes.patch" )
for b in aa dd; do d=$src; test "$b" != dd || d=$PWD/v83
 PYTHONPATH="$d/tests/bench82" python3 -c 'from run import *;import sys;build(pathlib.Path(sys.argv[1]).resolve())' "$PWD/$b"
done
PYTHONPATH="$src/tests/bench82" python3 -c 'from run import *;im=make_image(1920,1080);im.save("a.tif",compression="tiff_lzw");im.save("l.webp",lossless=True);im.save("v.webp",quality=80)'
python3 "$here/compare.py"; python3 "$here/extra.py"
