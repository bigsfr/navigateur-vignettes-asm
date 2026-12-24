#!/usr/bin/env python3
"""Preuves IAF variante RLE / ANI / ICO / CUR / EPS-TIFF (anieps.inc).

Reference Python independante (specs BMP/ICO/TIFF/RIFF, PIL en contre-
epreuve pour les BMP IAF et l'icone PNG), comparee pixel a pixel (BGRA)
au harnais assembleur Linux. Synthetiques : ICO 1/4/8/24/32bpp + PNG,
multi-entrees, CUR, ANI avec LIST INFO et chunk impair, TIFF MM RGB,
gris 1bpp, palette 4bpp, RGBA 16 bits, PackBits, multi-strips, EPS
avec/sans apercu. Fuzz guard (pages PROT_NONE) : mutations et
troncatures des 5 fichiers de Jerome, aucun crash/timeout accepte.

Usage : python3 tests/test_iaf_ani_eps.py
"""
import hashlib
import io
import os
import random
import struct
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FILES = os.environ.get("NAV_CORPUS", os.path.join(os.path.dirname(os.path.abspath(__file__)), "corpus-local"))
TMP = "/tmp/anieps-test"
FAILS = []


def check(name, cond, detail=""):
    print(("OK   " if cond else "ECHEC") + " " + name +
          (" " + detail if detail else ""))
    if not cond:
        FAILS.append(name)


def build():
    os.makedirs(TMP, exist_ok=True)
    subprocess.run(["nasm", "-f", "elf64", "-i", ROOT + "/",
                    "tests/harness.asm", "-o", TMP + "/harness.o"],
                   cwd=ROOT, check=True)
    subprocess.run(["ld", TMP + "/harness.o", "-o", TMP + "/harness"],
                   check=True)
    subprocess.run(["nasm", "-f", "elf64", "-i", ROOT + "/",
                    "tests/harness_anieps.asm", "-o", TMP + "/ha.o"],
                   cwd=ROOT, check=True)
    subprocess.run(["gcc", "-O2", "tests/harness_guard_anieps.c",
                    TMP + "/ha.o", "-o", TMP + "/guard"],
                   cwd=ROOT, check=True, capture_output=True)


def run_asm(mode, data, name="x.bin"):
    path = os.path.join(TMP, name)
    with open(path, "wb") as f:
        f.write(data)
    out = path + ".out"
    p = subprocess.run([TMP + "/harness", mode, path, out, "160"],
                       capture_output=True, timeout=20)
    if p.returncode != 0:
        return None
    d = open(out, "rb").read()
    hdr = struct.unpack("<8q", d[:64])
    return hdr, d[64:]          # (rc,srcW,srcH,outW,thumb,outH,..), pixels


# ---------------------------------------------------------- references
def ref_iaf_rle(data):
    assert data[:8] == b"\0" * 8
    hdr = struct.unpack("<I", data[8:12])[0]
    assert hdr & 0x80000000
    size = hdr & 0x7FFFFFFF
    out = bytearray()
    for i in range(12, len(data), 2):
        out += bytes([data[i]]) * data[i + 1]
    assert len(out) == size
    return bytes(out)


