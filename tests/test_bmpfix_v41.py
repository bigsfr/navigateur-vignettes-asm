#!/usr/bin/env python3
"""Preuves bmpfix.inc (DecodeBmpRleNative, ABI decoders.inc).

Corpus de Jerome (BMP 1bpp, RLE8, BMP internes des IAF dont RLE4
Wallp0) et synthetiques compares pixel a pixel (BGRA) a Pillow ;
cas ou Pillow est bogue/refuse (RLE sparse/delta, absolu RLE4 impair,
run traversant la ligne) compares a une reference spec MS ecrite ici.
Fuzz guard (pages PROT_NONE) : mutations et troncatures, aucun
crash/timeout accepte, rc decodeur toujours dans {0,1,2,3}.

Usage : python3 tests/test_bmpfix_v41.py
"""
import io
import os
import random
import struct
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FILES = os.environ.get("NAV_CORPUS", os.path.join(os.path.dirname(os.path.abspath(__file__)), "corpus-local"))
TMP = "/tmp/bmpfix-test"
FAILS = []


def check(name, cond, detail=""):
    print(("OK   " if cond else "ECHEC") + " " + name +
          (" " + detail if detail else ""))
    if not cond:
        FAILS.append(name)


def build():
    os.makedirs(TMP, exist_ok=True)
    subprocess.run(["nasm", "-f", "elf64", "-i", ROOT + "/",
                    "tests/harness_bmpfix.asm", "-o", TMP + "/hb.o"],
                   cwd=ROOT, check=True)
    subprocess.run(["ld", TMP + "/hb.o", "-o", TMP + "/hb"], check=True)
    subprocess.run(["nasm", "-f", "elf64", "-DGUARD_EXPORT", "-i",
                    ROOT + "/", "tests/harness_bmpfix.asm",
                    "-o", TMP + "/hbg.o"], cwd=ROOT, check=True)
    subprocess.run(["gcc", "-O2", "tests/harness_guard_bmpfix.c",
                    TMP + "/hbg.o", "-o", TMP + "/guard"],
                   cwd=ROOT, check=True, capture_output=True)


def run_asm(data):
    path = TMP + "/in.bmp"
    with open(path, "wb") as f:
        f.write(data)
    p = subprocess.run([TMP + "/hb", path, path + ".out", "160"],
                       capture_output=True, timeout=20)
    if p.returncode != 0:
        return None, None
    d = open(path + ".out", "rb").read()
    return struct.unpack("<8q", d[:64]), d[64:]


def guard(data, *args):
    path = TMP + "/g.bmp"
    with open(path, "wb") as f:
        f.write(data)
    p = subprocess.run([TMP + "/guard", path] + [str(a) for a in args],
                       capture_output=True, timeout=20)
    return p.returncode, p.stdout.decode(errors="replace").strip()


def pillow_bgra(data):
    from PIL import Image
    im = Image.open(io.BytesIO(data))
    im.load()
    rgba = im.convert("RGBA").tobytes()
    b = bytearray(len(rgba))
    b[0::4] = rgba[2::4]
    b[1::4] = rgba[1::4]
    b[2::4] = rgba[0::4]
    b[3::4] = rgba[3::4]
    return im.size, bytes(b)


def vs_pillow(name, data):
    hdr, pix = run_asm(data)
    try:
        size, ref = pillow_bgra(data)
    except Exception as e:
        check(name, False, "Pillow refuse: %s" % e)
        return
    check(name, hdr is not None and hdr[0] == 1 and
          (hdr[1], hdr[2]) == size and (hdr[3], hdr[5]) == size and
          pix == ref,
          "hdr=%s" % (hdr,))


# ------------------------------------------------------------- fabriques
def bmp(w, h, bpp, comp, data, pal=b"", clr=0, topdown=False, dib=40,
        extra=b"", gap=0):
    off = 14 + 40 + len(extra) + len(pal) + gap  # extra = dib-40 ou masques
    hh = -h if topdown else h
    hdr = b"BM" + struct.pack("<IHHI", off + len(data), 0, 0, off)
    hdr += struct.pack("<IiiHHIIiiII", dib, w, hh, 1, bpp, comp,
                       len(data), 2835, 2835, clr, 0)
    return hdr + extra + pal + b"\x00" * gap + data


def core_bmp(w, h, bpp, data, pal=b""):
    off = 14 + 12 + len(pal)
    return (b"BM" + struct.pack("<IHHI", off + len(data), 0, 0, off) +
            struct.pack("<IHHHH", 12, w, h, 1, bpp) + pal + data)


