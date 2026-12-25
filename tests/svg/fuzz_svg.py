#!/usr/bin/env python3
"""Fuzz agressif du decodeur SVG (svg.inc) via harnais a pages de garde.

Chaque cas : harness_guard mode 0 (overflow) et 1 (underflow), buffers
in/out/work/info colles a des pages PROT_NONE, capacites genereuses
(out=thumb^2*4, work=40*thumb^2+51,2 Mio (regions image incluses)) puis, si rc=1, capacites
EXACTES (outW*outH*4 et workNeeded, comme GrowBuffer cote Windows)
dans les deux modes. Pile limitee a 1 Mio (defaut thread Windows),
timeout par execution. Tout signal/timeout/registres casses est
sauvegarde dans fuzz_crashes/.

Usage : python3 fuzz_svg.py [nb_cas_aleatoires] [seed]
"""
import json
import os
import random
import resource
import struct
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ProcessPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
GUARD = os.path.join(HERE, "harness_guard")
CRASHDIR = os.path.join(HERE, "fuzz_crashes")
TIMEOUT = 5.0


def _limits():
    resource.setrlimit(resource.RLIMIT_STACK, (1 << 20, 1 << 20))
    resource.setrlimit(resource.RLIMIT_CPU, (5, 5))


def run_guard(path, thumb, mode, outcap, workcap):
    try:
        r = subprocess.run([GUARD, path, str(thumb), str(mode),
                            str(outcap), str(workcap)],
                           capture_output=True, timeout=TIMEOUT,
                           preexec_fn=_limits)
    except subprocess.TimeoutExpired:
        return {"timeout": True}
    if r.returncode != 0:
        return {"signal": r.returncode}
    if len(r.stdout) < 128:
        return {"short": len(r.stdout)}
    h = struct.unpack("<16q", r.stdout[:128])
    return {"rc": h[0], "srcW": h[1], "srcH": h[2], "outW": h[3],
            "outH": h[5], "workNeeded": h[7], "detail": h[8],
            "regsOk": h[10]}


def check_case(case):
    name, data, thumb = case
    if isinstance(data, str):
        data = data.encode()
    thumb_c = min(max(thumb, 1), 1024)
    outcap = thumb_c * thumb_c * 4
    workcap = 40 * thumb_c * thumb_c + 51200000  # +40 Mio regions image
    with tempfile.NamedTemporaryFile(suffix=".svg", delete=False) as f:
        f.write(data)
        path = f.name
    try:
        results = []
        for mode in (0, 1):
            r = run_guard(path, thumb, mode, outcap, workcap)
            results.append((f"genereux mode{mode}", r))
            if "rc" not in r:
                return (name, data, thumb, results)
            if r["regsOk"] != 1:
                return (name, data, thumb, results)
        r0 = results[0][1]
        if r0["rc"] == 1:
            exact_out = max(r0["outW"] * r0["outH"] * 4, 1)
            exact_work = max(r0["workNeeded"], 1)
            for mode in (0, 1):
                r = run_guard(path, thumb, mode, exact_out, exact_work)
                results.append((f"exact mode{mode}", r))
                if "rc" not in r or r["regsOk"] != 1 or r["rc"] != 1:
                    return (name, data, thumb, results)
        return (name, None, thumb, results)
    finally:
        try:
            os.unlink(path)
        except OSError:
            pass


EXTREMES = ["0", "-0", "1", "-1", "0.5", "1e2", "1e6", "1e9", "1e12",
            "1e15", "1e100", "1e308", "-1e308", "1e999", "-1e999",
            "1e-9", "1e-100", "1e-308", "1e-999", "NaN", "nan", "Inf",
            "Infinity", "-Infinity", "999999999999999999999999",
            "2147483647", "2147483648", "4294967296",
            "9223372036854775807", "0.00000000000000000001",
            "123456789.123456789", "-99999", "3.4e38", "1e-45"]


