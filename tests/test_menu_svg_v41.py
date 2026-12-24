#!/usr/bin/env python3
"""menu.svg ($NAV_CORPUS/menu.svg) + texte/dash v41.

Contexte : menu.svg = graphe de menus (29 boites rect + etiquettes
text/tspan font-size 12.7998 text-anchor middle style inline,
94 polygon fleches, 28 line, 1 polyline, 20 stroke-dasharray:4 en
style, viewBox decale 69 71 1038 613, 52cm x 31cm). Avant : rc=4
detail=4 (texte) a tous les thumbs = placeholder raison 7. Apres :
texte (police vectorielle embarquee) + dasharray dans svg.inc.

Verifie : rc/detail/registres/workNeeded inchanges, MAE vs librsvg
(ctypes, saute si absent) aux thumbs 1024..64, cas texte/dash
unitaires vs librsvg, limites (dash fin, >32 valeurs, textPath,
entites/UTF-8 invalides, tspan profond, gros texte), fuzz mutations
de menu.svg et de graines texte/dash via harnais a pages de garde
(overflow/underflow, pile 1 Mio, capacites exactes si rc=1).

Usage : python3 tests/test_menu_svg_v41.py [nb_fuzz]
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
SVG = os.path.join(HERE, "svg")
sys.path.insert(0, SVG)
import test_fx_librsvg  # noqa: E402
import test_svg  # noqa: E402

MENU = os.path.join(os.environ.get("NAV_CORPUS", os.path.join(os.path.dirname(os.path.abspath(__file__)), "corpus-local")), "menu.svg")
FAILURES = []


def check(cond, msg):
    if not cond:
        FAILURES.append(msg)
        print("ECHEC:", msg)
    return cond


def build_guard():
    subprocess.run(["nasm", "-f", "elf64", "harness_guard.asm",
                    "-o", "harness_guard.o"], cwd=SVG, check=True)
    subprocess.run(["ld", "harness_guard.o", "-o", "harness_guard"],
                   cwd=SVG, check=True)


def mae_frac(a, ref):
    d = np.abs(a.astype(int) - ref.astype(int))
    return float(d.mean()), float((d.max(axis=2) > 32).mean())


def compare(rsvg, name, svg, thumb, mae_max, frac_max):
    if isinstance(svg, str):
        svg = svg.encode()
    a = test_svg.run(svg, thumb)
    if not check(a.get("rc") == 1 and a.get("regsOk") == 1,
                 f"{name}: ASM rc={a.get('rc')} detail={a.get('detail')} "
                 f"crash={a.get('crash')}"):
        return
    if rsvg is None:
        print(f"ok   {name}: rc=1 (librsvg absent, MAE saute)")
        return
    ref = rsvg.render(svg, a["outW"], a["outH"])
    mae, frac = mae_frac(a["rgba"], ref)
    ok = mae <= mae_max and frac <= frac_max
    print(f"{'ok  ' if ok else 'ECHEC'} {name}: MAE {mae:.3f}/255 "
          f"(max {mae_max}) frac>32 {frac:.4f} (max {frac_max})")
    check(ok, f"{name}: MAE {mae:.3f} frac {frac:.4f}")


def test_menu(rsvg):
    if not os.path.exists(MENU):
        print(f"menu.svg absent ({MENU}) : partie menu sautee")
        return
    data = open(MENU, "rb").read()
    # seuils mesures 2026-12-24 + marge ; a 160/64 le MAE est domine
    # par l'AA des traits fins (stroke 2 unites = 0,12 px a 64,
    # couverture totale egale a librsvg, distribution differente),
    # pas par le texte (texte seul MAE 0,42 a 64).
    for thumb, mae_max, frac_max in [(1024, 0.8, 0.006), (512, 1.2, 0.008),
                                     (256, 1.8, 0.02), (160, 3.5, 0.05),
                                     (64, 12.0, 0.25)]:
        a = test_svg.run(data, thumb)
        check(a.get("rc") == 1 and a.get("detail") == 0
              and a.get("regsOk") == 1,
              f"menu thumb={thumb}: rc={a.get('rc')} "
              f"detail={a.get('detail')}")
        print(f"menu thumb={thumb}: {a.get('outW')}x{a.get('outH')} "
              f"workNeeded={a.get('workNeeded')}")
        if rsvg is not None and a.get("rc") == 1:
            ref = rsvg.render(data, a["outW"], a["outH"])
            mae, frac = mae_frac(a["rgba"], ref)
            ok = mae <= mae_max and frac <= frac_max
            print(f"{'ok  ' if ok else 'ECHEC'} menu thumb={thumb}: "
                  f"MAE {mae:.3f} (max {mae_max}) frac>32 {frac:.4f} "
                  f"(max {frac_max})")
            check(ok, f"menu thumb={thumb} MAE {mae:.3f} frac {frac:.4f}")


def test_cases(rsvg):
    S = ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 200 100" '
         'font-family="sans-serif">{}</svg>')
    cases = [
        ("anchor", S.format(
            '<text x="100" y="40" font-size="20" '
            'text-anchor="middle">centre</text>'
            '<text x="200" y="80" font-size="20" '
            'text-anchor="end">fin</text>'), 0.4, 0.02),
        ("bold", S.format(
            '<text x="10" y="60" font-size="24" '
            'font-weight="bold">Gras 123</text>'), 0.6, 0.03),
        # oblique synthetique vs vraie italique Noto : approx assumee
        ("italic", S.format(
            '<text x="10" y="60" font-size="24" '
            'font-style="italic">italique</text>'), 2.5, 0.08),
        ("utf8", S.format(
            '<text x="10" y="60" font-size="24">été à Noël œuvre</text>'),
         0.4, 0.02),
        ("tspan", S.format(
            '<text font-size="20"><tspan x="10" y="40">un </tspan>'
            '<tspan fill="blue">deux</tspan>'
            '<tspan x="10" y="80">trois</tspan></text>'), 0.5, 0.02),
        ("dxdy", S.format(
            '<text x="10" y="20" dx="40" dy="15" '
            'font-size="18">dxdy</text>'), 0.4, 0.02),
        ("fontsize-em-pct", S.format(
            '<g font-size="20"><text x="10" y="40" '
            'font-size="1.5em">em</text><text x="10" y="85" '
            'font-size="50%">pct</text></g>'), 0.3, 0.02),
        ("text-stroke", S.format(
            '<text x="10" y="65" font-size="40" fill="yellow" '
            'stroke="black" stroke-width="1.5">Contour</text>'), 0.8, 0.03),
        ("text-transform", S.format(
            '<g transform="translate(100 50) rotate(20)">'
            '<text x="-60" y="10" font-size="24">tourné</text></g>'),
         0.3, 0.02),
        ("text-clip", S.format(
            '<defs><clipPath id="c"><rect width="100" height="100"/>'
            '</clipPath></defs><text x="10" y="65" font-size="40" '
            'clip-path="url(#c)">Clippe</text>'), 0.4, 0.02),
        ("text-use", S.format(
            '<defs><text id="t" x="10" y="60" font-size="28">'
            'Reutilise</text></defs><use href="#t"/>'), 0.4, 0.02),
        ("whitespace", S.format(
            '<text x="10" y="60" font-size="24">  a   b\n   c  </text>'),
         0.3, 0.02),
        ("dash-butt", S.format(
            '<line x1="10" y1="50" x2="190" y2="50" stroke="black" '
            'stroke-width="10" stroke-dasharray="20 20"/>'), 0.1, 0.01),
        ("dash-round-cap", S.format(
            '<line x1="10" y1="50" x2="190" y2="50" stroke="black" '
            'stroke-width="10" stroke-linecap="round" '
            'stroke-dasharray="20 20"/>'), 0.2, 0.01),
        ("dash-offset", S.format(
            '<line x1="10" y1="50" x2="190" y2="50" stroke="black" '
            'stroke-width="10" stroke-dasharray="20 20" '
            'stroke-dashoffset="-15"/>'), 0.1, 0.01),
        ("dash-zero-round", S.format(
            '<line x1="10" y1="50" x2="190" y2="50" stroke="black" '
            'stroke-width="10" stroke-linecap="round" '
            'stroke-dasharray="0 20"/>'), 0.2, 0.01),
        ("dash-odd", S.format(
            '<path d="M10 50 H190" stroke="black" stroke-width="6" '
            'stroke-dasharray="15 5 5" fill="none"/>'), 0.1, 0.01),
        ("dash-closed-rect", S.format(
            '<rect x="20" y="20" width="160" height="60" fill="none" '
            'stroke="black" stroke-width="2" '
            'style="stroke-dasharray:4"/>'), 0.2, 0.01),
        ("dash-paint-order", S.format(
            '<rect x="20" y="20" width="160" height="60" fill="yellow" '
            'stroke="black" stroke-width="10" stroke-dasharray="12 8" '
            'paint-order="stroke"/>'), 0.6, 0.02),
        ("dash-gradient", S.format(
            '<defs><linearGradient id="g"><stop offset="0" '
            'stop-color="red"/><stop offset="1" stop-color="blue"/>'
            '</linearGradient></defs><line x1="10" y1="50" x2="190" '
            'y2="50" stroke="url(#g)" stroke-width="10" '
            'stroke-dasharray="15 10"/>'), 0.2, 0.01),
        ("dash-pct", S.format(
            '<line x1="10" y1="50" x2="190" y2="50" stroke="black" '
            'stroke-width="6" stroke-dasharray="5% 5%"/>'), 0.2, 0.01),
    ]
    for name, svg, mae_max, frac_max in cases:
        compare(rsvg, name, svg, 200, mae_max, frac_max)


def test_limits():
    def rc_detail(svg, thumb=100):
        a = test_svg.run(svg.encode() if isinstance(svg, str) else svg,
                         thumb)
        return a.get("rc"), a.get("detail"), a.get("crash")

    # dash trop fin : repli plein module, pas placeholder
    check(rc_detail('<svg viewBox="0 0 100 100"><line x1="0" y1="50" '
                    'x2="100" y2="50" stroke="black" stroke-width="6" '
                    'stroke-dasharray="0.0001 0.0001"/></svg>') == (1, 0, None),
          "dash fin")
    # dash invalide (negatif) : plein, rc=1
    check(rc_detail('<svg viewBox="0 0 100 100"><line x1="0" y1="50" '
                    'x2="100" y2="50" stroke="black" '
                    'stroke-dasharray="-5 5"/></svg>') == (1, 0, None),
          "dash negatif")
    # > 32 valeurs : detail 11
    many = " ".join(["2"] * 40)
    check(rc_detail(f'<svg viewBox="0 0 100 100"><line x1="0" y1="50" '
                    f'x2="100" y2="50" stroke="black" '
                    f'stroke-dasharray="{many}"/></svg>') == (4, 11, None),
          "dash 40 valeurs")
    # textPath : detail 4
    check(rc_detail('<svg viewBox="0 0 100 100"><defs>'
                    '<path id="p" d="M10 50 H90"/></defs>'
                    '<text><textPath href="#p">abc</textPath></text>'
                    '</svg>') == (4, 4, None), "textPath")
    # entites nommees Latin-1 (librsvg les rejette, nous tolerons)
    check(rc_detail('<svg viewBox="0 0 200 60"><text x="10" y="40" '
                    'font-size="18">caf&eacute; &amp; &#233;</text>'
                    '</svg>') == (1, 0, None), "entites")
    # UTF-8 invalide / entite cassee : .notdef, pas de crash
    for data in [b'<svg><text>\xb8\xff\xc3</text></svg>',
                 b'<svg><text>&inconnu; &#xZZ; &#;</text></svg>',
                 b'<svg><text>\xe2\x82</text></svg>']:
        rc, det, crash = rc_detail(data)
        check(crash is None and rc == 1, f"texte invalide {data!r} rc={rc}")
    # tspan profond borne
    deep = ('<svg viewBox="0 0 100 100"><text x="10" y="50">'
            + '<tspan>' * 200 + 'x' + '</tspan>' * 200
            + '</text></svg>')
    rc, det, crash = rc_detail(deep)
    check(crash is None and rc in (0, 1, 4), f"tspan profond rc={rc}")
    # gros texte : borne sans crash (budget/limite ou rc=1)
    big = ('<svg viewBox="0 0 1000 100"><text x="0" y="50" '
           'font-size="10">' + 'abcdefghij' * 20000 + '</text></svg>')
    rc, det, crash = rc_detail(big, 256)
    check(crash is None and rc in (0, 1), f"gros texte rc={rc} det={det}")
    # font-size extremes
    for fs in ["0", "-5", "1e9", "1e-9", "99999%"]:
        rc, det, crash = rc_detail(
            f'<svg viewBox="0 0 100 100"><text x="10" y="50" '
            f'font-size="{fs}">abc</text></svg>')
        check(crash is None and rc == 1, f"font-size {fs} rc={rc}")
    # dashoffset extreme
    rc, det, crash = rc_detail(
        '<svg viewBox="0 0 100 100"><line x1="0" y1="50" x2="100" '
        'y2="50" stroke="black" stroke-dasharray="5 5" '
        'stroke-dashoffset="1e12"/></svg>')
    check(crash is None and rc == 1, f"dashoffset 1e12 rc={rc}")
    print("limites: ok")


def run_guard(path, thumb, mode, outcap, workcap):
    import resource

    def limits():
        resource.setrlimit(resource.RLIMIT_STACK, (1 << 20, 1 << 20))
        resource.setrlimit(resource.RLIMIT_CPU, (5, 5))

    try:
        r = subprocess.run([os.path.join(SVG, "harness_guard"), path,
                            str(thumb), str(mode), str(outcap),
                            str(workcap)], capture_output=True,
                           timeout=10, preexec_fn=limits)
    except subprocess.TimeoutExpired:
        return {"timeout": True}
    if r.returncode != 0:
        return {"signal": r.returncode}
    if len(r.stdout) < 128:
        return {"short": len(r.stdout)}
    h = struct.unpack("<16q", r.stdout[:128])
    return {"rc": h[0], "outW": h[3], "outH": h[5],
            "workNeeded": h[7], "detail": h[8], "regsOk": h[10]}


def test_fuzz(n):
    seeds = []
    if os.path.exists(MENU):
        seeds.append(open(MENU, "rb").read())
    seeds += [
        b'<svg viewBox="0 0 200 100"><text x="10" y="50" '
        b'font-size="20" text-anchor="middle">caf\xc3\xa9 &amp; '
        b'<tspan dx="5">deux</tspan></text>'
        b'<rect x="10" y="10" width="180" height="80" fill="none" '
        b'stroke="black" stroke-dasharray="4 2" '
        b'stroke-dashoffset="3"/></svg>',
        b'<svg viewBox="0 0 100 100"><text x="50" y="50" rotate="30" '
        b'style="font-size:16px;font-weight:bold">diag</text>'
        b'<path d="M0 0 L100 100" stroke="red" '
        b'stroke-dasharray="0 5" stroke-linecap="round"/></svg>',
    ]
    rng = random.Random(20261224)
    crashes = 0
    rcs = {}
    for i in range(n):
        data = bytearray(rng.choice(seeds))
        mode = rng.randrange(3)
        if mode == 0 and data:
            data = data[:rng.randrange(len(data) + 1)]
        elif mode == 1:
            for _ in range(rng.randrange(1, 24)):
                if data:
                    data[rng.randrange(len(data))] = rng.randrange(256)
        else:
            for _ in range(rng.randrange(1, 12)):
                pos = rng.randrange(len(data) + 1)
                data[pos:pos] = bytes([rng.randrange(256)])
        thumb = rng.choice([16, 64, 160, 256])
        with tempfile.NamedTemporaryFile(suffix=".svg",
                                         delete=False) as f:
            f.write(bytes(data))
            path = f.name
        try:
            outcap = thumb * thumb * 4
            workcap = 40 * thumb * thumb + 9200000
            bad = None
            first = None
            for gmode in (0, 1):
                r = run_guard(path, thumb, gmode, outcap, workcap)
                if "rc" not in r or r["regsOk"] != 1:
                    bad = (gmode, r)
                    break
                first = r
            if bad is None and first["rc"] == 1:
                for gmode in (0, 1):
                    r = run_guard(path, thumb, gmode,
                                  max(first["outW"] * first["outH"] * 4, 1),
                                  max(first["workNeeded"], 1))
                    if "rc" not in r or r["regsOk"] != 1 or r["rc"] != 1:
                        bad = (f"exact{gmode}", r)
                        break
            if bad is not None:
                crashes += 1
                print("CRASH fuzz", i, "thumb", thumb, bad)
                with open(os.path.join(SVG, "fuzz_crashes",
                                       f"menu_v41_{i}.svg"), "wb") as f:
                    f.write(bytes(data))
            else:
                rcs[first["rc"]] = rcs.get(first["rc"], 0) + 1
        finally:
            os.unlink(path)
    check(crashes == 0, f"fuzz crashes={crashes}")
    print(f"fuzz: {n} cas, {crashes} crash, rc={rcs}")


def main():
    n_fuzz = int(sys.argv[1]) if len(sys.argv) > 1 else 400
    test_svg.build()
    build_guard()
    try:
        rsvg = test_fx_librsvg.Rsvg()
    except OSError as e:
        print(f"librsvg absent ({e}) : MAE sautes")
        rsvg = None
    test_menu(rsvg)
    test_cases(rsvg)
    test_limits()
    test_fuzz(n_fuzz)
    if FAILURES:
        print(f"\n{len(FAILURES)} ECHEC(S): {FAILURES}")
        return 1
    print("\nTOUT PASSE")
    return 0


if __name__ == "__main__":
    sys.exit(main())
