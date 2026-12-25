#!/usr/bin/env python3
"""Preuves retro_atari_c64.inc : DEGAS PI1/2/3 + PC1/2/3, NEOchrome,
Spectrum 512 SPC/SPS/SPU, C64 Koala/Doodle/Art Studio (+Advanced),
FLI/FLC premiere frame (COLOR64/256, BLACK, BRUN, COPY, LC, SS2),
MacPaint (nu, MacBinary 128, prefixe 512), GEM IMG (1..8 plans,
XIMG, defaut documente, 16/24 packes, replication verticale,
copie dessus, litteral 256).

Echantillons vrais generes ici depuis des pixels/indices connus,
reference Python independante ecrite depuis les specifications
(encodeurs + rendu attendu), pixel-exact exige (MAE/max imprimes
en cas d'ecart). Harnais ELF reel (tests/retro_atari_c64/harness.asm)
+ harnais guard C (tests/retro_atari_c64/guard.c, pages PROT_NONE,
sentinelles registres) : retours 2/3/4, budget 33, fuzz mutations
et troncatures avec timeout, aucun crash accepte.

Usage : python3 tests/test_retro_atari_c64.py
"""
import os
import random
import struct
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TMP = "/tmp/retro-atari-c64-test"
FAILS = []
NASM = os.environ.get("NASM", "nasm")
RNG = random.Random(20261225)

# modes harnais
M_DISPATCH, M_EXT = 0, 1
M_PI1, M_PI2, M_PI3, M_PC1, M_PC2, M_PC3 = 2, 3, 4, 5, 6, 7
M_NEO, M_SPC, M_SPS, M_SPU = 8, 9, 10, 11
M_KOALA, M_DOODLE, M_ART, M_FLI, M_MAC, M_GEM, M_DEGAS = 12, 13, 14, 15, 16, 17, 18


def check(name, cond, detail=""):
    print(("OK   " if cond else "ECHEC") + " " + name +
          (" " + detail if detail else ""))
    if not cond:
        FAILS.append(name)


def build():
    os.makedirs(TMP, exist_ok=True)
    subprocess.run([NASM, "-f", "elf64", "-i", ROOT + "/",
                    "tests/retro_atari_c64/harness.asm", "-o", TMP + "/hr.o"],
                   cwd=ROOT, check=True)
    subprocess.run(["ld", TMP + "/hr.o", "-o", TMP + "/harness"], check=True)
    subprocess.run([NASM, "-f", "elf64", "-DGUARD_LIB", "-i", ROOT + "/",
                    "tests/retro_atari_c64/harness.asm", "-o", TMP + "/hrlib.o"],
                   cwd=ROOT, check=True)
    subprocess.run(["gcc", "tests/retro_atari_c64/guard.c", TMP + "/hrlib.o",
                    "-o", TMP + "/guard"], cwd=ROOT, check=True,
                   stderr=subprocess.DEVNULL)


def run(mode, data, ext=None):
    """Retourne (rc, srcW, srcH, outW, outH, detail, fmt, work, pixels)."""
    inp = TMP + "/in.bin"
    outp = TMP + "/out.bin"
    with open(inp, "wb") as f:
        f.write(data)
    cmd = [TMP + "/harness", str(mode), inp, outp, "160"]
    if ext is not None:
        cmd.append(ext)
    subprocess.run(cmd, check=True, timeout=20)
    raw = open(outp, "rb").read()
    hdr = struct.unpack("<10q", raw[:80])
    return hdr[0], hdr[1], hdr[2], hdr[3], hdr[4], hdr[5], hdr[6], hdr[7], raw[80:]


def guard(mode, data, outcap=None, workcap=None, budget=None, ext=None):
    inp = TMP + "/in.bin"
    with open(inp, "wb") as f:
        f.write(data)
    cmd = [TMP + "/guard", str(mode), inp,
           str(outcap if outcap is not None else 16 << 20),
           str(workcap if workcap is not None else 16 << 20),
           str(budget if budget is not None else 0)]
    if ext is not None:
        cmd.append(ext)
    p = subprocess.run(cmd, capture_output=True, text=True, timeout=20)
    return p.returncode, p.stdout.strip()


def expect(name, mode, data, w, h, ctx, pixels, ext=None):
    rc, sw, sh, ow, oh, detail, fmt, work, got = run(mode, data, ext)
    ok = (rc == 1 and (sw, sh, ow, oh) == (w, h, w, h)
          and detail == 74 | (ctx << 8) and got == pixels)
    detail_s = "rc=%d %dx%d detail=%d" % (rc, ow, oh, detail)
    if rc == 1 and got != pixels and len(got) == len(pixels):
        diffs = [abs(a - b) for a, b in zip(got, pixels)]
        detail_s += " MAE=%.4f max=%d" % (sum(diffs) / len(diffs), max(diffs))
    check(name, ok, detail_s)
    return work


def bgra(rgb_list):
    out = bytearray()
    for r, g, b in rgb_list:
        out += bytes((b, g, r, 255))
    return bytes(out)