def targeted():
    cases = []
    def add(name, svg, thumb=160):
        cases.append((name, svg, thumb))
    # couleurs hsl teinte enorme (boucle modulo ?)
    for v in ["360", "720", "1e6", "1e9", "1e11", "1e12", "-1e12",
              "999999999999"]:
        add(f"hsl_hue_{v}", f'<svg viewBox="0 0 100 100"><rect width="100" '
            f'height="100" fill="hsl({v},50%,50%)"/></svg>')
    # recursion url() fallback
    for n in [10, 100, 1000, 5000, 20000]:
        add(f"url_recur_{n}", '<svg viewBox="0 0 10 10"><rect width="10" '
            'height="10" fill="' + "url(#a) " * n + 'red"/></svg>')
    # use exponentiel sans forme
    for branch, levels in [(2, 16), (10, 10), (50, 8), (100, 6)]:
        parts = ['<svg viewBox="0 0 10 10">']
        for i in range(levels):
            parts.append(f'<g id="g{i}">')
            if i + 1 < levels:
                parts.append(f'<use href="#g{i+1}"/>' * branch)
            parts.append('</g>')
        parts.append('<use href="#g0"/></svg>')
        add(f"use_expo_{branch}x{levels}", "".join(parts))
    # use exponentiel avec forme (plafond formes ?)
    parts = ['<svg viewBox="0 0 10 10">']
    for i in range(12):
        parts.append(f'<g id="h{i}">')
        if i + 1 < 12:
            parts.append(f'<use href="#h{i+1}"/>' * 4)
        else:
            parts.append('<rect width="10" height="10"/>')
        parts.append('</g>')
    parts.append('<use href="#h0"/></svg>')
    add("use_expo_forme", "".join(parts))
    # raster tri insertion : zigzag traversant chaque scanline
    for n in [1000, 5000, 20000, 60000]:
        pts = " ".join(f"{(i % 2) * 100},{i * 100 // n}" for i in range(n))
        add(f"zigzag_{n}", f'<svg viewBox="0 0 100 100"><polygon '
            f'points="{pts}" fill="red"/></svg>')
        # peigne vertical : beaucoup d'intersections par scanline
        d = "M0 50 " + " ".join(
            f"L{i * 100 // n} {0 if i % 2 else 100}" for i in range(1, n))
        add(f"peigne_{n}", f'<svg viewBox="0 0 100 100"><path d="{d} Z" '
            f'fill="red"/></svg>')
    # path enorme segments / courbes / arcs
    add("path_50k_L", '<svg viewBox="0 0 100 100"><path d="M0 0 ' +
        " ".join(f"L{i % 100} {(i * 7) % 100}" for i in range(50000)) +
        '" fill="none" stroke="black"/></svg>')
    add("path_10k_C", '<svg viewBox="0 0 100 100"><path d="M0 0 ' +
        " ".join("C10 10 90 90 50 50" for _ in range(10000)) +
        '" fill="none" stroke="black"/></svg>')
    add("path_5k_A", '<svg viewBox="0 0 100 100"><path d="M0 50 ' +
        " ".join("A5 5 0 1 1 10 0" for _ in range(5000)) +
        '" fill="none" stroke="black"/></svg>')
    add("path_relatif_enorme", '<svg viewBox="0 0 100 100"><path d="M0 0 ' +
        "l1e12 1e12 " * 5000 + '" fill="red"/></svg>')
    # imbrications profondes
    for n in [60, 63, 64, 100, 1000, 5000]:
        add(f"g_profond_{n}", '<svg viewBox="0 0 10 10">' + "<g>" * n +
            '<rect width="10" height="10"/>' + "</g>" * n + "</svg>")
        add(f"g_transform_{n}", '<svg viewBox="0 0 10 10">' +
            '<g transform="scale(2)">' * n +
            '<rect width="10" height="10"/>' + "</g>" * n + "</svg>")
        add(f"svg_imbrique_{n}", '<svg viewBox="0 0 10 10">' +
            '<svg x="0" y="0" width="10" height="10" viewBox="0 0 10 10">' * n +
            '<rect width="10" height="10"/>' + "</svg>" * n + "</svg>")
    # transforms extremes composes
    for tr in ["scale(1e12)", "scale(1e-12)", "scale(0)", "scale(-1e12)",
               "rotate(1e12)", "rotate(-1e12)", "skewX(90)", "skewX(89.999999)",
               "skewY(-90)", "matrix(1e12 1e12 1e12 1e12 1e12 1e12)",
               "matrix(0 0 0 0 0 0)", "translate(1e12 -1e12)",
               "scale(1e12) scale(1e12) scale(1e12) scale(1e12)"]:
        add(f"transform_{tr[:20]}", f'<svg viewBox="0 0 100 100"><g '
            f'transform="{tr}"><rect x="10" y="10" width="80" height="80" '
            f'fill="red" stroke="black" stroke-width="5"/></g></svg>')
    add("transform_chaine_1000", '<svg viewBox="0 0 100 100"><g transform="' +
        "scale(1.1) rotate(10) " * 1000 +
        '"><rect width="100" height="100" fill="red"/></g></svg>')
    # viewBox degeneres
    for vb in ["0 0 0 0", "0 0 -100 100", "0 0 100 -100", "0 0 1e-12 1e-12",
               "0 0 1e12 1e12", "0 0 1e12 1e-12", "0 0 1e-12 1e12",
               "-1e12 -1e12 1e12 1e12", "0 0 1e-300 1e-300",
               "0 0 5e-324 5e-324", "NaN 0 100 100", "0 0 Inf 100"]:
        for par in ["", ' preserveAspectRatio="none"',
                    ' preserveAspectRatio="xMidYMid slice"']:
            add(f"viewbox_{vb}_{par[-6:]}", f'<svg viewBox="{vb}"{par}>'
                '<rect x="0" y="0" width="100" height="100" fill="red" '
                'stroke="black"/></svg>')
    # dimensions racine extremes
    for w, h in [("1e12", "1e12"), ("1e-12", "1e12"), ("0", "0"),
                 ("-100", "100"), ("100%", "100%"), ("1e9%", "1e9%"),
                 ("999999999999999999999", "1")]:
        add(f"dims_{w}x{h}", f'<svg width="{w}" height="{h}">'
            '<rect width="10" height="10" fill="red"/></svg>')
    # stroke extremes
    for sw in EXTREMES:
        add(f"stroke_width_{sw}", f'<svg viewBox="0 0 100 100"><path '
            f'd="M10 10 L90 10 L50 90 Z" fill="none" stroke="black" '
            f'stroke-width="{sw}" stroke-linejoin="round" '
            f'stroke-linecap="round"/></svg>')
    for ml in ["1", "1e12", "0", "-5"]:
        add(f"miter_{ml}", f'<svg viewBox="0 0 100 100"><path '
            f'd="M0 50 L100 51 L0 52" fill="none" stroke="black" '
            f'stroke-width="10" stroke-miterlimit="{ml}"/></svg>')
    # formes extremes chaque attribut
    for v in EXTREMES:
        add(f"rect_{v}", f'<svg viewBox="0 0 100 100"><rect x="{v}" y="{v}" '
            f'width="{v}" height="{v}" rx="{v}" fill="red" stroke="black" '
            f'stroke-width="2"/></svg>')
        add(f"circle_{v}", f'<svg viewBox="0 0 100 100"><circle cx="{v}" '
            f'cy="{v}" r="{v}" fill="red" stroke="black"/></svg>')
        add(f"ellipse_{v}", f'<svg viewBox="0 0 100 100"><ellipse cx="50" '
            f'cy="50" rx="{v}" ry="{v}" fill="red"/></svg>')
        add(f"line_{v}", f'<svg viewBox="0 0 100 100"><line x1="{v}" '
            f'y1="{v}" x2="{v}" y2="{v}" stroke="black" '
            f'stroke-width="3" stroke-linecap="round"/></svg>')
        add(f"path_coord_{v}", f'<svg viewBox="0 0 100 100"><path '
            f'd="M{v} {v} C{v} {v} {v} {v} {v} {v} A{v} {v} {v} 1 1 {v} {v} Z" '
            f'fill="red" stroke="black"/></svg>')
        add(f"opacity_{v}", f'<svg viewBox="0 0 100 100"><rect width="100" '
            f'height="100" fill="red" opacity="{v}" fill-opacity="{v}"/></svg>')
        add(f"pourcent_{v}", f'<svg viewBox="0 0 100 100"><rect x="{v}%" '
            f'y="{v}%" width="{v}%" height="{v}%" fill="red"/></svg>')
    # polygone etoile massif auto-intersectant
    import math
    for n in [1000, 10000, 30000]:
        pts = []
        for i in range(n):
            a = i * 2.399963
            pts.append(f"{50 + 49 * math.cos(a):.3f},{50 + 49 * math.sin(a):.3f}")
        add(f"etoile_{n}", f'<svg viewBox="0 0 100 100"><polygon '
            f'points="{" ".join(pts)}" fill="red" stroke="black"/></svg>')
    # entites / XML hostile
    add("entites", '<?xml version="1.0"?><!DOCTYPE svg [<!ENTITY a "'
        + "x" * 1000 + '"><!ENTITY b "&a;&a;&a;">]>'
        '<svg viewBox="0 0 10 10"><rect width="10" height="10" '
        'fill="&b;"/></svg>')
    add("doctype_subset", '<!DOCTYPE svg [ <!ENTITY x "><svg>"> ]>'
        '<svg viewBox="0 0 10 10"><rect width="10" height="10"/></svg>')
    add("cdata", '<svg viewBox="0 0 10 10"><![CDATA[<rect/>]]>'
        '<rect width="10" height="10"/></svg>')
    add("commentaire_non_ferme", '<svg viewBox="0 0 10 10"><!-- ' + "x" * 100000)
    add("attr_500", '<svg viewBox="0 0 10 10"><rect width="10" height="10" ' +
        " ".join(f'a{i}="v"' for i in range(500)) + '/></svg>')
    add("attr_5000", '<svg viewBox="0 0 10 10"><rect width="10" height="10" ' +
        " ".join(f'a{i}="v"' for i in range(5000)) + '/></svg>')
    add("style_enorme", '<svg viewBox="0 0 10 10"><rect width="10" '
        'height="10" style="' + "fill:red;" * 20000 + '"/></svg>')
    add("style_transforms", '<svg viewBox="0 0 10 10"><rect width="10" '
        'height="10" style="transform:' + "scale(2) " * 5000 + '"/></svg>')
    # use cycles / chaines
    add("use_self", '<svg viewBox="0 0 10 10"><g id="a"><use href="#a"/></g>'
        '<use href="#a"/></svg>')
    add("use_mutuel", '<svg viewBox="0 0 10 10"><g id="a"><use href="#b"/></g>'
        '<g id="b"><use href="#a"/></g><use href="#a"/></svg>')
    add("use_chaine_100", '<svg viewBox="0 0 10 10">' + "".join(
        f'<g id="c{i}"><use href="#c{i+1}"/></g>' for i in range(100)) +
        '<rect id="c100" width="10" height="10"/><use href="#c0"/></svg>')
    add("use_10000", '<svg viewBox="0 0 10 10"><rect id="r" width="10" '
        'height="10"/>' + '<use href="#r"/>' * 10000 + '</svg>')
    add("formes_20000", '<svg viewBox="0 0 10 10">' +
        '<rect width="10" height="10" fill="red"/>' * 20000 + '</svg>')
    add("ids_5000", '<svg viewBox="0 0 10 10">' + "".join(
        f'<rect id="i{i}" width="1" height="1"/>' for i in range(5000)) +
        '</svg>')
    # icones realistes style feather/lucide, variantes
    icon = ('<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" '
            'viewBox="0 0 24 24" fill="none" stroke="currentColor" '
            'stroke-width="2" stroke-linecap="round" stroke-linejoin="round">'
            '<path d="M12 2a10 10 0 1 0 10 10A10 10 0 0 0 12 2z"/>'
            '<path d="M12 8v4l3 3"/><circle cx="12" cy="12" r="3"/>'
            '<path d="m4.9 4.9 14.2 14.2"/></svg>')
    for thumb in [1, 2, 3, 7, 16, 32, 160, 255, 256, 512, 1024, 0, 99999]:
        add(f"icone_thumb{thumb}", icon, thumb)
    # tailles thumb sur formes extremes
    for thumb in [1, 2, 3, 160, 1024]:
        add(f"thumb{thumb}_grand", '<svg viewBox="0 0 10000 1">'
            '<rect width="10000" height="1" fill="red"/></svg>', thumb)
        add(f"thumb{thumb}_haut", '<svg viewBox="0 0 1 10000">'
            '<rect width="1" height="10000" fill="red"/></svg>', thumb)
    # gradients / clip / filtre hostiles
    add("grad_href_self", '<svg viewBox="0 0 100 100"><defs>'
        '<linearGradient id="g" href="#g"><stop offset="0" '
        'stop-color="red"/></linearGradient></defs>'
        '<rect width="100" height="100" fill="url(#g)"/></svg>')
    add("grad_href_cycle", '<svg viewBox="0 0 100 100"><defs>'
        '<linearGradient id="a" href="#b"/><linearGradient id="b" '
        'href="#a"/></defs><rect width="100" height="100" '
        'fill="url(#a)"/></svg>')
    add("grad_href_chaine_50", '<svg viewBox="0 0 100 100"><defs>' +
        "".join(f'<linearGradient id="g{i}" href="#g{i+1}"/>'
                for i in range(50)) +
        '<linearGradient id="g50"><stop offset="0" stop-color="red"/>'
        '<stop offset="1" stop-color="blue"/></linearGradient></defs>'
        '<rect width="100" height="100" fill="url(#g0)"/></svg>')
    for n in [255, 256, 257, 1000]:
        stops = "".join(f'<stop offset="{i / n}" stop-color="red"/>'
                        for i in range(n))
        add(f"grad_stops_{n}", f'<svg viewBox="0 0 100 100"><defs>'
            f'<linearGradient id="g">{stops}</linearGradient></defs>'
            '<rect width="100" height="100" fill="url(#g)"/></svg>')
    for v in EXTREMES:
        add(f"grad_geom_{v}", f'<svg viewBox="0 0 100 100"><defs>'
            f'<linearGradient id="g" gradientUnits="userSpaceOnUse" '
            f'x1="{v}" y1="{v}" x2="{v}" y2="{v}" '
            f'gradientTransform="scale({v})">'
            f'<stop offset="{v}" stop-color="red" stop-opacity="{v}"/>'
            '<stop offset="1" stop-color="blue"/></linearGradient></defs>'
            '<rect width="100" height="100" fill="url(#g)" '
            'stroke="url(#g)"/></svg>')
        add(f"filter_sigma_{v}", f'<svg viewBox="0 0 100 100"><defs>'
            f'<filter id="f" x="{v}" y="{v}" width="{v}" height="{v}">'
            f'<feGaussianBlur stdDeviation="{v} {v}"/></filter></defs>'
            '<rect x="25" y="25" width="50" height="50" fill="red" '
            'filter="url(#f)"/></svg>')
        add(f"clip_geom_{v}", f'<svg viewBox="0 0 100 100"><defs>'
            f'<clipPath id="c" transform="scale({v})">'
            f'<circle cx="{v}" cy="{v}" r="{v}"/></clipPath></defs>'
            '<rect width="100" height="100" fill="red" '
            'clip-path="url(#c)"/></svg>')
    add("grad_singulier", '<svg viewBox="0 0 100 100"><defs>'
        '<linearGradient id="g" gradientTransform="matrix(0 0 0 0 0 0)">'
        '<stop offset="0" stop-color="red"/><stop offset="1" '
        'stop-color="blue"/></linearGradient></defs>'
        '<rect width="100" height="100" fill="url(#g)"/></svg>')
    add("clip_profond_20", '<svg viewBox="0 0 100 100"><defs>'
        '<clipPath id="c"><rect width="90" height="90"/></clipPath></defs>' +
        '<g clip-path="url(#c)">' * 20 +
        '<rect width="100" height="100" fill="red"/>' + "</g>" * 20 +
        '</svg>')
    add("clip_enfant_filter", '<svg viewBox="0 0 100 100"><defs>'
        '<filter id="f"><feGaussianBlur stdDeviation="2"/></filter>'
        '<clipPath id="c"><rect width="50" height="50" '
        'filter="url(#f)"/></clipPath></defs>'
        '<rect width="100" height="100" fill="red" '
        'clip-path="url(#c)"/></svg>')
    add("filter_imbrique", '<svg viewBox="0 0 100 100"><defs>'
        '<filter id="f"><feGaussianBlur stdDeviation="2"/></filter></defs>'
        '<g filter="url(#f)"><rect width="100" height="100" fill="red" '
        'filter="url(#f)"/></g></svg>')
    add("filter_chaine_100", '<svg viewBox="0 0 100 100"><defs>'
        '<filter id="f">' +
        '<feGaussianBlur stdDeviation="1"/>' * 100 +
        '</filter></defs><rect x="25" y="25" width="50" height="50" '
        'fill="red" filter="url(#f)"/></svg>')
    add("refs_absentes", '<svg viewBox="0 0 100 100">'
        '<rect width="100" height="100" fill="url(#x) blue" '
        'stroke="url(#y)" clip-path="url(#z)" filter="url(#w)"/></svg>')
    for thumb in [1, 3, 16, 256, 1024]:
        add(f"fx_thumb{thumb}", '<svg viewBox="0 0 100 100"><defs>'
            '<linearGradient id="g"><stop offset="0" stop-color="red"/>'
            '<stop offset="1" stop-color="blue"/></linearGradient>'
            '<clipPath id="c"><circle cx="50" cy="50" r="40"/></clipPath>'
            '<filter id="f"><feGaussianBlur stdDeviation="3"/></filter>'
            '</defs><rect width="100" height="100" fill="url(#g)" '
            'clip-path="url(#c)" filter="url(#f)"/></svg>', thumb)
    # images embarquees : data URI mutantes, dims extremes, repetitions
    grad = ("iVBORw0KGgoAAAANSUhEUgAAACAAAAAgCAYAAABzenr0AAAAMklEQVR4nO3OsQkA"
            "IBDAwAgWP7ab6xg2F0h/q86d6te76WsAAAAAAAAAAAAAAAAAAAAPUvkD7WyPq0"
            "MAAAAASUVORK5CYII=")
    def img(href, attrs='width="100" height="100"'):
        return (f'<svg viewBox="0 0 100 100"><image {attrs} '
                f'href="{href}"/></svg>')
    for i, href in enumerate([
            "data:image/png;base64," + grad[:20],
            "data:image/png;base64," + grad[:-8],
            "data:image/png;base64," + "A" * 5000,
            "data:image/png;base64," + grad.replace("A", "@", 5),
            "data:image/png;base64,====",
            "data:image/png;base64,",
            "data:,",
            "data:image/png," + "%89PNG%0D%0A%1A%0A" + "%00" * 100,
            "data:image/png,%zz%1",
            "data:image/jpeg;base64,/9j/4AAQSkZJRg==",
            "data:image/gif;base64,R0lGODdh",
            "https://example.invalid/x.png",
            "file:///etc/passwd",
            "../x.png",
            "data:image/png;base64," + grad + "====",
            "data:image/png;base64," + grad[:40] + " \n\t " + grad[40:],
            ]):
        add(f"image_href_{i}", img(href))
    for i, attrs in enumerate([
            'width="0" height="100"', 'width="-5" height="100"',
            'width="1e12" height="1e12"', 'width="1e-9" height="1e-9"',
            'x="-1e9" y="-1e9" width="2e9" height="2e9"',
            'width="100%" height="100%"',
            'width="100" height="100" transform="matrix(0,0,0,0,0,0)"',
            'width="100" height="100" transform="rotate(1e9)"',
            'width="100" height="100" preserveAspectRatio="xMidYMid slice"',
            'width="100" height="100" opacity="0"',
            'width="100" height="100" visibility="hidden"',
            ]):
        add(f"image_attrs_{i}", img("data:image/png;base64," + grad, attrs))
    # repetitions : cache (meme href) et distinctes (budget)
    add("image_repeat_200", '<svg viewBox="0 0 100 100">' +
        f'<image width="10" height="10" href="data:image/png;base64,{grad}"/>' * 200 + '</svg>')
    add("image_distinct_50", '<svg viewBox="0 0 100 100">' + "".join(
        f'<image width="10" height="10" href="data:image/png;base64,{grad[:-4]}{i:04d}"/>' for i in range(50)) + '</svg>')
    add("image_in_use", '<svg viewBox="0 0 100 100"><defs><g id="a">'
        f'<image width="100" height="100" href="data:image/png;base64,{grad}"/></g></defs>'
        '<use href="#a"/></svg>')
    add("image_in_clip", '<svg viewBox="0 0 100 100"><defs><clipPath id="c">'
        f'<image width="100" height="100" href="data:image/png;base64,{grad}"/></clipPath></defs>'
        '<rect width="100" height="100" fill="red" clip-path="url(#c)"/></svg>')
    add("image_filter_blur", '<svg viewBox="0 0 100 100"><defs>'
        '<filter id="f"><feGaussianBlur stdDeviation="2"/></filter></defs>'
        f'<image width="100" height="100" filter="url(#f)" href="data:image/png;base64,{grad}"/></svg>')
    add("image_fallback", '<svg viewBox="0 0 100 100">'
        f'<image width="100" height="100" href="data:image/png;base64,{grad}">'
        '<rect width="100" height="100" fill="red"/></image></svg>')
    add("switch_nested", '<svg viewBox="0 0 100 100"><switch><switch>'
        '<rect width="100" height="100" fill="red"/></switch>'
        '<rect width="100" height="100" fill="blue"/></switch></svg>')
    add("script_huge", '<svg viewBox="0 0 100 100"><script>' + "x" * 200000 +
        '</script><rect width="100" height="100" fill="red"/></svg>')
    return cases