def pal_bytes(n, rng, entry=4):
    out = bytearray()
    for _ in range(n):
        out += bytes([rng.randrange(256) for _ in range(3)])
        if entry == 4:
            out.append(rng.randrange(256))   # reserve, doit etre ignore
    return bytes(out)


def raw_rows(w, h, bpp, px, topdown=False):
    """px[y][x] index ou tuple BGR(A) ou valeur 16 bits -> donnees brutes."""
    stride = ((w * bpp + 31) // 32) * 4
    rows = []
    for y in range(h):
        row = bytearray(stride)
        for x in range(w):
            v = px[y][x]
            if bpp == 1:
                if v:
                    row[x // 8] |= 0x80 >> (x % 8)
            elif bpp == 4:
                row[x // 2] |= (v & 15) << (4 if x % 2 == 0 else 0)
            elif bpp == 8:
                row[x] = v
            elif bpp == 16:
                struct.pack_into("<H", row, x * 2, v)
            elif bpp == 24:
                row[x * 3:x * 3 + 3] = bytes(v[:3])
            elif bpp == 32:
                row[x * 4:x * 4 + 4] = bytes(v[:4])
        rows.append(bytes(row))
    if not topdown:
        rows.reverse()
    return b"".join(rows)


def rle_encode(w, h, bpp, px, rng):
    """Encodeur RLE8/RLE4 : runs + absolus + EOL, EOF final."""
    out = bytearray()
    for ry in range(h):
        y = h - 1 - ry
        x = 0
        while x < w:
            run = 1
            while x + run < w and px[y][x + run] == px[y][x] and run < 255:
                run += 1
            if run >= 3 or w - x < 3:
                n = min(run, w - x)
                if bpp == 8:
                    out += bytes([n, px[y][x]])
                else:
                    out += bytes([n, (px[y][x] << 4) | px[y][x]])
                x += n
            else:
                n = min(w - x, rng.choice([3, 4, 5, 6, 7, 8, 255]))
                if bpp == 4 and n % 2:
                    n += 1            # absolu pair : Pillow bogue en impair
                    n = min(n, w - x)
                    if n < 3:
                        n = w - x
                out += bytes([0, n])
                if bpp == 8:
                    body = bytes(px[y][x:x + n])
                else:
                    body = bytearray()
                    for i in range(0, n, 2):
                        hi = px[y][x + i]
                        lo = px[y][x + i + 1] if i + 1 < n else 0
                        body.append((hi << 4) | lo)
                    body = bytes(body)
                out += body
                if len(body) % 2:
                    out.append(0)
                x += n
        if ry < h - 1:
            out += b"\x00\x00"
    out += b"\x00\x01"
    return bytes(out)


def spec_rle_bgra(w, h, bpp, stream, pal):
    """Reference spec MS (sparse=palette[0], clip ligne, delta)."""
    def col(i):
        return pal[i * 4:i * 4 + 3] + b"\xff"
    out = [col(0)] * (w * h)
    x = y = 0
    i = 0
    while i + 1 < len(stream):
        a, b = stream[i], stream[i + 1]
        i += 2
        if a:
            for k in range(a):
                idx = b if bpp == 8 else (b >> 4 if k % 2 == 0 else b & 15)
                if 0 <= x < w and 0 <= y < h:
                    out[(h - 1 - y) * w + x] = col(idx)
                x += 1
        elif b == 0:
            x, y = 0, y + 1
        elif b == 1:
            break
        elif b == 2:
            x += stream[i]
            y += stream[i + 1]
            i += 2
        else:
            nb = b if bpp == 8 else (b + 1) // 2
            for k in range(b):
                if bpp == 8:
                    idx = stream[i + k]
                else:
                    byte = stream[i + k // 2]
                    idx = byte >> 4 if k % 2 == 0 else byte & 15
                if 0 <= x < w and 0 <= y < h:
                    out[(h - 1 - y) * w + x] = col(idx)
                x += 1
            i += nb + (nb & 1)
    return b"".join(out)


def iaf_inner(data):
    """Expansion IAF (RLE bit31 ou LZSS) -> BMP interne, ref Python."""
    size = struct.unpack("<I", data[8:12])[0]
    if size & 0x80000000:
        out = bytearray()
        for i in range(12, len(data) - 1, 2):
            out += bytes([data[i]]) * data[i + 1]
        assert len(out) == (size & 0x7FFFFFFF)
        return bytes(out)
    src = data[12:]
    ring = bytearray(4096)
    r = 4078
    out = bytearray()
    i = 0
    while i < len(src) and len(out) < size:
        flags = src[i]
        i += 1
        for bit in range(8):
            if len(out) >= size:
                break
            if flags >> bit & 1:
                if i >= len(src):
                    break
                c = src[i]
                i += 1
                out.append(c)
                ring[r] = c
                r = (r + 1) & 0xFFF
            else:
                if i + 1 >= len(src):
                    break
                a, bb = src[i], src[i + 1]
                i += 2
                pos = a | ((bb & 0xF0) << 4)
                for k in range((bb & 0xF) + 3):
                    if len(out) >= size:
                        break
                    c = ring[(pos + k) & 0xFFF]
                    out.append(c)
                    ring[r] = c
                    r = (r + 1) & 0xFFF
    if len(out) == size - 1:
        out.append(out[-1])          # dernier octet perdu (hiv007/Wallp0)
    assert len(out) == size, (len(out), size)
    return bytes(out)


def main():
    build()
    rng = random.Random(41)

    synthetic_only = '--synthetic-only' in sys.argv
    if synthetic_only:
        print('SKIP private corpus by explicit synthetic-only option')
    else:
        # ---- corpus Jerome : BMP directs
        for n in ["IMAGE11.BMP", "IMAGE9.BMP", "MAGE8.BMP",
                  "NEW-10.BMP", "NEW-11.BMP"]:
            vs_pillow("corpus " + n, open(os.path.join(FILES, n), "rb").read())

        # ---- corpus : BMP internes des IAF (dont 4bpp bitmap3, RLE4 Wallp0,
        #      2e dword=1 IT020S/IT023S : l'en-tete IAF est l'affaire de
        #      main.asm, ici on prouve le BMP une fois expanse)
        for n in ["bitmap3.iaf", "hwaku.iaf", "IT020S.iaf", "IT023S.iaf",
                  "IT023.iaf", "MDEV0204.iaf", "tb0000.iaf", "Wallp0.iaf"]:
            inner = iaf_inner(open(os.path.join(FILES, n), "rb").read())
            vs_pillow("corpus IAF interne " + n, inner)

    # ---- bruts synthetiques vs Pillow
    for bpp, maxv in [(1, 1), (4, 15), (8, 255)]:
        for (w, h, td) in [(13, 7, False), (16, 16, True), (1, 1, False),
                           (31, 3, False), (64, 40, False)]:
            px = [[rng.randrange(maxv + 1) for _ in range(w)]
                  for _ in range(h)]
            pal = pal_bytes(1 << bpp, rng)
            d = bmp(w, h, bpp, 0, raw_rows(w, h, bpp, px, td), pal,
                    clr=0, topdown=td)
            vs_pillow("brut %dbpp %dx%d td=%s" % (bpp, w, h, td), d)
    # clrUsed partiel + trou avant donnees + DIB 108/124
    px = [[rng.randrange(16) for _ in range(20)] for _ in range(9)]
    vs_pillow("8bpp clrUsed=16 gap=7",
              bmp(20, 9, 8, 0, raw_rows(20, 9, 8, px),
                  pal_bytes(16, rng), clr=16, gap=7))
    for dib in (108, 124):
        vs_pillow("8bpp DIB%d" % dib,
                  bmp(20, 9, 8, 0, raw_rows(20, 9, 8, px),
                      pal_bytes(256, rng), dib=dib, extra=bytes(dib - 40)))
    # core header 12, palette 3 octets
    for bpp, maxv in [(1, 1), (4, 15), (8, 255)]:
        px = [[rng.randrange(maxv + 1) for _ in range(17)]
              for _ in range(5)]
        vs_pillow("core12 %dbpp" % bpp,
                  core_bmp(17, 5, bpp, raw_rows(17, 5, bpp, px),
                           pal_bytes(1 << bpp, rng, entry=3)))
    px = [[tuple(rng.randrange(256) for _ in range(3)) for _ in range(19)]
          for _ in range(11)]
    vs_pillow("core12 24bpp", core_bmp(19, 11, 24, raw_rows(19, 11, 24, px)))
    # 16/24/32 bruts, bitfields
    px = [[rng.randrange(65536) for _ in range(23)] for _ in range(6)]
    vs_pillow("16bpp 555", bmp(23, 6, 16, 0, raw_rows(23, 6, 16, px)))
    vs_pillow("16bpp 565 bitfields",
              bmp(23, 6, 16, 3, raw_rows(23, 6, 16, px),
                  extra=struct.pack("<III", 0xF800, 0x07E0, 0x001F)))
    px = [[tuple(rng.randrange(256) for _ in range(3)) for _ in range(21)]
          for _ in range(8)]
    vs_pillow("24bpp", bmp(21, 8, 24, 0, raw_rows(21, 8, 24, px)))
    vs_pillow("24bpp topdown",
              bmp(21, 8, 24, 0, raw_rows(21, 8, 24, px, True), topdown=True))
    px = [[tuple(rng.randrange(256) for _ in range(4)) for _ in range(21)]
          for _ in range(8)]
    vs_pillow("32bpp alpha reserve ignore",
              bmp(21, 8, 32, 0, raw_rows(21, 8, 32, px)))
    vs_pillow("32bpp bitfields",
              bmp(21, 8, 32, 3, raw_rows(21, 8, 32, px),
                  extra=struct.pack("<III", 0xFF0000, 0xFF00, 0xFF)))

    # ---- BMP ecrits par Pillow
    from PIL import Image
    for mode, size in [("1", (37, 23)), ("P", (41, 29)), ("RGB", (33, 17)),
                       ("L", (29, 13))]:
        im = Image.new(mode, size)
        im.putdata([rng.randrange(256) if mode != "1" else
                    rng.randrange(2) * 255 for _ in range(size[0] * size[1])])
        if mode == "P":
            im.putpalette([rng.randrange(256) for _ in range(768)])
        buf = io.BytesIO()
        im.save(buf, "BMP")
        vs_pillow("Pillow save " + mode, buf.getvalue())

    # ---- RLE synthetiques vs Pillow (couverture complete)
    for bpp, maxv in [(8, 255), (4, 15)]:
        for (w, h) in [(40, 25), (7, 3), (128, 64), (1, 1), (3, 9)]:
            px = [[rng.choice([0, 1, 2, rng.randrange(maxv + 1)])
                   for _ in range(w)] for _ in range(h)]
            pal = pal_bytes(1 << bpp, rng)
            stream = rle_encode(w, h, bpp, px, rng)
            d = bmp(w, h, bpp, 1 if bpp == 8 else 2, stream, pal)
            if bpp == 8:
                vs_pillow("RLE8 %dx%d" % (w, h), d)
                vs_pillow("RLE8 %dx%d sans EOF" % (w, h),
                          bmp(w, h, bpp, 1, stream[:-2], pal))
            else:
                # Pillow RLE4 bogue (absolus : pixels perdus/refus) :
                # reference spec MS, le corpus Wallp0 reste vs Pillow.
                for suffix, st in [("", stream), (" sans EOF", stream[:-2])]:
                    hdr, pix = run_asm(bmp(w, h, bpp, 2, st, pal))
                    check("RLE4 %dx%d%s (spec)" % (w, h, suffix),
                          hdr is not None and hdr[0] == 1 and
                          pix == spec_rle_bgra(w, h, bpp, stream, pal))

    # ---- cas spec ou Pillow refuse/bogue : reference MS ici
    pal8 = pal_bytes(256, rng)
    cases = [
        ("RLE8 sparse EOF", 4, 2, 8, bytes([2, 10, 0, 0, 1, 20, 0, 1])),
        ("RLE8 delta", 4, 2, 8,
         bytes([1, 10, 0, 2, 1, 0, 2, 20, 0, 0, 4, 30, 0, 0, 0, 1])),
        ("RLE8 run traverse ligne (clip)", 4, 2, 8,
         bytes([6, 7, 0, 0, 4, 9, 0, 1])),
        ("RLE8 absolu impair", 4, 1, 8,
         bytes([0, 3, 30, 40, 50, 0, 1, 60, 0, 1])),
    ]
    pal4 = pal_bytes(16, rng)
    cases += [
        ("RLE4 absolu impair 5", 5, 1, 4,
         bytes([0, 5, 0x12, 0x34, 0x50, 0, 0, 1])),
        ("RLE4 absolu impair 3", 3, 1, 4,
         bytes([0, 3, 0x12, 0x30, 0, 0, 1])),
        ("RLE4 sparse", 4, 2, 4, bytes([2, 0x33, 0, 1])),
        ("RLE4 run alterne", 5, 1, 4, bytes([5, 0xAB, 0, 1])),
    ]
    for name, w, h, bpp, stream in cases:
        pal = pal8 if bpp == 8 else pal4
        d = bmp(w, h, bpp, 1 if bpp == 8 else 2, stream, pal)
        hdr, pix = run_asm(d)
        ref = spec_rle_bgra(w, h, bpp, stream, pal)
        check(name + " (spec)", hdr is not None and hdr[0] == 1 and
              pix == ref, "hdr=%s" % (hdr,))

    # ---- refus propres + retours capacites
    if synthetic_only:
        good = bmp(500, 814, 8, 1, rle_encode(500, 814, 8, [[rng.randrange(4) for _ in range(500)] for _ in range(814)], rng), pal_bytes(256, rng))
    else:
        good = open(os.path.join(FILES, "NEW-10.BMP"), "rb").read()
    rc, out = guard(good, 1024, 1 << 20)
    check("retour 2 outCap", rc == 0 and "rc=2" in out and
          "src=500x814" in out and "detail=67600" in out, out)
    rc, out = guard(good, 1 << 22, 512)
    check("retour 3 workCap", rc == 0 and "rc=3" in out and
          "workNeeded=1024" in out, out)
    for name, d in [
            ("vide", b""),
            ("pas BM", b"ZZ" + good[2:]),
            ("tronque en-tete", good[:30]),
            ("tronque flux RLE", good[:2000]),
            ("bpp 2", bmp(4, 4, 2, 0, bytes(64), pal_bytes(4, rng))),
            ("comp 4 JPEG", bmp(4, 4, 24, 4, bytes(64))),
            ("RLE8 sur 4bpp", bmp(4, 4, 4, 1, bytes([4, 1, 0, 1]),
                                  pal_bytes(16, rng))),
            ("largeur 0", bmp(0, 4, 8, 0, b"", pal_bytes(256, rng))),
            ("hauteur INT_MIN",
             bmp(4, 4, 8, 0, bytes(64), pal_bytes(256, rng))[:22] +
             struct.pack("<i", -2147483648) +
             bmp(4, 4, 8, 0, bytes(64), pal_bytes(256, rng))[26:]),
            ("palette tronquee", good[:500]),
            ("dataOff hors fichier",
             good[:10] + struct.pack("<I", 10 ** 9) + good[14:]),
    ]:
        rc, out = guard(d)
        check("refus " + name, rc == 0 and "rc=0" in out, out)

    # ---- fuzz guard : mutations + troncatures des corpus et synthetiques
    if synthetic_only:
        seeds = [bmp(513, 301, 24, 0, raw_rows(513, 301, 24, [[(x%256,y%256,(x+y)%256) for x in range(513)] for y in range(301)]))]
    else:
        seeds = [open(os.path.join(FILES, n), "rb").read() for n in
                 ["IMAGE11.BMP", "NEW-10.BMP", "MAGE8.BMP"]]
        seeds.append(iaf_inner(open(os.path.join(FILES, "Wallp0.iaf"),
                                     "rb").read()))
    seeds.append(bmp(40, 25, 8, 1,
                     rle_encode(40, 25, 8,
                                [[rng.randrange(4) for _ in range(40)]
                                 for _ in range(25)], rng),
                     pal_bytes(256, rng)))
    n_fuzz = 0
    bad = 0
    for trial in range(700):
        d = bytearray(rng.choice(seeds))
        op = rng.randrange(4)
        if op == 0 and len(d) > 2:            # troncature
            d = d[:rng.randrange(len(d))]
        elif op == 1:                          # mutations octets
            for _ in range(rng.randrange(1, 9)):
                d[rng.randrange(len(d))] = rng.randrange(256)
        elif op == 2:                          # champs d'en-tete
            for off, fmt in [(10, "<I"), (14, "<I"), (18, "<i"),
                             (22, "<i"), (28, "<H"), (30, "<I"),
                             (46, "<I")]:
                if rng.random() < 0.5:
                    v = rng.choice([0, 1, 2, 3, 4, 8, 12, 16, 24, 32,
                                    40, 255, 256, 16384, 16385,
                                    2 ** 31 - 1])
                    if fmt == "<H":
                        v &= 0xFFFF
                    struct.pack_into(fmt, d, off, v)
        else:                                  # mutations flux seulement
            for _ in range(rng.randrange(1, 33)):
                i = rng.randrange(len(d))
                d[i] ^= 1 << rng.randrange(8)
        try:
            rc, out = guard(bytes(d))
        except subprocess.TimeoutExpired:
            rc, out = -99, "timeout"
        n_fuzz += 1
        if rc != 0:
            bad += 1
            print("  fuzz ECHEC trial=%d rc=%s %s" % (trial, rc, out))
            if bad >= 5:
                break
    check("fuzz guard %d cas" % n_fuzz, bad == 0, "%d echecs" % bad)

    print()
    if FAILS:
        print("ECHECS (%d) : %s" % (len(FAILS), ", ".join(FAILS)))
        return 1
    print("TOUT OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