# ------------------------------------------------------------ Atari ST
def st_word_rgb(word, ste=False, enhanced=False):
    if enhanced:
        r = ((word >> 8) & 7) << 2 | ((word >> 11) & 1) << 1 | (word >> 15) & 1
        g = ((word >> 4) & 7) << 2 | ((word >> 7) & 1) << 1 | (word >> 14) & 1
        b = (word & 7) << 2 | ((word >> 3) & 1) << 1 | (word >> 13) & 1
        return tuple((v * 255 + 15) // 31 for v in (r, g, b))
    if ste:
        r = ((word >> 8) & 7) << 1 | (word >> 11) & 1
        g = ((word >> 4) & 7) << 1 | (word >> 7) & 1
        b = (word & 7) << 1 | (word >> 3) & 1
        return (r * 17, g * 17, b * 17)
    return tuple((((word >> s) & 7) * 255 + 3) // 7 for s in (8, 4, 0))


def st_palette(n=16, ste=False):
    pal = []
    for i in range(n):
        r, g, b = (i * 3 + 1) % 8, (i * 5 + 2) % 8, (i * 7 + 3) % 8
        w = (r << 8) | (g << 4) | b
        if ste:
            w |= ((i & 1) << 11) | (((i >> 1) & 1) << 7) | (((i >> 2) & 1) << 3)
        pal.append(w)
    return pal


ST_MODES = {0: (320, 200, 4), 1: (640, 200, 2), 2: (640, 400, 1)}


def st_indices(res):
    w, h, planes = ST_MODES[res]
    return [[(x // 16 + y * 3 + (x % 16) // 4 + ((x ^ y) & 1)) % (1 << planes)
             for x in range(w)] for y in range(h)]


def st_screen_interleaved(idx, planes):
    out = bytearray()
    for row in idx:
        for gx in range(0, len(row), 16):
            for p in range(planes):
                word = 0
                for bit in range(16):
                    if (row[gx + bit] >> p) & 1:
                        word |= 1 << (15 - bit)
                out += struct.pack(">H", word)
    return bytes(out)


def st_screen_plane_scanline(idx, planes):
    """Ordre PC deplie : ligne par ligne, plan par plan."""
    out = bytearray()
    for row in idx:
        for p in range(planes):
            for gx in range(0, len(row), 16):
                word = 0
                for bit in range(16):
                    if (row[gx + bit] >> p) & 1:
                        word |= 1 << (15 - bit)
                out += struct.pack(">H", word)
    return bytes(out)


def packbits(data):
    """PackBits simple, paquets bornes a 40 o de sortie si chunk40."""
    out = bytearray()
    i = 0
    while i < len(data):
        # course ?
        j = i + 1
        while j < len(data) and data[j] == data[i] and j - i < 128:
            j += 1
        if j - i >= 3:
            out.append(257 - (j - i))
            out.append(data[i])
            i = j
        else:
            start = i
            i += 1
            while i < len(data) and i - start < 128:
                k = i + 1
                while k < len(data) and data[k] == data[i] and k - i < 3:
                    k += 1
                if k - i >= 3:
                    break
                i += 1
            out.append(i - start - 1)
            out += data[start:i]
    return bytes(out)


def packbits40(data):
    out = bytearray()
    for off in range(0, len(data), 40):
        out += packbits(data[off:off + 40])
    return bytes(out)


def st_expected(idx, pal, ste=False):
    rgbs = [st_word_rgb(w, ste) for w in pal]
    return bgra([rgbs[v] for row in idx for v in row])


def test_degas_neo():
    for res in (0, 1):
        w, h, planes = ST_MODES[res]
        idx = st_indices(res)
        pal = st_palette()
        screen = st_screen_interleaved(idx, planes)
        assert len(screen) == 32000
        data = struct.pack(">H", res) + b"".join(
            struct.pack(">H", p) for p in pal) + screen
        exp = st_expected(idx, pal)
        expect("PI%d brut entree" % (res + 1), M_PI1 + res, data, w, h,
               res + 1, exp)
        expect("PI%d dispatch taille" % (res + 1), M_DISPATCH, data, w, h,
               res + 1, exp)
        expect("PI%d ext" % (res + 1), M_EXT, data, w, h, res + 1, exp,
               ext=".PI%d" % (res + 1))
        # trailer Elite 32 o tolere
        expect("PI%d trailer Elite" % (res + 1), M_DEGAS, data + bytes(32),
               w, h, res + 1, exp)
        # compresse PC
        comp = packbits40(st_screen_plane_scanline(idx, planes))
        pc = struct.pack(">H", 0x8000 | res) + b"".join(
            struct.pack(">H", p) for p in pal) + comp + bytes(32)
        work = expect("PC%d PackBits" % (res + 1), M_PC1 + res, pc, w, h,
                      res + 4, exp)
        check("PC%d workNeeded 32000" % (res + 1), work == 32000, str(work))
        expect("PC%d dispatch" % (res + 1), M_DISPATCH, pc, w, h, res + 4, exp)
    # PI3/PC3 monochrome, polarite bit0 du mot palette 0
    idx = st_indices(2)
    for pal0, inv in ((1, False), (0, True), (0x0777, False)):
        pal = [pal0] + [0x0700] * 15
        screen = st_screen_interleaved(idx, 1)
        data = struct.pack(">H", 2) + b"".join(
            struct.pack(">H", p) for p in pal) + screen
        exp = bgra([((0, 0, 0) if (v == 1) != inv else (255, 255, 255))
                    for row in idx for v in row])
        expect("PI3 polarite pal0=%04x" % pal0, M_PI3, data, 640, 400, 3, exp)
    pal = [1] + [0] * 15
    comp = packbits40(st_screen_plane_scanline(idx, 1))
    pc = struct.pack(">H", 0x8002) + b"".join(
        struct.pack(">H", p) for p in pal) + comp
    exp = bgra([((0, 0, 0) if v else (255, 255, 255))
                for row in idx for v in row])
    expect("PC3 PackBits", M_PC3, pc, 640, 400, 6, exp)
    # palette STe
    idx = st_indices(0)
    pal = st_palette(ste=True)
    data = struct.pack(">H", 0) + b"".join(
        struct.pack(">H", p) for p in pal) + st_screen_interleaved(idx, 4)
    expect("PI1 palette STe", M_PI1, data, 320, 200, 1,
           st_expected(idx, pal, ste=True))
    # NEOchrome basse et moyenne resolution
    for res in (0, 1):
        w, h, planes = ST_MODES[res]
        idx = st_indices(res)
        pal = st_palette()
        hdr = struct.pack(">HH", 0, res) + b"".join(
            struct.pack(">H", p) for p in pal)
        hdr += b"IMAGE   NEO " + bytes(128 - len(hdr) - 12)
        assert len(hdr) == 128
        data = hdr + st_screen_interleaved(idx, planes)
        expect("NEO res%d" % res, M_NEO, data, w, h, 7, st_expected(idx, pal))
        expect("NEO res%d dispatch" % res, M_DISPATCH, data, w, h, 7,
               st_expected(idx, pal))
    # incoherences
    rc, *_ = run(M_PI1, struct.pack(">H", 1) + bytes(32032))
    check("PI1 refuse resolution 1", rc == 0, "rc=%d" % rc)
    rc, *_ = run(M_PC1, struct.pack(">H", 0) + bytes(32032))
    check("PC1 refuse brut", rc == 0, "rc=%d" % rc)


# ------------------------------------------------------------ Spectrum 512
def spectrum_picture():
    idx = [[(x // 20 + y // 7 + ((x + y) % 5 == 0)) % 16
            for x in range(320)] for y in range(199)]
    # palettes[y][entree 0..47] mots ST ; 0 et 15 de chaque banque
    # noirs pour SPS (SPC/SPU les portent aussi, sans perte)
    pal = []
    for y in range(199):
        row = []
        for e in range(48):
            if e % 16 in (0, 15):
                row.append(0)
            else:
                row.append((((y + e) % 8) << 8) | (((y * 3 + e) % 8) << 4)
                           | ((y + e * 5) % 8))
        pal.append(row)
    return idx, pal


def spectrum_expected(idx, pal, enhanced=False):
    out = []
    for y in range(199):
        for x in range(320):
            c = idx[y][x]
            t = 10 * c + 1 if c % 2 == 0 else 10 * c - 5
            bank = 0 if x < t else (16 if x < t + 160 else 32)
            out.append(st_word_rgb(pal[y][c + bank], enhanced=enhanced))
    return bgra(out)


def spectrum_plane_bytes(idx):
    """Plan par plan : 4 plans x 199 lignes x 40 o."""
    out = bytearray()
    for p in range(4):
        for row in idx:
            for gx in range(0, 320, 16):
                word = 0
                for bit in range(16):
                    if (row[gx + bit] >> p) & 1:
                        word |= 1 << (15 - bit)
                out += struct.pack(">H", word)
    return bytes(out)


def spectrum_stripe_bytes(idx):
    """Bandes SPS : par plan, par colonne, octets hauts puis bas."""
    plane = spectrum_plane_bytes(idx)
    out = bytearray()
    for p in range(4):
        for gx in range(20):
            for half in (0, 1):
                for y in range(199):
                    out.append(plane[p * 7960 + y * 40 + gx * 2 + half])
    return bytes(out)


def rle_spc(data):
    out = bytearray()
    i = 0
    while i < len(data):
        j = i + 1
        while j < len(data) and data[j] == data[i] and j - i < 130:
            j += 1
        if j - i >= 3:
            out.append(258 - (j - i))
            out.append(data[i])
            i = j
        else:
            start = i
            i += 1
            while i < len(data) and i - start < 128:
                k = i + 1
                while k < len(data) and data[k] == data[i] and k - i < 3:
                    k += 1
                if k - i >= 3:
                    break
                i += 1
            out.append(i - start - 1)
            out += data[start:i]
    return bytes(out)


def rle_sps(data):
    out = bytearray()
    i = 0
    while i < len(data):
        j = i + 1
        while j < len(data) and data[j] == data[i] and j - i < 130:
            j += 1
        if j - i >= 3:
            out.append(j - i - 3)
            out.append(data[i])
            i = j
        else:
            start = i
            i += 1
            while i < len(data) and i - start < 128:
                k = i + 1
                while k < len(data) and data[k] == data[i] and k - i < 3:
                    k += 1
                if k - i >= 3:
                    break
                i += 1
            out.append(i - start + 127)
            out += data[start:i]
    return bytes(out)


class BitWriter:
    def __init__(self):
        self.bits = []

    def put(self, value, n):
        for s in range(n - 1, -1, -1):
            self.bits.append((value >> s) & 1)

    def bytes(self):
        bits = self.bits + [0] * (-len(self.bits) % 8)
        out = bytearray()
        for i in range(0, len(bits), 8):
            byte = 0
            for b in bits[i:i + 8]:
                byte = (byte << 1) | b
            out.append(byte)
        return bytes(out)


def test_spectrum():
    idx, pal = spectrum_picture()
    exp = spectrum_expected(idx, pal)
    # SPU
    screen = st_screen_interleaved(idx, 4)
    assert len(screen) == 31840
    pals = b"".join(struct.pack(">H", w) for row in pal for w in row)
    spu = bytes(160) + screen + pals
    assert len(spu) == 51104
    expect("SPU", M_SPU, spu, 320, 199, 10, exp)
    expect("SPU dispatch taille", M_DISPATCH, spu, 320, 199, 10, exp)
    # SPU Enhanced 5BIT : canaux 5 bits encodes dans les mots
    pal5 = []
    for y in range(199):
        row = []
        for e in range(48):
            r, g, b = (y + e) % 32, (y * 3 + e) % 32, (y + e * 5) % 32
            w = ((r >> 2) << 8) | ((r >> 1 & 1) << 11) | ((r & 1) << 15)
            w |= ((g >> 2) << 4) | ((g >> 1 & 1) << 7) | ((g & 1) << 14)
            w |= (b >> 2) | ((b >> 1 & 1) << 3) | ((b & 1) << 13)
            row.append(w)
        pal5.append(row)
    spu5 = b"5BIT" + bytes(156) + screen + b"".join(
        struct.pack(">H", w) for row in pal5 for w in row)
    expect("SPU Enhanced 5BIT", M_SPU, spu5, 320, 199, 10,
           spectrum_expected(idx, pal5, enhanced=True))
    # SPC
    pix = rle_spc(spectrum_plane_bytes(idx))
    palstream = bytearray()
    for y in range(199):
        for bank in range(3):
            entries = pal[y][bank * 16:(bank + 1) * 16]
            mask = 0
            for e, w in enumerate(entries):
                if w:
                    mask |= 1 << e
            palstream += struct.pack(">H", mask)
            for e, w in enumerate(entries):
                if mask >> e & 1:
                    palstream += struct.pack(">H", w)
    spc = b"SP\0\0" + struct.pack(">II", len(pix), len(palstream)) + pix + bytes(palstream)
    work = expect("SPC", M_SPC, spc, 320, 199, 8, exp)
    check("SPC workNeeded 50944", work == 50944, str(work))
    expect("SPC dispatch validation", M_DISPATCH, spc, 320, 199, 8, exp)
    expect("SPC ext", M_EXT, spc, 320, 199, 8, exp, ext="spc")
    # SPS, deux ordres de pixels
    bw = BitWriter()
    for y in range(199):
        for bank in range(3):
            entries = pal[y][bank * 16 + 1:bank * 16 + 15]
            for w in entries:
                bw.put(1 if w else 0, 1)
            for w in entries:
                if w:
                    bw.put(((w >> 8) & 7) << 6 | ((w >> 4) & 7) << 3 | (w & 7), 9)
    palbits = bw.bytes()
    for order, pixbytes in ((1, spectrum_plane_bytes(idx)),
                            (0, spectrum_stripe_bytes(idx))):
        pix = rle_sps(pixbytes)
        stream = palbits + bytes((order,))  # dernier octet : bit d'ordre
        sps = b"SP\0\0" + struct.pack(">II", len(pix), len(stream)) + pix + stream
        expect("SPS ordre %d" % order, M_SPS, sps, 320, 199, 9, exp)
        expect("SPS ordre %d dispatch" % order, M_DISPATCH, sps, 320, 199, 9, exp)
        expect("SPS ordre %d ext" % order, M_EXT, sps, 320, 199, 9, exp, ext="sps")


# ------------------------------------------------------------ C64
C64_RGB = [(0, 0, 0), (255, 255, 255), (104, 55, 43), (112, 164, 178),
           (111, 61, 134), (88, 141, 67), (53, 40, 121), (184, 199, 111),
           (111, 79, 37), (67, 57, 0), (154, 103, 89), (68, 68, 68),
           (108, 108, 108), (154, 210, 132), (108, 94, 181), (149, 149, 149)]


def c64_parts():
    bitmap = bytes(((i * 37 + (i >> 3) * 11) & 0xFF) for i in range(8000))
    screen = bytes((((i * 7) % 16) << 4 | ((i * 11 + 3) % 16))
                   for i in range(1000))
    color = bytes(((i * 5 + 1) % 16) for i in range(1000))
    return bitmap, screen, color


def c64_expected(bitmap, screen, color, bg, multi):
    out = []
    for cy in range(25):
        for r in range(8):
            for cx in range(40):
                cell = cy * 40 + cx
                byte = bitmap[cell * 8 + r]
                scr = screen[cell]
                if multi:
                    cols = [bg, scr >> 4, scr & 15, color[cell] & 15]
                    for k in range(4):
                        c = C64_RGB[cols[(byte >> (6 - 2 * k)) & 3]]
                        out += [c, c]
                else:
                    for k in range(8):
                        c = scr >> 4 if (byte >> (7 - k)) & 1 else scr & 15
                        out.append(C64_RGB[c])
    return bgra(out)


def test_c64():
    bitmap, screen, color = c64_parts()
    bg = 6
    koala = struct.pack("<H", 0x6000) + bitmap + screen + color + bytes((bg,))
    assert len(koala) == 10003
    exp = c64_expected(bitmap, screen, color, bg, True)
    expect("Koala koa", M_KOALA, koala, 320, 200, 11, exp)
    expect("Koala dispatch", M_DISPATCH, koala, 320, 200, 11, exp)
    expect("Koala ext kla", M_EXT, koala, 320, 200, 11, exp, ext="kla")
    expect("Koala sans charge 10001", M_KOALA, koala[2:], 320, 200, 11, exp)
    doodle = (struct.pack("<H", 0x5C00) + screen + bytes(24)
              + bitmap + bytes(192))
    assert len(doodle) == 9218
    exp_h = c64_expected(bitmap, screen, color, bg, False)
    expect("Doodle dd", M_DOODLE, doodle, 320, 200, 12, exp_h)
    expect("Doodle dispatch", M_DISPATCH, doodle, 320, 200, 12, exp_h)
    expect("Doodle ext ddl", M_EXT, doodle, 320, 200, 12, exp_h, ext="ddl")
    expect("Doodle 9026", M_DOODLE, doodle[:9026], 320, 200, 12, exp_h)
    art = struct.pack("<H", 0x2000) + bitmap + screen + bytes((14,)) + bytes(6)
    assert len(art) == 9009
    expect("Art Studio aas", M_ART, art, 320, 200, 13, exp_h)
    expect("Art Studio dispatch", M_DISPATCH, art, 320, 200, 13, exp_h)
    expect("Art Studio ext aas", M_EXT, art, 320, 200, 13, exp_h, ext="aas")
    adv = bytearray(10018)
    adv[0:2] = struct.pack("<H", 0x2000)
    adv[2:8002] = bitmap
    adv[8002:9002] = screen
    adv[9003] = bg
    adv[9018:10018] = color
    expect("Advanced Art Studio", M_ART, bytes(adv), 320, 200, 14, exp)
    expect("Advanced dispatch", M_DISPATCH, bytes(adv), 320, 200, 14, exp)
    expect("Advanced ext aas", M_EXT, bytes(adv), 320, 200, 14, exp, ext="aas")
    expect("Advanced ext ocp", M_EXT, bytes(adv), 320, 200, 14, exp, ext="ocp")


# ------------------------------------------------------------ FLI/FLC
def fli_file(w, h, subchunks, magic=0xAF11, prefix=False):
    frame_body = b"".join(struct.pack("<IH", len(d) + 6, t) + d
                          for t, d in subchunks)
    frame = (struct.pack("<IHH", len(frame_body) + 16, 0xF1FA,
                         len(subchunks)) + bytes(8) + frame_body)
    hdr = bytearray(128)
    struct.pack_into("<IHHHHH", hdr, 0, 128 + len(frame), magic, 1, w, h, 8)
    out = bytes(hdr)
    if prefix:
        out += struct.pack("<IH", 14, 0xF100) + bytes(8)
    return out + frame


def fli_palette(n=256):
    return [((i * 37) % 256, (i * 91 + 5) % 256, (i * 53 + 9) % 256)
            for i in range(n)]


def fli_color_chunk(pal, six_bit):
    if six_bit:
        data = b"".join(bytes((r >> 2, g >> 2, b >> 2)) for r, g, b in pal)
    else:
        data = b"".join(bytes((r, g, b)) for r, g, b in pal)
    return struct.pack("<HBB", 1, 0, 0) + data  # count 0 = 256


def fli_expected(canvas, pal):
    return bgra([pal[v] for v in canvas])


def test_fli():
    w, h = 64, 40
    canvas = bytes(((x * 3 + y * 7 + ((x ^ y) & 3)) % 256)
                   for y in range(h) for x in range(w))
    pal = fli_palette()
    # COLOR256 + COPY (+ sous-chunk inconnu PSTAMP saute, PREFIX)
    data = fli_file(w, h, [(18, bytes(10)), (4, fli_color_chunk(pal, False)),
                           (16, canvas)], magic=0xAF12, prefix=True)
    work = expect("FLC COLOR256+COPY", M_FLI, data, w, h, 16,
                  fli_expected(canvas, pal))
    check("FLC workNeeded W*H", work == w * h, str(work))
    expect("FLC dispatch", M_DISPATCH, data, w, h, 16,
           fli_expected(canvas, pal))
    # COLOR64 (6 bits) + BRUN
    pal6 = [tuple(((c >> 2) << 2) | ((c >> 2) >> 4) for c in rgb)
            for rgb in pal]
    brun = bytearray()
    for y in range(h):
        row = canvas[y * w:(y + 1) * w]
        packets = bytearray()
        # paquet repete (10), litteral (20), repete/litteral du reste
        packets += bytes((10, row[0]))
        # reconstruire un canevas coherent avec les paquets choisis :
        brun += b"\x03" + packets
        brun += bytes((256 - 20,)) + row[10:30]
        brun += bytes((34, row[30]))
    canvas_b = bytearray()
    for y in range(h):
        row = canvas[y * w:(y + 1) * w]
        canvas_b += bytes((row[0],)) * 10 + row[10:30] + bytes((row[30],)) * 34
    data = fli_file(w, h, [(11, fli_color_chunk(pal, True)), (15, bytes(brun))])
    expect("FLI COLOR64+BRUN", M_FLI, data, w, h, 15,
           fli_expected(bytes(canvas_b), pal6))
    expect("FLI ext fli", M_EXT, data, w, h, 15,
           fli_expected(bytes(canvas_b), pal6), ext="fli")
    # BLACK seul apres palette
    data = fli_file(w, h, [(4, fli_color_chunk(pal, False)), (13, b"")],
                    magic=0xAF12)
    expect("FLC BLACK", M_FLI, data, w, h, 16,
           fli_expected(bytes(w * h), pal))
    # LC delta depuis canevas zero : lignes 5..9 modifiees
    lc = struct.pack("<HH", 5, 5)
    canvas_l = bytearray(w * h)
    for y in range(5, 10):
        row = canvas[y * w:(y + 1) * w]
        # paquets : skip 4 + litteral 20 ; skip 10 + repete 12 ; skip seul
        lc += bytes((3, 4, 20)) + row[4:24]
        lc += bytes((10, 256 - 12, row[34]))
        lc += bytes((18, 0))
        canvas_l[y * w + 4:y * w + 24] = row[4:24]
        canvas_l[y * w + 34:y * w + 46] = bytes((row[34],)) * 12
    data = fli_file(w, h, [(4, fli_color_chunk(pal, False)), (12, lc)])
    expect("FLI LC", M_FLI, data, w, h, 15,
           fli_expected(bytes(canvas_l), pal))
    # SS2, largeur impaire, saut de lignes, dernier pixel, mots
    w2, h2 = 63, 30
    canvas2 = bytearray(w2 * h2)
    ss2 = struct.pack("<H", 3)  # 3 lignes changees
    # ligne 0 : copie 10 mots a x=2, repete 5 mots a x=30
    words = bytes((i * 9 + 1) % 256 for i in range(20))
    ss2 += struct.pack("<H", 2)
    ss2 += bytes((2, 10)) + words
    ss2 += bytes((8, 256 - 5)) + struct.pack("<H", 0xBEEF % 65536)
    canvas2[2:22] = words
    for k in range(5):
        canvas2[30 + 2 * k:32 + 2 * k] = struct.pack("<H", 0xBEEF)
    # saut 4 lignes puis ligne 5 avec dernier pixel + 1 paquet
    ss2 += struct.pack("<h", -4)
    ss2 += struct.pack("<H", 0x8000 | 0x5A)
    ss2 += struct.pack("<H", 1)
    ss2 += bytes((0, 4)) + bytes((11, 22, 33, 44, 55, 66, 77, 88))
    canvas2[5 * w2 + w2 - 1] = 0x5A
    canvas2[5 * w2:5 * w2 + 8] = bytes((11, 22, 33, 44, 55, 66, 77, 88))
    # ligne 6 : paquet saut seul puis copie 2 mots
    ss2 += struct.pack("<H", 2)
    ss2 += bytes((20, 0))
    ss2 += bytes((0, 2)) + bytes((201, 202, 203, 204))
    canvas2[6 * w2 + 20:6 * w2 + 24] = bytes((201, 202, 203, 204))
    data = fli_file(w2, h2, [(4, fli_color_chunk(pal, False)), (7, ss2)],
                    magic=0xAF12)
    expect("FLC SS2 impair/saut/dernier pixel", M_FLI, data, w2, h2, 16,
           fli_expected(bytes(canvas2), pal))
    expect("FLC SS2 ext flc", M_EXT, data, w2, h2, 16,
           fli_expected(bytes(canvas2), pal), ext="flc")
    # profondeur refusee
    bad = bytearray(fli_file(w, h, [(13, b"")]))
    struct.pack_into("<H", bad, 12, 16)
    rc, *_ = run(M_FLI, bytes(bad))
    check("FLI profondeur 16 refusee", rc == 0, "rc=%d" % rc)


# ------------------------------------------------------------ MacPaint
def mac_rows():
    rows = []
    for y in range(720):
        row = bytearray(72)
        for x in range(72):
            row[x] = (x * 13 + y * 7) & 0xFF if (x + y) % 9 else 0xFF
        if y % 50 == 0:
            row = bytearray((0xAA,)) * 72
        rows.append(bytes(row))
    return rows


def mac_expected(rows):
    out = []
    for row in rows:
        for byte in row:
            for k in range(8):
                out.append((0, 0, 0) if (byte >> (7 - k)) & 1
                           else (255, 255, 255))
    return bgra(out)


def test_mac():
    rows = mac_rows()
    body = bytearray()
    for i, row in enumerate(rows):
        if i == 0:
            body.append(128)  # nop PackBits
        body += packbits(row)
    fork = struct.pack(">I", 2) + bytes(508) + bytes(body)
    exp = mac_expected(rows)
    expect("MacPaint nu", M_MAC, fork, 576, 720, 17, exp)
    expect("MacPaint dispatch", M_DISPATCH, fork, 576, 720, 17, exp)
    expect("MacPaint ext macp", M_EXT, fork, 576, 720, 17, exp, ext="macp")
    expect("MacPaint ext mpnt", M_EXT, fork, 576, 720, 17, exp, ext="mpnt")
    # MacBinary 128 o
    hdr = bytearray(128)
    hdr[1] = 7
    hdr[2:9] = b"IMAGE  "
    hdr[65:69] = b"PNTG"
    hdr[69:73] = b"MPNT"
    struct.pack_into(">I", hdr, 83, len(fork))
    wrapped = bytes(hdr) + fork + bytes(256)  # resource fork ignore
    expect("MacPaint MacBinary", M_MAC, wrapped, 576, 720, 18, exp)
    expect("MacPaint MacBinary dispatch", M_DISPATCH, wrapped, 576, 720, 18, exp)
    # prefixe 512 o
    expect("MacPaint prefixe 512", M_MAC, bytes(512) + fork, 576, 720, 18, exp)


# ------------------------------------------------------------ GEM IMG
def gem_header(planes, w, h, patlen=2, ximg_pal=None, version=1):
    words = [version, 8, planes, patlen, 372, 372, w, h]
    if ximg_pal is not None:
        words[1] = 11 + 3 * len(ximg_pal)
        body = b"".join(struct.pack(">H", v) for v in words)
        body += b"XIMG" + struct.pack(">H", 0)
        for r, g, b in ximg_pal:
            body += struct.pack(">HHH", r, g, b)
        return body
    return b"".join(struct.pack(">H", v) for v in words)


def gem_literal(data):
    out = bytearray()
    i = 0
    while i < len(data):
        n = min(len(data) - i, 255)
        out += bytes((0x80, n)) + data[i:i + n]
        i += n
    return bytes(out)


def gem_planar_lines(idx, planes):
    """idx[y][x] -> octets de ligne (plans concatenees) par ligne."""
    lines = []
    for row in idx:
        line = bytearray()
        for p in range(planes):
            for gx in range(0, len(row), 8):
                byte = 0
                for bit in range(8):
                    x = gx + bit
                    if x < len(row) and (row[x] >> p) & 1:
                        byte |= 1 << (7 - bit)
                line.append(byte)
        lines.append(bytes(line))
    return lines


def test_gem():
    # mono : motif, courses solides, litteral, replication verticale
    w, h = 40, 6
    idx = [[1 if (x + y) % 3 == 0 else 0 for x in range(w)] for y in range(h)]
    lines = gem_planar_lines(idx, 1)  # 5 o par ligne
    data = gem_header(1, w, h, patlen=1)
    data += bytes((0, 5, lines[0][0])) if lines[0] == lines[0][:1] * 5 else b""
    # construction explicite par enregistrements varies, lignes egales
    # a la reference : on encode chaque ligne en litteral sauf
    # replication des lignes 2..4 identiques par construction
    idx[3] = idx[2][:]
    idx[4] = idx[2][:]
    lines = gem_planar_lines(idx, 1)
    data = gem_header(1, w, h, patlen=2)
    data += gem_literal(lines[0])
    data += bytes((0x85,))            # ligne 1 : 5 o de FF
    idx[1] = [1] * w
    data += bytes((0, 0, 0xFF, 3)) + gem_literal(lines[2])  # lignes 2,3,4
    data += bytes((5,))               # ligne 5 : 5 o de 00
    idx[5] = [0] * w
    exp = bgra([(0, 0, 0) if v else (255, 255, 255)
                for row in idx for v in row])
    work = expect("GEM mono motif/courses/vertical", M_GEM, data, w, h, 19, exp)
    check("GEM workNeeded 2*ligne", work == 10, str(work))
    expect("GEM mono dispatch", M_DISPATCH, data, w, h, 19, exp)
    expect("GEM mono ext img", M_EXT, data, w, h, 19, exp, ext="img")
    # motif repete
    w, h = 32, 2
    idx = [[(x // 8) % 2 for x in range(w)] for _ in range(h)]
    lines = gem_planar_lines(idx, 1)
    data = gem_header(1, w, h, patlen=2)
    data += bytes((0, 2)) + lines[0][:2]       # motif x2 = ligne 0
    data += bytes((0, 0, 1)) + bytes((0, 2)) + lines[0][:2]  # copie dessus 1 o + motif
    # ligne 1 attendue : octet0 = ligne0 octet0, puis motif x2 (4 o)
    # depasse 4 o : corriger construction ci-dessous
    idx[1] = [0] * 16 + [1] * 8 + [0] * 8
    # enregistrements : copie 1 o, motif x1 (2 o), course 00 1 o
    data = gem_header(1, w, h, patlen=2)
    data += bytes((0, 2)) + lines[0][:2]
    data += bytes((0, 0, 0)) + bytes((0, 1)) + lines[0][:2] + bytes((1,))
    exp = bgra([(0, 0, 0) if v else (255, 255, 255)
                for row in idx for v in row])
    expect("GEM motif + copie dessus", M_GEM, data, w, h, 19, exp)
    # 4 plans XIMG
    w, h, planes = 37, 20, 4
    idx = [[(x + y * 3) % 16 for x in range(w)] for y in range(h)]
    pal1000 = [((i * 67) % 1001, (i * 131) % 1001, (i * 197) % 1001)
               for i in range(16)]
    pal = [tuple((v * 255 + 500) // 1000 for v in rgb) for rgb in pal1000]
    data = gem_header(planes, w, h, ximg_pal=pal1000)
    for line in gem_planar_lines(idx, planes):
        data += gem_literal(line)
    exp = bgra([pal[v] for row in idx for v in row])
    expect("GEM 4 plans XIMG", M_GEM, data, w, h, 19, exp)
    expect("GEM XIMG dispatch", M_DISPATCH, data, w, h, 19, exp)
    expect("GEM XIMG ext ximg", M_EXT, data, w, h, 19, exp, ext="ximg")
    # 4 plans sans palette : defaut RGBI documente
    def rgbi(v):
        inten = (v >> 3) & 1
        return tuple((255 if inten else 170) if (v >> s) & 1
                     else (85 if inten else 0) for s in (0, 1, 2))
    data = gem_header(planes, w, h)
    for line in gem_planar_lines(idx, planes):
        data += gem_literal(line)
    expect("GEM 4 plans defaut RGBI", M_GEM, data, w, h, 19,
           bgra([rgbi(v) for row in idx for v in row]))
    # 8 plans XIMG + litteral 256 (80 00)
    w, h, planes = 64, 10, 8
    idx = [[(x * 5 + y * 11) % 256 for x in range(w)] for y in range(h)]
    pal1000 = [((i * 4) % 1001, (i * 7) % 1001, (i * 13) % 1001)
               for i in range(256)]
    pal = [tuple((v * 255 + 500) // 1000 for v in rgb) for rgb in pal1000]
    lines = gem_planar_lines(idx, planes)  # 64 o par ligne
    blob = b"".join(lines)
    data = gem_header(planes, w, h, ximg_pal=pal1000)
    data += bytes((0x80, 0)) + blob[:256] + gem_literal(blob[256:])
    # attention : les enregistrements traversent les lignes, le
    # decodeur lit ligne par ligne ; 256 = 4 lignes exactes ici.
    expect("GEM 8 plans XIMG litteral 256", M_GEM, data, w, h, 19,
           bgra([pal[v] for row in idx for v in row]))
    # 2 plans rampe de gris
    w, h, planes = 24, 8, 2
    idx = [[(x + y) % 4 for x in range(w)] for y in range(h)]
    data = gem_header(planes, w, h)
    for line in gem_planar_lines(idx, planes):
        data += gem_literal(line)
    expect("GEM 2 plans gris", M_GEM, data, w, h, 19,
           bgra([(v * 85,) * 3 for row in idx for v in row]))
    # 16 plans RGB565 packe, 24 plans RGB packe
    w, h = 13, 7
    pix = [((x * 19 + y * 7) % 256, (x * 3 + y * 29) % 256,
            (x * 41 + y) % 256) for y in range(h) for x in range(w)]
    rowbytes16 = 16 * ((w + 7) // 8)
    data = gem_header(16, w, h)
    exp16 = []
    for y in range(h):
        line = bytearray()
        for x in range(w):
            r, g, b = pix[y * w + x]
            v = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
            line += struct.pack(">H", v)
            exp16.append((((r >> 3) << 3) | ((r >> 3) >> 2),
                          ((g >> 2) << 2) | ((g >> 2) >> 4),
                          ((b >> 3) << 3) | ((b >> 3) >> 2)))
        line += bytes(rowbytes16 - len(line))
        data += gem_literal(bytes(line))
    expect("GEM 16 plans RGB565", M_GEM, data, w, h, 20, bgra(exp16))
    rowbytes24 = 24 * ((w + 7) // 8)
    data = gem_header(24, w, h)
    for y in range(h):
        line = bytearray()
        for x in range(w):
            line += bytes(pix[y * w + x])
        line += bytes(rowbytes24 - len(line))
        data += gem_literal(bytes(line))
    expect("GEM 24 plans RGB", M_GEM, data, w, h, 20, bgra(pix))


# ------------------------------------------------------------ bornes/fuzz
def sample_files():
    """Echantillons valides de chaque famille pour bornes et fuzz."""
    idx, pal = spectrum_picture()
    files = {}
    pal16 = st_palette()
    files["pi1"] = (M_PI1, struct.pack(">H", 0) + b"".join(
        struct.pack(">H", p) for p in pal16)
        + st_screen_interleaved(st_indices(0), 4), "pi1")
    comp = packbits40(st_screen_plane_scanline(st_indices(0), 4))
    files["pc1"] = (M_PC1, struct.pack(">H", 0x8000) + b"".join(
        struct.pack(">H", p) for p in pal16) + comp, "pc1")
    hdr = struct.pack(">HH", 0, 0) + b"".join(
        struct.pack(">H", p) for p in pal16) + bytes(92)
    files["neo"] = (M_NEO, hdr + st_screen_interleaved(st_indices(0), 4), "neo")
    pix = rle_spc(spectrum_plane_bytes(idx))
    palstream = bytearray()
    for y in range(199):
        for bank in range(3):
            entries = pal[y][bank * 16:(bank + 1) * 16]
            mask = sum((1 << e) for e, w in enumerate(entries) if w)
            palstream += struct.pack(">H", mask)
            palstream += b"".join(struct.pack(">H", w)
                                  for e, w in enumerate(entries) if mask >> e & 1)
    files["spc"] = (M_SPC, b"SP\0\0" + struct.pack(
        ">II", len(pix), len(palstream)) + pix + bytes(palstream), "spc")
    bitmap, screen, color = c64_parts()
    files["koa"] = (M_KOALA, struct.pack("<H", 0x6000) + bitmap + screen
                    + color + b"\x06", "koa")
    files["dd"] = (M_DOODLE, struct.pack("<H", 0x5C00) + screen + bytes(24)
                   + bitmap + bytes(192), "dd")
    files["aas"] = (M_ART, struct.pack("<H", 0x2000) + bitmap + screen
                    + bytes(7), "aas")
    palf = fli_palette()
    canvas = bytes((i * 7) % 256 for i in range(64 * 40))
    files["flc"] = (M_FLI, fli_file(64, 40, [(4, fli_color_chunk(palf, False)),
                                             (16, canvas)], magic=0xAF12), "flc")
    rows = mac_rows()
    fork = struct.pack(">I", 2) + bytes(508) + b"".join(packbits(r) for r in rows)
    files["macp"] = (M_MAC, fork, "macp")
    gidx = [[(x + y) % 16 for x in range(37)] for y in range(20)]
    gdata = gem_header(4, 37, 20)
    for line in gem_planar_lines(gidx, 4):
        gdata += gem_literal(line)
    files["img"] = (M_GEM, gdata, "img")
    return files


def test_bounds():
    files = sample_files()
    # inconnu : dispatch et extension
    rc, sw, sh, ow, oh, detail, fmt, work, _ = run(M_DISPATCH, b"hello world!")
    check("dispatch inconnu rc4 detail74", rc == 4 and detail == 74,
          "rc=%d detail=%d" % (rc, detail))
    rc, *_rest, detail, fmt, work, _px = run(M_EXT, files["pi1"][1], ext="xyz")
    check("ext inconnue rc4", rc == 4 and detail == 74,
          "rc=%d detail=%d" % (rc, detail))
    # outCap / workCap / budget via guard
    for name, (mode, data, ext) in files.items():
        code, out = guard(mode, data, outcap=100)
        check("%s outCap rc2 detail16" % name,
              code == 0 and "rc=2" in out and "detail=%d" % (16 | (
                  int(out.split("detail=")[1].split()[0]) & ~0xFF)) in out, out)
        code, out = guard(mode, data, budget=1)
        check("%s budget rc0 detail33" % name,
              code == 0 and "rc=0" in out
              and (int(out.split("detail=")[1].split()[0]) & 0xFF) == 33, out)
    for name in ("pc1", "spc", "flc", "img"):
        mode, data, ext = files[name]
        code, out = guard(mode, data, workcap=10)
        check("%s workCap rc3 detail17" % name,
              code == 0 and "rc=3" in out
              and (int(out.split("detail=")[1].split()[0]) & 0xFF) == 17, out)
    # troncatures : jamais rc1, jamais crash (guard PROT_NONE)
    for name, (mode, data, ext) in files.items():
        bad = 0
        for cut in (0, 1, 2, 5, 16, 64, len(data) // 3, len(data) // 2,
                    len(data) - 2, len(data) - 1):
            if cut < 0 or cut >= len(data):
                continue
            if name == "koa" and cut == 10001:
                continue  # variante valide sans adresse de charge
            code, out = guard(mode, data[:cut])
            if code != 0 or "rc=1" in out:
                bad += 1
                print("  troncature %s@%d code=%d %s" % (name, cut, code, out))
        check("%s troncatures propres" % name, bad == 0)


def test_fuzz():
    files = sample_files()
    total = 0
    bad = 0
    for name, (mode, data, ext) in files.items():
        for trial in range(28):
            mutated = bytearray(data)
            for _ in range(RNG.randrange(1, 24)):
                pos = RNG.randrange(len(mutated))
                mutated[pos] = RNG.randrange(256)
            if trial % 4 == 3:
                mutated = mutated[:RNG.randrange(len(mutated))]
            # alterner entree par format, dispatch, extension
            m, e = ((mode, None) if trial % 3 == 0 else
                    (M_DISPATCH, None) if trial % 3 == 1 else (M_EXT, ext))
            try:
                code, out = guard(m, bytes(mutated), ext=e)
            except subprocess.TimeoutExpired:
                code, out = -1, "timeout"
            total += 1
            if code != 0:
                bad += 1
                print("  fuzz %s trial %d code=%d %s" % (name, trial, code, out))
    check("fuzz mutations/troncatures %d cas" % total, bad == 0,
          "%d echecs" % bad)


def main():
    build()
    test_degas_neo()
    test_spectrum()
    test_c64()
    test_fli()
    test_mac()
    test_gem()
    test_bounds()
    test_fuzz()
    print()
    if FAILS:
        print("ECHECS (%d) : %s" % (len(FAILS), ", ".join(FAILS)))
        return 1
    print("TOUT PASSE")
    return 0


if __name__ == "__main__":
    sys.exit(main())
