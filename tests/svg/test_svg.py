#!/usr/bin/env python3
"""Tests du decodeur SVG assembleur (svg.inc) via le harnais Linux.

- corpus genere (gen_corpus.py) : rc/detail attendus, registres
  preserves, comparaison a la reference Python independante
  (ref_svg.py) pour les cas marques ref.
  Tolerance AA : meme grille supersampling 4x4 des deux cotes, mais
  aplanissement des courbes/ellipses et stroke (contour ASM contre
  union geometrique Python) differents -> on exige moyenne |diff|
  <= 1.5/255 par canal et <= 2% de pixels avec un canal diff > 32.
  Les cas axes-alignes doivent etre quasi exacts (verifie a part).
- capacites : retour 2 (outCap) et 3 (work) + reessai exact.
- limites anti-amplification, fuzz (mutations/tronctions, aucun crash).
- bench.
"""
import json
import os
import random
import struct
import subprocess
import sys
import tempfile
import time

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from ref_svg import render_reference  # noqa: E402

HARNESS = os.path.join(HERE, "harness")
FAILURES = []


def check(cond, msg):
    if not cond:
        FAILURES.append(msg)
        print("ECHEC:", msg)
    return cond


def build():
    subprocess.run(["nasm", "-f", "elf64", "harness.asm", "-o", "harness.o"],
                   cwd=HERE, check=True)
    subprocess.run(["ld", "harness.o", "-o", "harness"], cwd=HERE, check=True)


def run(data, thumb=100, outcap=0, work=0, repeat=1):
    if isinstance(data, str):
        data = data.encode()
    with tempfile.NamedTemporaryFile(suffix=".svg", delete=False) as f:
        f.write(data)
        fin = f.name
    fout = fin + ".out"
    try:
        r = subprocess.run([HARNESS, fin, fout, str(thumb), str(outcap),
                            str(work), str(repeat)],
                           capture_output=True, timeout=30)
        if r.returncode != 0:
            return {"crash": r.returncode}
        d = open(fout, "rb").read()
        h = struct.unpack("<16q", d[:128])
        out = {"rc": h[0], "srcW": h[1], "srcH": h[2], "outW": h[3],
               "thumb": h[4], "outH": h[5], "scale": h[6],
               "workNeeded": h[7], "detail": h[8], "format": h[9],
               "regsOk": h[10], "pixels": d[128:]}
        if out["rc"] == 1:
            bgra = np.frombuffer(out["pixels"], dtype=np.uint8).reshape(
                out["outH"], out["outW"], 4)
            out["rgba"] = bgra[:, :, [2, 1, 0, 3]]
        return out
    finally:
        for p in (fin, fout):
            try:
                os.unlink(p)
            except OSError:
                pass


def test_corpus():
    manifest = json.load(open(os.path.join(HERE, "corpus", "manifest.json")))
    worst_mean = 0.0
    worst_frac = 0.0
    nref = 0
    for case in manifest:
        data = open(os.path.join(HERE, "corpus", case["file"]), "rb").read()
        r = run(data, case["thumb"])
        if not check("crash" not in r, f"{case['name']}: crash {r}"):
            continue
        check(r["rc"] == case["rc"],
              f"{case['name']}: rc {r['rc']} != {case['rc']} "
              f"(detail {r['detail']})")
        check(r["detail"] == case["detail"],
              f"{case['name']}: detail {r['detail']} != {case['detail']}")
        check(r["regsOk"] == 1, f"{case['name']}: registres non preserves")
        check(r["format"] == ord("S") and r["scale"] == 1,
              f"{case['name']}: format/scale")
        if case["rc"] == 1:
            check(max(r["outW"], r["outH"]) == min(case["thumb"], 1024),
                  f"{case['name']}: fit boite {r['outW']}x{r['outH']}")
            check(len(r["pixels"]) == r["outW"] * r["outH"] * 4,
                  f"{case['name']}: taille pixels")
        if case["ref"] and r["rc"] == 1:
            nref += 1
            srcw, srch, outw, outh, ref = render_reference(data, case["thumb"])
            check((r["srcW"], r["srcH"]) == (srcw, srch),
                  f"{case['name']}: src {r['srcW']}x{r['srcH']} != "
                  f"{srcw}x{srch}")
            check((r["outW"], r["outH"]) == (outw, outh),
                  f"{case['name']}: out {r['outW']}x{r['outH']} != "
                  f"{outw}x{outh}")
            diff = np.abs(r["rgba"].astype(int) - ref.astype(int))
            mean = diff.mean()
            frac = (diff.max(axis=2) > 32).mean()
            worst_mean = max(worst_mean, mean)
            worst_frac = max(worst_frac, frac)
            check(mean <= 1.5,
                  f"{case['name']}: diff moyenne {mean:.3f} > 1.5")
            check(frac <= 0.02,
                  f"{case['name']}: pixels diff>32 {frac:.4f} > 0.02")
    print(f"corpus: {len(manifest)} cas, {nref} compares a la reference, "
          f"pire diff moyenne {worst_mean:.3f}/255, "
          f"pire fraction diff>32 {worst_frac:.4f}")


