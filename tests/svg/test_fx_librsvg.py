#!/usr/bin/env python3
"""Preuves gradient/clip/filter/image : harnais ASM vs librsvg.

Compare les cas du corpus gradient_/clip_/filter_/image_/switch_/
script_/foreign_/animate_ (rc=1) et, si presents, les fichiers de
Jerome $NAV_CORPUS/TrixieForRil.svg et appart_t.svg (SweetHome3D :
84 images PNG embarquees, textures clippees, icones repetees)
(linearGradient href+gradientTransform herite, clipPath userSpaceOnUse,
feGaussianBlur sigma 420.885, clip apres filtre).
Sans librsvg : sortie 0 avec message (la reference Python ref_svg.py ne
couvre pas ces features).
Tolerance : gradient/clip comme le corpus (moyenne <=1,5/255,
<=2% pixels diff>32) ; flou plus large (noyau boites x3 ASM contre
noyau librsvg : moyenne <=5, <=5% pixels diff>32).
"""
import ctypes
import json
import os
import struct
import subprocess
import sys
import tempfile

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
HARNESS = os.path.join(HERE, "harness")


def build():
    subprocess.run(["nasm", "-f", "elf64", "harness.asm", "-o", "harness.o"],
                   cwd=HERE, check=True)
    subprocess.run(["ld", "harness.o", "-o", "harness"], cwd=HERE, check=True)


def run_asm(data, thumb):
    if isinstance(data, str):
        data = data.encode()
    with tempfile.NamedTemporaryFile(suffix=".svg", delete=False) as f:
        f.write(data)
        fin = f.name
    fout = fin + ".out"
    try:
        r = subprocess.run([HARNESS, fin, fout, str(thumb)],
                           capture_output=True, timeout=30)
        if r.returncode != 0:
            return {"crash": r.returncode}
        d = open(fout, "rb").read()
        h = struct.unpack("<16q", d[:128])
        out = {"rc": h[0], "detail": h[8], "outW": h[3], "outH": h[5],
               "workNeeded": h[7], "regsOk": h[10]}
        if h[0] == 1:
            bgra = np.frombuffer(d[128:], dtype=np.uint8).reshape(
                h[5], h[3], 4)
            out["rgba"] = bgra[:, :, [2, 1, 0, 3]].copy()
        return out
    finally:
        for p in (fin, fout):
            try:
                os.unlink(p)
            except OSError:
                pass


class Rsvg:
    def __init__(self):
        self.rsvg = ctypes.CDLL("librsvg-2.so.2")
        self.cairo = ctypes.CDLL("libcairo.so.2")
        self.gobject = ctypes.CDLL("libgobject-2.0.so.0")
        for f in (self.rsvg.rsvg_handle_new_from_data,
                  self.cairo.cairo_image_surface_create,
                  self.cairo.cairo_create,
                  self.cairo.cairo_image_surface_get_data):
            f.restype = ctypes.c_void_p

    def render(self, data, w, h):
        if isinstance(data, str):
            data = data.encode()

        class Rect(ctypes.Structure):
            _fields_ = [("x", ctypes.c_double), ("y", ctypes.c_double),
                        ("width", ctypes.c_double),
                        ("height", ctypes.c_double)]

        err = ctypes.c_void_p()
        handle = self.rsvg.rsvg_handle_new_from_data(
            data, len(data), ctypes.byref(err))
        if not handle:
            raise RuntimeError("rsvg parse")
        surf = self.cairo.cairo_image_surface_create(0, w, h)
        cr = self.cairo.cairo_create(surf)
        vp = Rect(0, 0, w, h)
        self.rsvg.rsvg_handle_render_document(
            handle, cr, ctypes.byref(vp), ctypes.byref(err))
        self.cairo.cairo_surface_flush(surf)
        stride = self.cairo.cairo_image_surface_get_stride(surf)
        ptr = self.cairo.cairo_image_surface_get_data(surf)
        raw = ctypes.string_at(ptr, stride * h)
        a = np.frombuffer(raw, dtype=np.uint8).reshape(h, stride)
        a = a[:, :w * 4].reshape(h, w, 4).copy()  # BGRA premultiplie
        self.cairo.cairo_destroy(cr)
        self.cairo.cairo_surface_destroy(surf)
        self.gobject.g_object_unref(handle)
        bgra = a.astype(np.float64)
        alpha = bgra[:, :, 3:4] / 255.0
        rgb = np.where(alpha > 0, bgra[:, :, :3] / np.maximum(alpha, 1e-9), 0)
        out = np.zeros((h, w, 4), dtype=np.uint8)
        out[:, :, :3] = np.clip(np.round(rgb[:, :, ::-1]), 0, 255)
        out[:, :, 3] = a[:, :, 3]
        out[a[:, :, 3] == 0] = 0
        return out