def corpus_mutations(rng, count):
    corpus = os.path.join(HERE, "corpus")
    files = [f for f in sorted(os.listdir(corpus)) if f.endswith(".svg")]
    seeds = [open(os.path.join(corpus, f), "rb").read() for f in files]
    cases = []
    # troncatures a chaque offset des petits fichiers
    for f, data in zip(files, seeds):
        if len(data) <= 400:
            for off in range(0, len(data), 7):
                cases.append((f"tronc_{f}_{off}", data[:off], 160))
    interesting = [b"1e308", b"NaN", b"999999999", b"-1e12", b"0", b"<>",
                   b"url(#a) ", b"hsl(1e12,50%,50%)", b"&amp;", b"\x00\xff",
                   b"scale(1e12)", b'"', b"'", b"/", b"=", b"<!--", b"]]>"]
    for i in range(count):
        data = bytearray(rng.choice(seeds))
        for _ in range(rng.randint(1, 8)):
            op = rng.randint(0, 4)
            if not data:
                break
            pos = rng.randrange(len(data))
            if op == 0:
                data[pos] = rng.randrange(256)
            elif op == 1:
                data[pos:pos] = rng.choice(interesting)
            elif op == 2:
                del data[pos:pos + rng.randint(1, 30)]
            elif op == 3:
                # remplacer un nombre par un extreme
                data[pos:pos + rng.randint(1, 6)] = rng.choice(
                    EXTREMES).encode()
            else:
                data[pos:pos] = data[pos:pos + rng.randint(1, 60)]
        thumb = rng.choice([1, 3, 16, 64, 160, 256, 1024])
        cases.append((f"mut_{i}", bytes(data), thumb))
    return cases