def test_exact():
    # rect axe-aligne : couverture exacte attendue
    r = run('<svg width="100" height="50"><rect x="10" y="10" width="80" '
            'height="30" fill="#ff0000"/></svg>', 100)
    px = r["rgba"]
    check(tuple(px[25, 50]) == (255, 0, 0, 255), "exact centre rouge")
    check(tuple(px[0, 0]) == (0, 0, 0, 0), "exact coin transparent")
    check(int((px[:, :, 3] == 255).sum()) == 80 * 30, "exact aire rect")
    # demi-pixel : x=10.5 -> colonne 10 alpha 128 (8/16 echantillons)
    r = run('<svg viewBox="0 0 100 100"><rect x="10.5" y="0" width="10" '
            'height="100" fill="black"/></svg>', 100)
    check(abs(int(r["rgba"][50, 10, 3]) - 128) <= 1,
          f"AA demi-pixel alpha {r['rgba'][50, 10, 3]}")
    check(int(r["rgba"][50, 11, 3]) == 255, "AA plein apres bord")
    # opacite composee exacte : rouge 50% puis bleu 50% sur transparent
    r = run('<svg viewBox="0 0 10 10"><rect width="10" height="10" '
            'fill="red" opacity="0.5"/><rect width="10" height="10" '
            'fill="blue" opacity="0.5"/></svg>', 10)
    # premult: R=.25 B=.5 A=.75 -> droit R=85 B=170 A=191
    got = tuple(int(v) for v in r["rgba"][5, 5])
    check(all(abs(g - e) <= 1 for g, e in zip(got, (85, 0, 170, 191))),
          f"composition source-over {got}")
    # aire du cercle ~ pi r^2 (alpha somme)
    r = run('<svg viewBox="0 0 100 100"><circle cx="50" cy="50" r="40" '
            'fill="black"/></svg>', 200)
    area = r["rgba"][:, :, 3].astype(float).sum() / 255 / 4
    check(abs(area - 5026.5) / 5026.5 < 0.01,
          f"aire cercle {area:.1f} vs 5026.5")
    print("exact/AA/composition/aire: ok")


def test_capacities():
    svg = ('<svg viewBox="0 0 100 50"><rect width="100" height="50" '
           'fill="red"/></svg>')
    r = run(svg, 100, outcap=100)
    check(r["rc"] == 2 and (r["outW"], r["outH"]) == (100, 50),
          f"outCap rc={r['rc']} out={r['outW']}x{r['outH']}")
    r = run(svg, 100, work=1000)
    check(r["rc"] == 3 and r["workNeeded"] > 1000,
          f"work rc={r['rc']} needed={r['workNeeded']}")
    need = r["workNeeded"]
    r2 = run(svg, 100, work=need)
    check(r2["rc"] == 1, f"reessai work exact rc={r2['rc']}")
    r3 = run(svg, 100, work=need - 1)
    check(r3["rc"] == 3, f"work-1 rc={r3['rc']}")
    r4 = run(svg, 100, outcap=100 * 50 * 4)
    check(r4["rc"] == 1, f"outCap exact rc={r4['rc']}")
    # thumb defaut et plafond
    r = run(svg, 0)
    check((r["outW"], r["outH"]) == (256, 128), "thumb 0 -> 256")
    r = run(svg, 5000)
    check((r["outW"], r["outH"]) == (1024, 512), "thumb plafond 1024")
    print(f"capacites: ok (workNeeded 100x50 = {need})")


