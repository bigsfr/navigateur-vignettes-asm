#!/usr/bin/env python3
"""Preuve PSP sur fichiers reels de Jerome (v4, 24 bits, RLE).

Reference Python independante ecrite depuis les octets : parseur de
blocs, canaux (bitmap WORD bas, canal WORD haut 1=R/2=V/3=B), RLE
compte exact, BGRA compare octet a octet au harnais assembleur ELF
(tests/harness_psp.asm, memes sources que le binaire Windows).
Contre-epreuve visuelle : reduction boite du rendu ASM a la taille de
la miniature JPEG embarquee, MAE contre cette miniature decodee par
PIL, permutations R/V/B et flips nettement pires. Planches PNG dans
preuves-psp/. Fuzz guard (pages PROT_NONE) : troncatures et mutations
graine fixe des fichiers reels.

Fichiers par defaut : ../../user/files/1268799536308.psp (2000x1454)
et 1268806894009.psp (1680x1050), ou arguments, ou $PSP_REEL_FILES
(separes par ':'). Absents = sortie 2 explicite, pas un succes.

Usage : python3 tests/test_psp_reel.py [fichier.psp ...]
"""
import hashlib
import io
import itertools
import os
import random
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import test_psp_v41 as T  # harnais/guard/check, memes sources ASM

FAILS = []


def check(name, cond, detail=""):
    print(("OK   " if cond else "ECHEC") + " " + name +
          (" " + detail if detail else ""))
    if not cond:
        FAILS.append(name)


def parse(path):
    d = open(path, "rb").read()
    assert d[:27] == b"Paint Shop Pro Image File\n\x1a"
    major, minor = struct.unpack_from("<HH", d, 32)
    pos, chans, jpeg, wh, attr = 36, [], None, None, None
    while pos + 10 <= len(d):
        marker, typ, length = struct.unpack_from("<IHI", d, pos)
        assert marker == 0x004B427E and pos + 10 + length <= len(d)
        data = d[pos + 10:pos + 10 + length]
        if typ == 0:
            wh = struct.unpack_from("<ii", data, 4)
            attr = struct.unpack_from("<HHH", data, 21)  # comp, bit, plans
        elif typ == 16:
            p = pos + 10 + 8
            while p + 10 <= pos + 10 + length:
                _m, t2, l2 = struct.unpack_from("<IHI", d, p)
                if t2 == 18:
                    cs, jl = struct.unpack_from("<II", d, p + 10)
                    jpeg = d[p + 10 + cs:p + 10 + cs + jl]
                p += 10 + l2
        elif typ == 3:
            p = pos + 10
            _m, _t, l2 = struct.unpack_from("<IHI", d, p)
            ld = d[p + 10:p + 10 + l2]
            cs = struct.unpack_from("<I", ld, 0)[0]
            q = p + 10 + cs + 8
            while q + 10 <= p + 10 + l2:
                _m3, _t3, l3 = struct.unpack_from("<IHI", d, q)
                cd = d[q + 10:q + 10 + l3]
                ccs, cl, _dib, typd = struct.unpack_from("<IIII", cd, 0)
                chans.append((typd & 0xFFFF, typd >> 16,
                              cd[ccs:ccs + cl]))
                q += 10 + l3
        pos += 10 + length
    assert pos == len(d)
    return d, (major, minor), wh, attr, chans, jpeg


def rle_exact(src, expected):
    """RLE PSP reel : controle>=128 repetition (controle&127) fois
    l'octet suivant, controle<128 litteral de controle octets."""
    out = bytearray()
    i = 0
    while len(out) < expected:
        c = src[i]
        i += 1
        if c & 128:
            assert c & 127
            out += bytes([src[i]]) * (c & 127)
            i += 1
        else:
            assert c
            out += src[i:i + c]
            i += c
    assert len(out) == expected and i == len(src), (len(out), i, len(src))
    return bytes(out)