def structured_random(rng, count):
    cases = []
    nums = EXTREMES + ["24", "12", "2", "0.1", "-5", "100"]
    for i in range(count):
        parts = [f'<svg viewBox="{rng.choice(nums)} {rng.choice(nums)} '
                 f'{rng.choice(nums)} {rng.choice(nums)}">']
        depth = 0
        for _ in range(rng.randint(1, 40)):
            k = rng.randint(0, 9)
            v = lambda: rng.choice(nums)  # noqa: E731
            if k == 0 and depth < 20:
                parts.append(f'<g transform="scale({v()}) rotate({v()})" '
                             f'opacity="{v()}" fill="hsl({v()},50%,50%)">')
                depth += 1
            elif k == 1 and depth:
                parts.append("</g>")
                depth -= 1
            elif k == 2:
                parts.append(f'<rect x="{v()}" y="{v()}" width="{v()}" '
                             f'height="{v()}" fill="red" stroke="black" '
                             f'stroke-width="{v()}"/>')
            elif k == 3:
                parts.append(f'<circle cx="{v()}" cy="{v()}" r="{v()}" '
                             f'fill="blue"/>')
            elif k == 4:
                d = " ".join(rng.choice(
                    [f"M{v()} {v()}", f"L{v()} {v()}", f"C{v()} {v()} {v()} "
                     f"{v()} {v()} {v()}", f"A{v()} {v()} {v()} 1 0 {v()} {v()}",
                     "Z", f"l{v()} {v()}", f"q{v()} {v()} {v()} {v()}"])
                    for _ in range(rng.randint(1, 30)))
                parts.append(f'<path d="{d}" fill="green" stroke="black" '
                             f'stroke-linejoin="round"/>')
            elif k == 5:
                pts = " ".join(f"{v()},{v()}" for _ in range(rng.randint(1, 50)))
                parts.append(f'<polygon points="{pts}" fill="red"/>')
            elif k == 6:
                parts.append(f'<use href="#{rng.choice(["a", "b", "x"])}" '
                             f'x="{v()}" y="{v()}"/>')
            elif k == 7:
                parts.append(f'<g id="{rng.choice(["a", "b"])}">'
                             f'<rect width="{v()}" height="{v()}"/></g>')
            elif k == 8:
                parts.append(f'<ellipse cx="{v()}" cy="{v()}" rx="{v()}" '
                             f'ry="{v()}" fill="hsl({v()},50%,50%)"/>')
            else:
                parts.append(f'<line x1="{v()}" y1="{v()}" x2="{v()}" '
                             f'y2="{v()}" stroke="black" stroke-width="{v()}" '
                             f'stroke-linecap="round"/>')
        parts.append("</g>" * depth + "</svg>")
        thumb = rng.choice([1, 16, 160, 256, 1024])
        cases.append((f"struct_{i}", "".join(parts), thumb))
    return cases


