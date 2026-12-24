#!/usr/bin/env python3
"""JPEG v30 pleine resolution (harness_full, thumbSize 4096) : rc,
detail sous-code, src, MAE pixels vs Pillow (fichier ref du manifest
pour les cas partiels tronques que Pillow refuse)."""
import json, os, re, subprocess, sys
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
HERE = os.path.dirname(os.path.abspath(__file__))
NASM = os.path.expanduser("~/workspace/tools/nasm/nasm")
if not os.path.exists(NASM):
    NASM = "nasm"

def mae(got_path, ref_path, w, h):
    got = open(got_path, "rb").read()
    raw = Image.open(ref_path).convert("RGB").tobytes()
    if len(got) < w * h * 4 or len(raw) < w * h * 3:
        return 999.0
    err = 0
    for i in range(w * h):
        err += (abs(got[4 * i] - raw[3 * i + 2]) +
                abs(got[4 * i + 1] - raw[3 * i + 1]) +
                abs(got[4 * i + 2] - raw[3 * i]))
    return err / (w * h * 3)

def main():
    subprocess.run([NASM, "-f", "elf64", "tests/png/harness_lib.asm",
                    "-o", "tests/png/harness_lib.o"], cwd=ROOT, check=True)
    subprocess.run(["gcc", "-O2", "tests/jpeg/harness_full.c",
                    "tests/png/harness_lib.o", "-o", "tests/jpeg/harness_full"],
                   cwd=ROOT, check=True)
    cases = json.load(open(os.path.join(HERE, "corpus_v30", "manifest.json")))
    ok = 0
    for c in cases:
        path = os.path.join(HERE, "corpus_v30", c["file"])
        out = os.path.join(HERE, "out_full.bgra")
        r = subprocess.run([os.path.join(HERE, "harness_full"), path, out],
                           capture_output=True, text=True, timeout=120)
        m = dict(re.findall(r"(\w+)=([0-9x]+)", r.stdout))
        rc = int(m.get("rc", -1)); detail = int(m.get("detail", 0))
        src = m.get("src", "?"); problems = []; mae_v = None
        if rc != c["expected_rc"]:
            problems.append(f"rc={rc} attendu {c['expected_rc']}")
        if c.get("detail_low") is not None and (detail & 0xFF) != c["detail_low"]:
            problems.append(f"detail sous-code={detail & 0xFF} attendu {c['detail_low']}")
        if rc == 1 and c.get("mae_max") is not None:
            w, h = map(int, src.split("x"))
            mae_v = mae(out, os.path.join(HERE, "corpus_v30", c["ref"]), w, h)
            if mae_v > c["mae_max"]:
                problems.append(f"MAE={mae_v:.2f} > {c['mae_max']}")
        if not problems:
            ok += 1
        print(f"{'OK ' if not problems else 'ECHEC'} {c['file']} taille={c['size']} "
              f"rc={rc} src={src} detail=0x{detail:08X} "
              f"MAE={mae_v if mae_v is None else round(mae_v, 2)} "
              f"{c['note']} {'; '.join(problems)}")
    print(f"\nJPEG v30 : {ok}/{len(cases)}")
    return 0 if ok == len(cases) else 1

if __name__ == "__main__":
    sys.exit(main())
