#!/usr/bin/env python3
"""Captures RGBA realistes via harnais capacites reelles (pix 4 Mio,
work 16 Mio, GrowBuffer arrondi Mio, max 4 essais = DecodeViaDecoder).
Pixel-exact contre Pillow pour les cas valides ; rc/detail/src verifies
pour les cas limites pre-IDAT."""
import json, os, re, subprocess, sys
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
HERE = os.path.dirname(os.path.abspath(__file__))
NASM = os.path.expanduser("~/workspace/tools/nasm/nasm")
if not os.path.exists(NASM):
    NASM = "nasm"

def build():
    subprocess.run([NASM, "-f", "elf64", "tests/png/harness_lib.asm",
                    "-o", "tests/png/harness_lib.o"], cwd=ROOT, check=True)
    subprocess.run(["gcc", "-O2", "tests/png/harness_caps.c",
                    "tests/png/harness_lib.o", "-o", "tests/png/harness_caps"],
                   cwd=ROOT, check=True)

def ref_bgra(path):
    im = Image.open(path).convert("RGBA")
    raw = im.tobytes()
    bgra = bytearray(len(raw))
    bgra[0::4] = raw[2::4]; bgra[1::4] = raw[1::4]
    bgra[2::4] = raw[0::4]; bgra[3::4] = raw[3::4]
    return im.size, bytes(bgra)

def main():
    build()
    cases = json.load(open(os.path.join(HERE, "corpus_captures", "manifest.json")))
    ok = fail = 0
    for c in cases:
        path = os.path.join(HERE, "corpus_captures", c["file"])
        out = os.path.join(HERE, "out_caps.bgra")
        r = subprocess.run([os.path.join(HERE, "harness_caps"), "p", path, out],
                           capture_output=True, text=True, timeout=120)
        m = dict(re.findall(r"(\w+)=([0-9x]+)", r.stdout))
        rc = int(m.get("rc", -1)); detail = int(m.get("detail", 0))
        src = m.get("src", "?"); attempts = int(m.get("attempts", 0))
        problems = []
        if rc != c["expected_rc"]:
            problems.append(f"rc={rc} attendu {c['expected_rc']}")
        if c["src"] and src != f"{c['src'][0]}x{c['src'][1]}":
            problems.append(f"src={src} attendu {c['src'][0]}x{c['src'][1]}")
        if c.get("detail_low") is not None and (detail & 0xFF) != c["detail_low"]:
            problems.append(f"detail sous-code={detail & 0xFF} attendu {c['detail_low']}")
        if attempts > 4:
            problems.append(f"attempts={attempts} >4")
        if rc == 1 and not problems:
            (rw, rh), ref = ref_bgra(path)
            got = open(out, "rb").read()
            if got != ref:
                nd = sum(1 for i in range(0, len(ref), 4) if got[i:i+4] != ref[i:i+4])
                problems.append(f"pixels differents {nd}/{rw*rh}")
        status = "OK " if not problems else "ECHEC"
        if problems: fail += 1
        else: ok += 1
        print(f"{status} {c['file']} taille={c['size']} rc={rc} attempts={attempts} "
              f"src={src} detail={detail} (sous-code={detail & 0xFF}) "
              f"pixCap={m.get('pixCap')} workCap={m.get('workCap')} {'; '.join(problems)}")
    print(f"\ncaptures v28 : {ok}/{len(cases)} OK, {fail} echecs")
    return 1 if fail else 0

if __name__ == "__main__":
    sys.exit(main())
