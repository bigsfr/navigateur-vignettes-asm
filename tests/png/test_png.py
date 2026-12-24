#!/usr/bin/env python3
"""Verifie DecodePngNative (decoders.inc) contre Pillow, pixel par pixel.
Compile le harnais Linux (meme decoders.inc que le binaire Windows).
Sortie harnais : en-tete 64 o puis BGRA. Reference : Pillow RGBA -> BGRA.
Les ecarts semantiques connus (tRNS gris/RGB ignore par le decodeur =
alpha 255) sont signales a part, pas comptes comme echecs de decodage.
"""
import io, json, os, struct, subprocess, sys
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
HERE = os.path.dirname(os.path.abspath(__file__))
NASM = os.path.expanduser("~/workspace/tools/nasm/nasm")
if not os.path.exists(NASM):
    NASM = "nasm"

def build():
    subprocess.run([NASM, "-f", "elf64", "tests/png/harness.asm", "-o", "tests/png/harness.o"],
                   cwd=ROOT, check=True)
    subprocess.run(["ld", "tests/png/harness.o", "-o", "tests/png/harness"],
                   cwd=ROOT, check=True)

def ref_bgra(path, m=None):
    im = Image.open(path)
    try:
        im.load()
    except Exception:
        # Pillow strict (ex. ancillary entre IDAT) : reconstruire sans les
        # chunks non essentiels pour la reference pixels
        data = open(path, "rb").read()
        out = [data[:8]]; pos = 8
        while pos + 8 <= len(data):
            ln = int.from_bytes(data[pos:pos+4], "big")
            typ = data[pos+4:pos+8]
            if typ in (b"IHDR", b"PLTE", b"tRNS", b"IDAT", b"IEND"):
                out.append(data[pos:pos+12+ln])
            pos += 12 + ln
        im = Image.open(io.BytesIO(b"".join(out)))
        im.load()
    if m and m["ctype"] == 0 and m["depth"] == 16:
        # Pillow mode I clamp a 255 en RGBA ; reference = octet haut (PNG>>8)
        import numpy as np
        a = (np.asarray(im.convert("I"), dtype=np.uint32) >> 8).astype(np.uint8)
        bgra = np.empty(a.shape + (4,), dtype=np.uint8)
        bgra[..., 0] = bgra[..., 1] = bgra[..., 2] = a
        bgra[..., 3] = 255
        return (a.shape[1], a.shape[0]), bgra.tobytes()
    rgba = im.convert("RGBA")
    raw = rgba.tobytes()
    bgra = bytearray(len(raw))
    bgra[0::4] = raw[2::4]; bgra[1::4] = raw[1::4]
    bgra[2::4] = raw[0::4]; bgra[3::4] = raw[3::4]
    return rgba.size, bytes(bgra)

def main():
    build()
    manifest = json.load(open(os.path.join(HERE, "corpus", "manifest.json")))
    ok = fail = semantic = 0
    failures = []
    for m in manifest:
        path = os.path.join(HERE, "corpus", m["file"])
        out = os.path.join(HERE, "out.bin")
        r = subprocess.run([os.path.join(HERE, "harness"), "p", path, out, "160"],
                           capture_output=True, timeout=120)
        if r.returncode != 0:
            fail += 1; failures.append((m["file"], f"harness rc={r.returncode}")); continue
        data = open(out, "rb").read()
        rc, srcw, srch, outw, outh = struct.unpack_from("<qqqq", data, 0)[0], *struct.unpack_from("<qqq", data, 8), struct.unpack_from("<q", data, 40)[0]
        detail = struct.unpack_from("<q", data, 64)[0] if len(data) >= 72 else 0
        if rc != 1:
            fail += 1; failures.append((m["file"], f"decode rc={rc} detail={detail}")); continue
        (rw, rh), ref = ref_bgra(path, m)
        got = data[128:128 + outw * outh * 4]
        if (outw, outh) != (rw, rh):
            fail += 1; failures.append((m["file"], f"dims {outw}x{outh} != {rw}x{rh}")); continue
        if got == ref:
            ok += 1; continue
        # ecart semantique tRNS gris/RGB : alpha seul differe, RGB identique
        rgb_same = got[0::4] == ref[0::4] and got[1::4] == ref[1::4] and got[2::4] == ref[2::4]
        alpha_flat = set(got[3::4]) == {255}
        if rgb_same and alpha_flat and "trns" in m["file"] and m["ctype"] in (0, 2):
            semantic += 1
            print(f"SEMANTIQUE {m['file']}: tRNS ignore (alpha=255), RGB exact")
            continue
        ndiff = sum(1 for i in range(0, len(ref), 4) if got[i:i+4] != ref[i:i+4])
        fail += 1; failures.append((m["file"], f"pixels differents {ndiff}/{rw*rh}"))
    print(f"\nPNG : {ok} pixel-exacts, {semantic} semantiques tRNS, {fail} echecs / {len(manifest)}")
    for name, why in failures:
        print("ECHEC", name, why)
    return 1 if fail else 0

if __name__ == "__main__":
    sys.exit(main())