def compare(rsvg, name, data, thumb, mean_max, frac_max, failures):
    r = run_asm(data, thumb)
    if "crash" in r or r["rc"] != 1:
        failures.append(f"{name}: ASM {r}")
        print(f"ECHEC {name}: ASM {r}")
        return
    ref = rsvg.render(data, r["outW"], r["outH"])
    diff = np.abs(r["rgba"].astype(int) - ref.astype(int))
    mean = float(diff.mean())
    frac = float((diff.max(axis=2) > 32).mean())
    ok = mean <= mean_max and frac <= frac_max and r["regsOk"] == 1
    print(f"{'ok  ' if ok else 'ECHEC'} {name}: moyenne {mean:.3f}/255 "
          f"frac>32 {frac:.4f} max {int(diff.max())} "
          f"workNeeded {r['workNeeded']}")
    if not ok:
        failures.append(name)


def main():
    try:
        rsvg = Rsvg()
    except OSError as e:
        print(f"librsvg absent ({e}) : comparaison sautee")
        return 0
    build()
    failures = []
    manifest = json.load(open(os.path.join(HERE, "corpus", "manifest.json")))
    for case in manifest:
        if case["rc"] != 1:
            continue
        if case["name"] == "image_w_only":
            # divergence assumee : ratio conserve (navigateurs/SVG2)
            # contre hauteur intrinseque chez librsvg
            continue
        if not case["name"].startswith(("gradient_", "clip_", "filter_",
                                        "image_", "switch_", "script_",
                                        "foreign_", "animate_")):
            continue
        data = open(os.path.join(HERE, "corpus", case["file"]), "rb").read()
        blur = case["name"].startswith("filter_")
        # image : bilineaire+mip maison contre filtre cairo, ecart
        # d'echantillonnage inherent sur les degradés/alpha
        mean_max, frac_max = (5.0, 0.05) if blur else \
            (5.0, 0.03) if case["name"] == "image_jpeg" else \
            (3.0, 0.03) if case["name"].startswith("image_") else (1.5, 0.02)
        if case["name"] == "filter_group":
            # librsvg elargit le sigma d'un filtre de groupe (mesure :
            # rouge 95/255 au centre du cercle bleu, sigma 3) ; le rendu
            # ASM suit la spec (primitiveUnits=userSpaceOnUse).
            frac_max = 0.10
        compare(rsvg, case["name"], data, case["thumb"],
                mean_max, frac_max, failures)
    trixie = os.path.join(os.environ.get("NAV_CORPUS", os.path.join(os.path.dirname(os.path.abspath(__file__)), "corpus-local")), "TrixieForRil.svg")
    if os.path.exists(trixie):
        data = open(trixie, "rb").read()
        for thumb in (256, 160, 64):
            compare(rsvg, f"TrixieForRil thumb={thumb}", data, thumb,
                    2.0, 0.02, failures)
    appart = os.path.join(os.environ.get("NAV_CORPUS", os.path.join(os.path.dirname(os.path.abspath(__file__)), "corpus-local")), "appart_t.svg")
    if not os.path.exists(appart):
        appart = os.path.expanduser("~/workspace/user/files/appart_t.svg")
    if os.path.exists(appart):
        data = open(appart, "rb").read()
        for thumb in (256, 160, 64):
            # textures/icones fortement reduites : filtrage different
            # de cairo (MAE mesuree 3,55 a 256), geometrie identique
            compare(rsvg, f"appart_t thumb={thumb}", data, thumb,
                    8.0, 0.10, failures)
    if failures:
        print(f"\n{len(failures)} ECHEC(S): {failures}")
        return 1
    print("\nTOUT PASSE")
    return 0


if __name__ == "__main__":
    sys.exit(main())