def main():
    n_rand = int(sys.argv[1]) if len(sys.argv) > 1 else 1500
    seed = int(sys.argv[2]) if len(sys.argv) > 2 else 20261224
    rng = random.Random(seed)
    cases = targeted()
    cases += corpus_mutations(rng, n_rand)
    cases += structured_random(rng, n_rand // 2)
    print(f"{len(cases)} cas, timeout {TIMEOUT}s/execution, "
          f"pile 1 Mio, gardes overflow+underflow, exact si rc=1")
    os.makedirs(CRASHDIR, exist_ok=True)
    failures = []
    t0 = time.time()
    with ProcessPoolExecutor(max_workers=4) as ex:
        for idx, (name, data, thumb, results) in enumerate(
                ex.map(check_case, cases, chunksize=8)):
            if data is not None:
                failures.append((name, thumb, results))
                safe = "".join(c if c.isalnum() or c in "-_." else "_"
                               for c in name)
                with open(os.path.join(CRASHDIR, safe + ".svg"), "wb") as f:
                    f.write(data if isinstance(data, bytes)
                            else data.encode())
                print(f"ECHEC {name} thumb={thumb} {results}")
            if (idx + 1) % 1000 == 0:
                print(f"  {idx + 1}/{len(cases)} "
                      f"({time.time() - t0:.0f}s, {len(failures)} echecs)")
    print(f"termine : {len(cases)} cas, {len(failures)} echecs, "
          f"{time.time() - t0:.0f}s")
    with open(os.path.join(CRASHDIR, "rapport.json"), "w") as f:
        json.dump([{"name": n, "thumb": t,
                    "results": [(k, v) for k, v in r]}
                   for n, t, r in failures], f, indent=1)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