def prove(path):
    from PIL import Image
    name = os.path.basename(path)
    data, ver, (w, h), attr, chans, jpeg = parse(path)
    planes = {ch: rle_exact(p, w * h) for bm, ch, p in chans if bm == 0}
    ref = bytearray(w * h * 4)  # BGRA
    ref[0::4], ref[1::4], ref[2::4] = planes[3], planes[2], planes[1]
    ref[3::4] = b"\xff" * (w * h)
    r = T.run_asm(data)
    hdr, pix = r if r else ({}, b"")
    check("%s en-tete" % name,
          ver == (4, 0) and attr == (1, 24, 1) and
          [(bm, ch) for bm, ch, _p in chans] == [(0, 1), (0, 2), (0, 3)],
          "v%d.%d %dx%d comp/bit/plans=%s canaux=%s" %
          (ver + (w, h, attr, [(bm, ch) for bm, ch, _p in chans])))
    check("%s ASM route couche pleine taille" % name,
          hdr.get("rc") == 1 and hdr.get("detail") == 43 + (1 << 8) and
          (hdr.get("srcW"), hdr.get("srcH")) == (w, h) and
          (hdr.get("outW"), hdr.get("outH")) == (w, h) and
          hdr.get("diag0") == 1 and hdr.get("diag1") == 5,
          str(hdr))
    check("%s ASM == reference BGRA octet a octet" % name,
          pix == bytes(ref),
          "sha256=%s" % hashlib.sha256(pix).hexdigest())
    # contre-epreuve miniature JPEG embarquee (PIL), ordre/orientation
    thumb = Image.open(io.BytesIO(jpeg)).convert("RGB")
    tb = thumb.tobytes()
    results = []
    for perm in itertools.permutations(range(3)):
        rgb = bytearray(w * h * 3)
        for dst, src in enumerate(perm):
            rgb[dst::3] = planes[src + 1]
        im = Image.frombytes("RGB", (w, h), bytes(rgb))
        for flip, im2 in (("normal", im),
                          ("flipV", im.transpose(Image.FLIP_TOP_BOTTOM)),
                          ("flipH", im.transpose(Image.FLIP_LEFT_RIGHT))):
            small = im2.resize(thumb.size, Image.BOX).tobytes()
            mae = sum(abs(a - b) for a, b in zip(small, tb)) / len(tb)
            results.append((mae, perm, flip))
    results.sort()
    check("%s ordre R,V,B haut->bas prouve vs miniature JPEG %s" %
          (name, thumb.size),
          results[0][1] == (0, 1, 2) and results[0][2] == "normal" and
          results[0][0] < 2.5 and results[1][0] > results[0][0] + 0.3,
          "MAE meilleur=%.3f, suivant=%.3f %s %s" %
          (results[0][0], results[1][0], results[1][1], results[1][2]))
    # planche visuelle : rendu ASM | miniature embarquee agrandie ;
    # dessous miniature | rendu ASM reduit boite a sa taille
    bgra = Image.frombytes("RGBA", (w, h), pix)
    b, g, rr, _a = bgra.split()
    asm_im = Image.merge("RGB", (rr, g, b))
    outdir = os.path.join(ROOT, "preuves-psp")
    os.makedirs(outdir, exist_ok=True)
    tw, th = 400, round(h * 400 / w)
    sheet = Image.new("RGB", (tw * 2 + 8, th + thumb.size[1] + 8),
                      (255, 255, 255))
    sheet.paste(asm_im.resize((tw, th), Image.LANCZOS), (0, 0))
    sheet.paste(thumb.resize((tw, th), Image.LANCZOS), (tw + 8, 0))
    sheet.paste(thumb, (0, th + 8))
    sheet.paste(asm_im.resize(thumb.size, Image.BOX), (tw + 8, th + 8))
    stem = os.path.splitext(name)[0]
    sheet.save(os.path.join(outdir, stem + "-asm-vs-thumb.png"))
    asm_im.resize((800, round(h * 800 / w)), Image.LANCZOS).save(
        os.path.join(outdir, stem + "-asm-800.png"))
    print("INFO planche preuves-psp/%s-asm-vs-thumb.png %s" %
          (stem, sheet.size))
    return data


def fuzz_real(data, name):
    cases = []
    offsets = list(range(0, 600, 37)) + \
        [len(data) // 4, len(data) // 2, 3 * len(data) // 4,
         len(data) - 100, len(data) - 1, len(data)]
    for n in offsets:
        cases.append(("tronc%d" % n, data[:n]))
    rnd = random.Random(20261225)
    for i in range(90):
        bad = bytearray(data)
        for _ in range(rnd.randrange(1, 9)):
            bad[rnd.randrange(len(bad))] = rnd.randrange(256)
        cases.append(("mut%d" % i, bytes(bad)))
    # longueurs de blocs de tete falsifiees
    for i, off in enumerate((36, 92, 158, 176, 210)):
        for val in (0, 1, 0xFFFFFFFF):
            bad = bytearray(data)
            if off + 10 <= len(bad):
                struct.pack_into("<I", bad, off + 6, val)
                cases.append(("len%d-%d" % (off, val), bytes(bad)))
    bad_cases = []
    for cname, blob in cases:
        try:
            p = T.run_guard(blob)
        except subprocess.TimeoutExpired:
            bad_cases.append(cname + ":timeout")
            continue
        if p.returncode != 0:
            bad_cases.append("%s:rc=%d %s" % (
                cname, p.returncode,
                p.stdout.decode(errors="replace").strip()))
    check("%s fuzz guard %d cas" % (name, len(cases)), not bad_cases,
          "; ".join(bad_cases[:8]))


def main():
    paths = sys.argv[1:]
    if not paths and os.environ.get("PSP_REEL_FILES"):
        paths = os.environ["PSP_REEL_FILES"].split(":")
    if not paths:
        base = os.path.join(ROOT, "..", "..", "user", "files")
        paths = [os.path.join(base, "1268799536308.psp"),
                 os.path.join(base, "1268806894009.psp")]
    missing = [p for p in paths if not os.path.isfile(p)]
    if missing:
        print("ECHEC fichiers reels absents :", ", ".join(missing))
        return 2
    T.build()
    for path in paths:
        data = prove(path)
        fuzz_real(data, os.path.basename(path))
    print("RESULTAT : %s" % ("0 echec" if not FAILS else
                             "ECHECS " + ", ".join(FAILS)))
    return 1 if FAILS else 0


if __name__ == "__main__":
    sys.exit(main())