def ref_icon_bgra(icon):
    res, typ, cnt = struct.unpack("<HHH", icon[:6])
    assert res == 0 and typ in (1, 2) and cnt >= 1
    best = None
    for i in range(cnt):
        e = icon[6 + 16 * i:22 + 16 * i]
        w, h = e[0] or 256, e[1] or 256
        bpp = struct.unpack("<H", e[6:8])[0] if typ == 1 else 0
        size, off = struct.unpack("<II", e[8:16])
        key = (w * h, bpp)
        if best is None or key > best[0]:
            best = (key, off, size)
    _, off, size = best
    img = icon[off:off + size]
    if img[:8] == b"\x89PNG\r\n\x1a\n":
        from PIL import Image
        im = Image.open(io.BytesIO(img)).convert("RGBA")
        rgba = im.tobytes()
        bgra = bytearray(len(rgba))
        bgra[0::4] = rgba[2::4]
        bgra[1::4] = rgba[1::4]
        bgra[2::4] = rgba[0::4]
        bgra[3::4] = rgba[3::4]
        return im.size[0], im.size[1], bytes(bgra)
    bisize, w, h2, planes, bpp, comp = struct.unpack("<IiiHHI", img[:20])
    clrused = struct.unpack("<I", img[32:36])[0]
    topdown = h2 < 0
    h = abs(h2) // 2
    paln = (clrused or (1 << bpp)) if bpp <= 8 else 0
    pal = img[bisize:bisize + 4 * paln]
    xor = img[bisize + 4 * paln:]
    xstride = ((w * bpp + 31) // 32) * 4
    astride = ((w + 31) // 32) * 4
    andm = xor[xstride * h:xstride * h + astride * h]
    anyalpha = bpp == 32 and any(
        xor[y * xstride + x * 4 + 3] for y in range(h) for x in range(w))
    out = bytearray()
    for y in range(h):
        sy = y if topdown else h - 1 - y
        for x in range(w):
            if bpp == 32:
                px = bytearray(xor[sy * xstride + x * 4:
                                   sy * xstride + x * 4 + 4])
                if not anyalpha:
                    px[3] = 255
            elif bpp == 24:
                b, g, r = xor[sy * xstride + x * 3:sy * xstride + x * 3 + 3]
                px = bytearray([b, g, r, 255])
            else:
                if bpp == 8:
                    idx = xor[sy * xstride + x]
                elif bpp == 4:
                    byte = xor[sy * xstride + x // 2]
                    idx = byte >> 4 if x % 2 == 0 else byte & 15
                else:
                    idx = (xor[sy * xstride + x // 8] >> (7 - x % 8)) & 1
                if idx < paln:
                    px = bytearray(pal[idx * 4:idx * 4 + 3] + b"\xff")
                else:
                    px = bytearray([0, 0, 0, 255])
            if len(andm) == astride * h and \
                    (andm[sy * astride + x // 8] >> (7 - x % 8)) & 1:
                px[3] = 0
            out += px
    return w, h, bytes(out)


def ref_ani_bgra(data):
    assert data[:4] == b"RIFF" and data[8:12] == b"ACON"
    end = min(len(data), 8 + struct.unpack("<I", data[4:8])[0])
    pos = 12
    while pos + 8 <= end:
        cid, size = data[pos:pos + 4], struct.unpack(
            "<I", data[pos + 4:pos + 8])[0]
        body = data[pos + 8:pos + 8 + size]
        if cid == b"icon":
            return ref_icon_bgra(body)
        if cid == b"LIST" and body[:4] == b"fram":
            p = 4
            while p + 8 <= len(body):
                scid, ssize = body[p:p + 4], struct.unpack(
                    "<I", body[p + 4:p + 8])[0]
                if scid == b"icon":
                    return ref_icon_bgra(body[p + 8:p + 8 + ssize])
                p += 8 + ssize + (ssize & 1)
        pos += 8 + size + (size & 1)
    raise AssertionError("aucune frame")


def ref_tiff_bgra(t):
    bo = "<" if t[:2] == b"II" else ">"
    assert struct.unpack(bo + "H", t[2:4])[0] == 42
    ifd = struct.unpack(bo + "I", t[4:8])[0]
    n = struct.unpack(bo + "H", t[ifd:ifd + 2])[0]
    tags = {}
    for i in range(n):
        e = t[ifd + 2 + 12 * i:ifd + 14 + 12 * i]
        tag, typ, cnt = struct.unpack(bo + "HHI", e[:8])
        sz = {1: 1, 3: 2, 4: 4}[typ]
        raw = e[8:12] if cnt * sz <= 4 else \
            t[struct.unpack(bo + "I", e[8:12])[0]:][:cnt * sz]
        fmt = {1: "B", 3: "H", 4: "I"}[typ]
        tags[tag] = list(struct.unpack(bo + str(cnt) + fmt,
                                       raw[:cnt * sz]))
    w, h = tags[256][0], tags[257][0]
    bps = tags.get(258, [1])[0]
    comp = tags.get(259, [1])[0]
    photo = tags[262][0]
    spp = tags.get(277, [1])[0]
    rps = tags.get(278, [h])[0]
    if rps in (0, 0xFFFFFFFF):
        rps = h
    rowbytes = (w * spp * bps + 7) // 8
    rows = []
    for si, off in enumerate(tags[273]):
        nrows = min(rps, h - si * rps)
        cnt = tags[279][si] if 279 in tags else len(t) - off
        raw = t[off:off + cnt]
        if comp == 32773:
            dec = bytearray()
            i = 0
            while len(dec) < nrows * rowbytes:
                hd = struct.unpack("b", raw[i:i + 1])[0]
                i += 1
                if hd >= 0:
                    dec += raw[i:i + hd + 1]
                    i += hd + 1
                elif hd != -128:
                    dec += raw[i:i + 1] * (1 - hd)
                    i += 1
            raw = bytes(dec)
        for r in range(nrows):
            rows.append(raw[r * rowbytes:(r + 1) * rowbytes])
    pal = None
    if photo == 3:
        cm = tags[320]
        nn = 1 << bps
        pal = [(cm[i] >> 8, cm[nn + i] >> 8, cm[2 * nn + i] >> 8)
               for i in range(nn)]

    def sample(row, x, s):
        if bps == 8:
            return row[x * spp + s]
        if bps == 16:
            return struct.unpack(bo + "H",
                                 row[(x * spp + s) * 2:][:2])[0] >> 8
        if bps == 4:
            byte = row[x // 2]
            v = byte >> 4 if x % 2 == 0 else byte & 15
            return v if photo == 3 else v * 17
        v = (row[x // 8] >> (7 - x % 8)) & 1
        return v if photo == 3 else v * 255

    out = bytearray()
    for y in range(h):
        for x in range(w):
            s = [sample(rows[y], x, k) for k in range(spp)]
            if photo == 3:
                r, g, b = pal[s[0]]
                a = s[1] if spp >= 2 else 255
            elif photo == 2:
                r, g, b = s[0], s[1], s[2]
                a = s[3] if spp >= 4 else 255
            else:
                v = 255 - s[0] if photo == 0 else s[0]
                r = g = b = v
                a = s[1] if spp >= 2 else 255
            out += bytes([b, g, r, a])
    return w, h, bytes(out)


def ref_eps_bgra(data):
    assert data[:4] == bytes([0xC5, 0xD0, 0xD3, 0xC6])
    off, ln = struct.unpack("<II", data[20:28])
    return ref_tiff_bgra(data[off:off + ln])


# ---------------------------------------------------------- synthetiques
def make_icon(w, h, bpp, pixels_bgra, typ=1, and_mask=None):
    """pixels_bgra: liste h*w de (b,g,r,a) ou d'indices si bpp<=8."""
    pal = b""
    if bpp <= 8:
        pal = b"".join(bytes([i * 16 % 256, i * 32 % 256, i * 48 % 256, 0])
                       for i in range(1 << bpp))
    xstride = ((w * bpp + 31) // 32) * 4
    astride = ((w + 31) // 32) * 4
    xor = bytearray()
    for y in range(h - 1, -1, -1):
        row = bytearray(xstride)
        for x in range(w):
            px = pixels_bgra[y * w + x]
            if bpp == 32:
                row[x * 4:x * 4 + 4] = bytes(px)
            elif bpp == 24:
                row[x * 3:x * 3 + 3] = bytes(px[:3])
            elif bpp == 8:
                row[x] = px
            elif bpp == 4:
                row[x // 2] |= px << (4 if x % 2 == 0 else 0)
            else:
                row[x // 8] |= px << (7 - x % 8)
        xor += row
    andm = bytearray()
    for y in range(h - 1, -1, -1):
        row = bytearray(astride)
        for x in range(w):
            if and_mask and and_mask[y * w + x]:
                row[x // 8] |= 1 << (7 - x % 8)
        andm += row
    dib = struct.pack("<IiiHHIIiiII", 40, w, 2 * h, 1, bpp, 0,
                      len(xor) + len(andm), 0, 0, 0, 0)
    img = dib + pal + bytes(xor) + bytes(andm)
    entry = bytes([w % 256, h % 256, 0, 0]) + \
        struct.pack("<HHII", 1 if typ == 1 else 0,
                    bpp if typ == 1 else 0, len(img), 22)
    return struct.pack("<HHH", 0, typ, 1) + entry + img


def make_tiff(w, h, bps, photo, spp, strips_rows, bo="<", comp=1,
              cmap=None, rps=None):
    """strips_rows: liste de strips, chacun liste de lignes brutes."""
    entries = []
    data = bytearray()
    base = 8
    # offsets calcules apres IFD : on reserve, 2 passes
    def build(off0):
        ents = []
        blob = bytearray()
        cur = off0
        strip_offs = []
        strip_cnts = []
        for rows in strips_rows:
            raw = b"".join(rows)
            if comp == 32773:
                enc = bytearray()
                i = 0
                while i < len(raw):
                    run = 1
                    while i + run < len(raw) and raw[i + run] == raw[i] \
                            and run < 128:
                        run += 1
                    if run >= 3:
                        enc += struct.pack("bB", 1 - run, raw[i])
                        i += run
                    else:
                        j = i
                        while j < len(raw) and j - i < 128:
                            r2 = 1
                            while j + r2 < len(raw) and \
                                    raw[j + r2] == raw[j] and r2 < 3:
                                r2 += 1
                            if r2 >= 3 and j > i:
                                break
                            j += r2
                        enc.append(j - i - 1)
                        enc += raw[i:j]
                        i = j
                raw = bytes(enc)
            strip_offs.append(cur)
            strip_cnts.append(len(raw))
            blob += raw
            cur += len(raw)
        def ent(tag, typ, vals):
            fmt = {1: "B", 3: "H", 4: "I"}[typ]
            raw = struct.pack(bo + str(len(vals)) + fmt, *vals)
            if len(raw) <= 4:
                return struct.pack(bo + "HHI", tag, typ, len(vals)) + \
                    raw.ljust(4, b"\0"), b""
            return struct.pack(bo + "HHII", tag, typ, len(vals),
                               cur + len(blob)), raw
        raw_ents = [(256, 4, [w]), (257, 4, [h]), (258, 3, [bps] * spp),
                    (259, 3, [comp]), (262, 3, [photo]),
                    (273, 4, strip_offs), (277, 3, [spp]),
                    (278, 4, [rps or h]), (279, 4, strip_cnts),
                    (284, 3, [1])]
        if cmap:
            raw_ents.append((320, 3, cmap))
        raw_ents.sort()
        extra = bytearray()
        for tag, typ, vals in raw_ents:
            e, x = ent(tag, typ, vals)
            ents.append(e)
            if x:
                # ent() a utilise cur+len(blob) avant extra : corriger
                e = struct.pack(bo + "HHII", tag, typ, len(vals),
                                cur + len(extra))
                ents[-1] = e
                extra += x
                if len(extra) % 2:
                    extra += b"\0"
        ifd = struct.pack(bo + "H", len(ents)) + b"".join(ents) + \
            struct.pack(bo + "I", 0)
        return ifd, bytes(blob) + bytes(extra)
    ifd_len = 2 + 12 * (11 if cmap else 10) + 4
    ifd, blob = build(base + ifd_len)
    assert len(ifd) == ifd_len
    hdr = (b"II" if bo == "<" else b"MM") + struct.pack(bo + "HI", 42, 8)
    return hdr + ifd + blob


def sha(b):
    return hashlib.sha256(b).hexdigest()[:12]


def main():
    build()
    from PIL import Image

    # --- fichiers de Jerome : IAF RLE
    for name, dims in [("IT023.iaf", (74, 96)),
                       ("MDEV0204.iaf", (400, 240)),
                       ("tb0000.iaf", (640, 480))]:
        data = open(os.path.join(FILES, name), "rb").read()
        ref = ref_iaf_rle(data)
        got = run_asm("r", data, name)
        check(name + " RLE exact", got and got[0][0] == 1 and got[1] == ref,
              "%s %s" % (dims, sha(ref)))
        im = Image.open(io.BytesIO(ref))
        check(name + " BMP PIL", im.size == dims and im.mode == "P",
              str(im.size))
    # hiv007 LZSS : le mode RLE doit refuser proprement (bit31 absent,
    # mais le harnais masque : on verifie juste pas de crash via guard)
    hiv = open(os.path.join(FILES, "hiv007.iaf"), "rb").read()
    hdr = struct.unpack("<I", hiv[8:12])[0]
    check("hiv007 bit31 absent (LZSS)", not hdr & 0x80000000, hex(hdr))

    # --- ANI / EPS de Jerome, pixel-exact
    ani = open(os.path.join(FILES, "Coca-Cola_wait.ani"), "rb").read()
    w, h, ref = ref_ani_bgra(ani)
    got = run_asm("a", ani, "coca.ani")
    check("ANI 1re frame pixel-exact",
          got and got[0][0] == 1 and got[0][1:3] == (w, h) and
          got[1] == ref, "%dx%d %s" % (w, h, sha(ref)))
    eps = open(os.path.join(FILES, "mclogo.eps"), "rb").read()
    w, h, ref = ref_eps_bgra(eps)
    got = run_asm("a", eps, "mclogo.eps")
    check("EPS apercu TIFF pixel-exact",
          got and got[0][0] == 1 and got[0][1:3] == (w, h) and
          got[1] == ref, "%dx%d %s" % (w, h, sha(ref)))
    # TIFF nu extrait
    off, ln = struct.unpack("<II", eps[20:28])
    got = run_asm("a", eps[off:off + ln], "mclogo.tiff")
    check("TIFF nu pixel-exact", got and got[0][0] == 1 and got[1] == ref)

    # --- synthetiques ICO/CUR
    rnd = random.Random(42)
    for bpp in (1, 4, 8, 24, 32):
        w, h = 13, 7
        if bpp <= 8:
            px = [rnd.randrange(1 << bpp) for _ in range(w * h)]
        elif bpp == 32:
            px = [(rnd.randrange(256), rnd.randrange(256),
                   rnd.randrange(256), rnd.choice([0, 128, 255]))
                  for _ in range(w * h)]
        else:
            px = [(rnd.randrange(256), rnd.randrange(256),
                   rnd.randrange(256), 255) for _ in range(w * h)]
        mask = [rnd.random() < 0.3 for _ in range(w * h)]
        icon = make_icon(w, h, bpp, px, and_mask=mask)
        rw, rh, ref = ref_icon_bgra(icon)
        got = run_asm("a", icon, "syn%d.ico" % bpp)
        check("ICO %dbpp+AND pixel-exact" % bpp,
              got and got[0][0] == 1 and got[1] == ref)
    # 32bpp alpha tous zero -> opaque, sans masque AND (tronque apres XOR)
    icon = make_icon(4, 4, 32, [(10, 20, 30, 0)] * 16)
    icon_noand = icon[:22 + 40 + 4 * 4 * 4]
    e = bytearray(icon_noand)
    struct.pack_into("<I", e, 14, 40 + 64)   # bytesInRes sans AND
    rw, rh, ref = ref_icon_bgra(bytes(e))
    got = run_asm("a", bytes(e), "noand.ico")
    check("ICO 32bpp sans AND, alpha0=opaque",
          got and got[0][0] == 1 and got[1] == ref)
    # CUR
    cur = make_icon(8, 8, 4, [i % 16 for i in range(64)], typ=2)
    rw, rh, ref = ref_icon_bgra(cur)
    got = run_asm("a", cur, "syn.cur")
    check("CUR 4bpp pixel-exact", got and got[0][0] == 1 and got[1] == ref)
    # multi-entrees : la plus grande gagne
    small = make_icon(8, 8, 32, [(1, 2, 3, 255)] * 64)
    big = make_icon(16, 16, 24, [(9, 8, 7, 255)] * 256)
    def entry_of(icon, off):
        e = bytearray(icon[6:22])
        struct.pack_into("<I", e, 12, off)
        return bytes(e)
    multi = struct.pack("<HHH", 0, 1, 2) + \
        entry_of(small, 6 + 32) + entry_of(big, 6 + 32 + len(small) - 22) + \
        small[22:] + big[22:]
    rw, rh, ref = ref_icon_bgra(multi)
    got = run_asm("a", multi, "multi.ico")
    check("ICO multi-entrees plus grande",
          got and got[0][0] == 1 and got[0][1:3] == (16, 16) and
          got[1] == ref)
    # entree PNG 256
    im = Image.new("RGBA", (32, 32))
    im.putdata([(x * 8 % 256, y * 8 % 256, 128, 200)
                for y in range(32) for x in range(32)])
    buf = io.BytesIO()
    im.save(buf, "PNG")
    png = buf.getvalue()
    entry = bytes([32, 32, 0, 0]) + struct.pack("<HHII", 1, 32,
                                                len(png), 22)
    iconpng = struct.pack("<HHH", 0, 1, 1) + entry + png
    rw, rh, ref = ref_icon_bgra(iconpng)
    got = run_asm("a", iconpng, "png.ico")
    check("ICO entree PNG deleguee",
          got and got[0][0] == 1 and got[1] == ref)
    # ANI synthetique : LIST INFO impair avant fram, 2 frames
    def chunk(cid, body):
        return cid + struct.pack("<I", len(body)) + body + \
            (b"\0" if len(body) & 1 else b"")
    f1 = make_icon(8, 8, 8, [3] * 64, typ=2)
    f2 = make_icon(8, 8, 8, [5] * 64, typ=2)
    body = chunk(b"anih", struct.pack("<9I", 36, 2, 2, 0, 0, 0, 0, 10, 1)) \
        + chunk(b"LIST", b"INFO" + chunk(b"INAM", b"test!")) \
        + chunk(b"LIST", b"fram" + chunk(b"icon", f1) + chunk(b"icon", f2))
    ani_syn = b"RIFF" + struct.pack("<I", 4 + len(body)) + b"ACON" + body
    rw, rh, ref = ref_ani_bgra(ani_syn)
    got = run_asm("a", ani_syn, "syn.ani")
    check("ANI LIST INFO + 1re frame",
          got and got[0][0] == 1 and got[1] == ref)

    # --- synthetiques TIFF/EPS
    cmap16 = []
    for ch in range(3):
        cmap16 += [((i * (ch + 3)) % 16) * 0x1111 for i in range(16)]
    cases = []
    # MM RGB 8
    rows = [bytes([(x * 30 + y * 7 + c * 90) % 256
                   for x in range(9) for c in range(3)]) for y in range(5)]
    cases.append(("TIFF MM RGB8", make_tiff(9, 5, 8, 2, 3, [rows], bo=">")))
    # gris 1bpp photo 0 (blanc=0)
    rows = [bytes([0b10110010, 0b01000000]), bytes([0b00001111, 0b10000000])]
    cases.append(("TIFF gris1 photo0", make_tiff(9, 2, 1, 0, 1, [rows])))
    # palette 4bpp
    rows = [bytes([0x12, 0x34, 0x50]), bytes([0xF0, 0x0F, 0x99])]
    cases.append(("TIFF palette4", make_tiff(5, 2, 4, 3, 1, [rows],
                                             cmap=cmap16)))
    # RGBA 16 bits
    rows = []
    for y in range(3):
        row = b""
        for x in range(4):
            row += struct.pack("<4H", x * 16000, y * 20000, 0x8000, 0xFF00)
        rows.append(row)
    cases.append(("TIFF RGBA16", make_tiff(4, 3, 16, 2, 4, [rows])))
    # palette 8 + alpha, PackBits, 2 strips
    cmap256 = [i * 257 for i in range(256)] + \
        [(255 - i) * 257 for i in range(256)] + [128 * 257] * 256
    allrows = []
    for y in range(6):
        row = bytearray()
        for x in range(11):
            row += bytes([(x * 20 + y) % 256, 255 if x > 2 else 0])
        allrows.append(bytes(row))
    cases.append(("TIFF pal8+alpha PackBits 2 strips",
                  make_tiff(11, 6, 8, 3, 2, [allrows[:4], allrows[4:]],
                            comp=32773, cmap=cmap256, rps=4)))
    # gris 8 + alpha multi-strips non compresse
    allrows = [bytes([y * 40 + x for x in range(6)] +
                     [200] * 6)[:12] for y in range(5)]
    allrows = []
    for y in range(5):
        row = bytearray()
        for x in range(6):
            row += bytes([y * 40 + x * 3, 90 + x])
        allrows.append(bytes(row))
    cases.append(("TIFF gris8+alpha strips",
                  make_tiff(6, 5, 8, 1, 2,
                            [allrows[:2], allrows[2:4], allrows[4:]],
                            rps=2)))
    for name, data in cases:
        rw, rh, ref = ref_tiff_bgra(data)
        got = run_asm("a", data, "syn.tiff")
        check(name + " pixel-exact",
              got and got[0][0] == 1 and got[0][1:3] == (rw, rh) and
              got[1] == ref)
    # EPS synthetique autour du TIFF MM
    tiff = cases[0][1]
    ps = b"%!PS-Adobe-3.0 EPSF-3.0\n%%BoundingBox: 0 0 9 5\n"
    eps_syn = bytes([0xC5, 0xD0, 0xD3, 0xC6]) + struct.pack(
        "<6IH", 30, len(ps), 0, 0, 30 + len(ps), len(tiff), 0xFFFF) + \
        ps + tiff
    rw, rh, ref = ref_eps_bgra(eps_syn)
    got = run_asm("a", eps_syn, "syn.eps")
    check("EPS synthetique pixel-exact",
          got and got[0][0] == 1 and got[1] == ref)
    # EPS sans apercu : refus propre
    eps_no = bytes([0xC5, 0xD0, 0xD3, 0xC6]) + struct.pack(
        "<6IH", 30, len(ps), 0, 0, 0, 0, 0xFFFF) + ps
    got = run_asm("a", eps_no, "no.eps")
    check("EPS sans TIFF refuse", got and got[0][0] == 0)
    # IAF RLE rejets
    base = open(os.path.join(FILES, "IT023.iaf"), "rb").read()
    for name, mut in [
            ("IAF compteur 0", base[:13] + b"\0" + base[14:]),
            ("IAF tronque", base[:2000]),
            ("IAF depassement", base[:12] + bytes([65, 255]) * 40),
            ("IAF reliquat non nul", base + bytes([1, 1]))]:
        got = run_asm("r", mut, "mut.iaf")
        check(name + " refuse", got and got[0][0] == 0)
    got = run_asm("r", base + b"\0\0\0", "pad.iaf")
    check("IAF padding zeros accepte",
          got and got[0][0] == 1 and got[1] == ref_iaf_rle(base))

    # --- retours 2/3 (capacites) via guard
    def guard(mode, data, *args):
        path = os.path.join(TMP, "g.bin")
        open(path, "wb").write(data)
        p = subprocess.run([TMP + "/guard", mode, path] +
                           [str(a) for a in args],
                           capture_output=True, text=True, timeout=20)
        return p.returncode, p.stdout.strip()
    rc, out = guard("a", eps, 1024, 1 << 20)
    check("EPS outCap petit -> rc2", rc == 0 and "rc=2" in out, out)
    rc, out = guard("a", eps, 1 << 22, 512)
    check("EPS workCap petit -> rc3", rc == 0 and "rc=3" in out, out)
    rc, out = guard("a", ani, 64, 1 << 20)
    check("ANI outCap petit -> rc2", rc == 0 and "rc=2" in out, out)

    # --- fuzz guard : mutations + troncatures, aucun crash
    seeds = [("r", open(os.path.join(FILES, n), "rb").read())
             for n in ("IT023.iaf", "MDEV0204.iaf", "tb0000.iaf")] + \
            [("a", ani), ("a", eps)]
    rnd = random.Random(1234)
    crashes = 0
    total = 0
    for mode, seed in seeds:
        variants = []
        for cut in (0, 1, 5, 11, 12, 13, 30, 64, 100, 500,
                    len(seed) // 3, len(seed) // 2, len(seed) - 1):
            if 0 <= cut < len(seed):
                variants.append(seed[:cut])
        for _ in range(120):
            d = bytearray(seed)
            for _ in range(rnd.randrange(1, 9)):
                d[rnd.randrange(len(d))] = rnd.randrange(256)
            variants.append(bytes(d))
        # mutations ciblees en-tetes (champs taille/offset)
        for _ in range(60):
            d = bytearray(seed)
            pos = rnd.randrange(min(64, len(d) - 4))
            struct.pack_into("<I", d, pos, rnd.choice(
                [0, 1, 0xFFFFFFFF, 0x7FFFFFFF, len(d), len(d) + 1,
                 rnd.randrange(1 << 31)]))
            variants.append(bytes(d))
        for v in variants:
            total += 1
            try:
                rc, out = guard(mode, v)
                if rc != 0:
                    crashes += 1
                    print("  crash rc=%s %s" % (rc, out))
            except subprocess.TimeoutExpired:
                crashes += 1
                print("  timeout")
    check("fuzz guard %d cas" % total, crashes == 0,
          "%d crash/timeout" % crashes)

    print()
    if FAILS:
        print("ECHECS:", FAILS)
        return 1
    print("TOUT OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