def test_limits():
    # fichier > 16 Mio
    big = b'<svg viewBox="0 0 10 10"><!--' + b'x' * (17 * 1024 * 1024) + \
        b'--></svg>'
    r = run(big, 64)
    check(r["rc"] == 0 and r["detail"] == 3, f"trop gros rc={r['rc']}")
    # profondeur excessive
    deep = '<svg viewBox="0 0 10 10">' + '<g>' * 200 + \
        '<rect width="10" height="10"/>' + '</g>' * 200 + '</svg>'
    r = run(deep, 64)
    check(r["rc"] == 0 and r["detail"] == 3, f"profondeur rc={r['rc']}")
    # trop de formes
    many = '<svg viewBox="0 0 100 100">' + \
        '<rect x="1" y="1" width="2" height="2"/>' * 10001 + '</svg>'
    r = run(many, 64)
    check(r["rc"] == 0 and r["detail"] == 3, f"formes rc={r['rc']}")
    # path enorme (points)
    pts = "M0 0 " + "L1 1 " * 70000
    r = run(f'<svg viewBox="0 0 10 10"><path d="{pts}"/></svg>', 64)
    check(r["rc"] in (0, 1), f"path enorme rc={r['rc']}")
    # dimensions absurdes
    r = run('<svg width="99999999" height="10"><rect width="10" '
            'height="10"/></svg>', 64)
    check(r["rc"] == 0 and r["detail"] == 2, f"dims rc={r['rc']}")
    print("limites: ok")


def test_fuzz(n=600):
    manifest = json.load(open(os.path.join(HERE, "corpus", "manifest.json")))
    seeds = [open(os.path.join(HERE, "corpus", c["file"]), "rb").read()
             for c in manifest]
    rng = random.Random(20261224)
    crashes = 0
    rcs = {}
    for i in range(n):
        data = bytearray(rng.choice(seeds))
        mode = rng.randrange(3)
        if mode == 0 and data:  # troncation
            data = data[:rng.randrange(len(data) + 1)]
        elif mode == 1:  # mutations d'octets
            for _ in range(rng.randrange(1, 20)):
                if data:
                    data[rng.randrange(len(data))] = rng.randrange(256)
        else:  # insertions
            for _ in range(rng.randrange(1, 10)):
                pos = rng.randrange(len(data) + 1)
                data[pos:pos] = bytes([rng.randrange(256)])
        r = run(bytes(data), rng.choice([16, 64, 100, 256]))
        if "crash" in r:
            crashes += 1
            print("CRASH fuzz", i, r)
            continue
        rcs[r["rc"]] = rcs.get(r["rc"], 0) + 1
        if r["regsOk"] != 1:
            check(False, f"fuzz {i}: registres")
        if r["rc"] not in (0, 1, 2, 3, 4):
            check(False, f"fuzz {i}: rc {r['rc']}")
    check(crashes == 0, f"fuzz crashes={crashes}")
    print(f"fuzz: {n} cas, 0 crash, rc={rcs}")


def test_bench():
    # icone complexe : 200 formes/courbes
    shapes = []
    for i in range(100):
        x, y = (i % 10) * 10, (i // 10) * 10
        shapes.append(f'<circle cx="{x + 5}" cy="{y + 5}" r="4" '
                      f'fill="hsl({i * 3},70%,50%)"/>')
        shapes.append(f'<path d="M{x} {y + 10} C{x + 3} {y} {x + 7} {y} '
                      f'{x + 10} {y + 10}" fill="none" stroke="black" '
                      f'stroke-width="0.5"/>')
    svg = '<svg viewBox="0 0 100 100">' + "".join(shapes) + "</svg>"
    for thumb, repeat in ((256, 200), (64, 500)):
        t0 = time.perf_counter()
        r = run(svg, thumb, repeat=repeat)
        dt = (time.perf_counter() - t0) / repeat * 1000
        check(r["rc"] == 1, "bench rc")
        print(f"bench 200 formes thumb={thumb}: {dt:.3f} ms/img "
              f"(processus+harnais inclus, {repeat} iterations)")
    # forme pleine page simple
    svg2 = ('<svg viewBox="0 0 100 100"><rect width="100" height="100" '
            'fill="red"/><circle cx="50" cy="50" r="40" fill="blue"/></svg>')
    t0 = time.perf_counter()
    r = run(svg2, 256, repeat=1000)
    dt = (time.perf_counter() - t0) / 1000 * 1000
    print(f"bench simple thumb=256: {dt:.3f} ms/img")


def main():
    build()
    test_corpus()
    test_exact()
    test_capacities()
    test_limits()
    test_fuzz()
    test_bench()
    if FAILURES:
        print(f"\n{len(FAILURES)} ECHEC(S)")
        return 1
    print("\nTOUT PASSE")
    return 0


if __name__ == "__main__":
    sys.exit(main())
