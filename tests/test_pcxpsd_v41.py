#!/usr/bin/env python3
"""Preuves PCX + PSD/PDD/PSB composite (pcxpsd.inc, v41).

Reference Pillow (pixel-exact exige, MAE/max imprimes) pour le corpus de
Jerome et les variantes que Pillow sait lire ; reference Python
independante ecrite depuis les specs PCX/PSD pour les variantes hors
Pillow (EGA planaire, 2/4bpp, RGBA 8x4, profondeur 16/32, ZIP/prediction,
PSB, alpha gris/indexe) et les divergences Pillow connues (stride
bytesPerLine, EGA, alpha), mesurees et imprimees sans echouer.
Harnais ELF reel (tests/harness_pcxpsd.asm) + harnais guard C genere en
/tmp (pages PROT_NONE apres fichier/pixels/work, lie au meme objet asm
assemble avec -DGUARD_LIB) : retours 2/3, budget 33, fuzz mutations et
troncatures avec timeout, aucun crash accepte.

Usage : python3 tests/test_pcxpsd_v41.py
"""
import hashlib
import io
import math
import os
import random
import struct
import subprocess
import sys
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FILES = os.environ.get("NAV_CORPUS", os.path.join(os.path.dirname(os.path.abspath(__file__)), "corpus-local"))
TMP = "/tmp/pcxpsd-test"
FAILS = []

GUARD_C = r"""
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <sys/mman.h>
#include <unistd.h>
typedef struct {
    uint32_t srcW, srcH, outW, outH;
    void *outPtr; void *workPtr; uint64_t workSize;
    uint32_t scaleDenom, fmt;
    uint64_t outCap; uint64_t workNeeded;
    uint32_t detail; uint32_t pad;
    int64_t budget; uint64_t deadline; uint64_t diag0; uint64_t diag1;
    uint8_t reserved[24];
} Info;
extern __attribute__((ms_abi)) int DecodePcxNative(const uint8_t*, uint64_t, uint32_t, Info*);
extern __attribute__((ms_abi)) int DecodePsdNative(const uint8_t*, uint64_t, uint32_t, Info*);
static uint8_t *guard_alloc(size_t cap, size_t used) {
    long ps = sysconf(_SC_PAGESIZE);
    size_t total = ((cap + ps - 1) / ps) * ps;
    if (total == 0) total = ps;
    uint8_t *base = mmap(NULL, total + ps, PROT_NONE,
                         MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (base == MAP_FAILED) { perror("mmap"); exit(2); }
    if (mprotect(base, total, PROT_READ | PROT_WRITE)) {
        perror("mprotect"); exit(2);
    }
    return base + total - used;
}
int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage c|d fichier [outCap] [workCap] [budget]\n"); return 2; }
    FILE *f = fopen(argv[2], "rb");
    if (!f) { perror("fopen"); return 2; }
    fseek(f, 0, SEEK_END); long len = ftell(f); fseek(f, 0, SEEK_SET);
    if (len < 0) len = 0;
    uint8_t *buf = guard_alloc(len > 0 ? len : 1, len > 0 ? len : 0);
    if (len > 0 && fread(buf, 1, len, f) != (size_t)len) return 2;
    fclose(f);
    size_t pixCap = argc > 3 ? strtoull(argv[3], NULL, 10) : (64u << 20);
    size_t workCap = argc > 4 ? strtoull(argv[4], NULL, 10) : (64u << 20);
    uint8_t *pix = guard_alloc(pixCap ? pixCap : 1, pixCap);
    uint8_t *work = guard_alloc(workCap ? workCap : 1, workCap);
    Info info; memset(&info, 0, sizeof(info));
    info.outPtr = pix; info.outCap = pixCap;
    info.workPtr = work; info.workSize = workCap;
    if (argc > 5) info.budget = strtoll(argv[5], NULL, 10);
    int rc = argv[1][0] == 'c'
        ? DecodePcxNative(buf, len, 160, &info)
        : DecodePsdNative(buf, len, 160, &info);
    printf("rc=%d src=%ux%u out=%ux%u detail=%u fmt=%c workNeeded=%llu budget=%lld\n",
           rc, info.srcW, info.srcH, info.outW, info.outH, info.detail,
           info.fmt ? (char)info.fmt : '-',
           (unsigned long long)info.workNeeded, (long long)info.budget);
    return (rc >= 0 && rc <= 3) ? 0 : 1;
}
"""


def check(name, cond, detail=""):
    print(("OK   " if cond else "ECHEC") + " " + name +
          (" " + detail if detail else ""))
    if not cond:
        FAILS.append(name)


def build():
    os.makedirs(TMP, exist_ok=True)
    subprocess.run(["nasm", "-f", "elf64", "-i", ROOT + "/",
                    "tests/harness_pcxpsd.asm", "-o", TMP + "/hp.o"],
                   cwd=ROOT, check=True)
    subprocess.run(["ld", TMP + "/hp.o", "-o", TMP + "/harness"],
                   check=True)
    subprocess.run(["nasm", "-f", "elf64", "-DGUARD_LIB", "-i", ROOT + "/",
                    "tests/harness_pcxpsd.asm", "-o", TMP + "/hplib.o"],
                   cwd=ROOT, check=True)
    with open(TMP + "/guard.c", "w") as f:
        f.write(GUARD_C)
    subprocess.run(["gcc", "-O2", TMP + "/guard.c", TMP + "/hplib.o",
                    "-o", TMP + "/guard"], check=True, capture_output=True)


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
    hdr = struct.unpack("<10q", d[:80])
    # (rc,srcW,srcH,outW,outH,detail,fmt,workNeeded,scale,budget)
    return hdr, d[80:]


def guard(mode, data, *args):
    path = os.path.join(TMP, "g.bin")
    with open(path, "wb") as f:
        f.write(data)
    p = subprocess.run([TMP + "/guard", mode, path] +
                       [str(a) for a in args],
                       capture_output=True, text=True, timeout=5)
    return p.returncode, p.stdout.strip()


def mae_max(a, b):
    assert len(a) == len(b), (len(a), len(b))
    if not a:
        return 0.0, 0
    diffs = [abs(x - y) for x, y in zip(a, b)]
    return sum(diffs) / len(diffs), max(diffs)


def pillow_bgra(data):
    from PIL import Image
    im = Image.open(io.BytesIO(data))
    im.load()
    rgba = im.convert("RGBA").tobytes()
    bgra = bytearray(len(rgba))
    bgra[0::4] = rgba[2::4]
    bgra[1::4] = rgba[1::4]
    bgra[2::4] = rgba[0::4]
    bgra[3::4] = rgba[3::4]
    return im.size[0], im.size[1], bytes(bgra)


def sha(b):
    return hashlib.sha256(b).hexdigest()[:12]


# ------------------------------------------------------------- reference PCX
def ref_pcx(data):
    assert data[0] == 10 and len(data) >= 128
    enc, bpp = data[2], data[3]
    xmin, ymin, xmax, ymax = struct.unpack("<HHHH", data[4:12])
    w, h = xmax - xmin + 1, ymax - ymin + 1
    planes = data[65]
    bpl = struct.unpack("<H", data[66:68])[0]
    pal16 = [tuple(data[16 + 3 * i:19 + 3 * i]) for i in range(16)]
    end = len(data)
    if bpp == 8 and planes == 1 and len(data) >= 128 + 769 and \
            data[-769] == 0x0C:
        base = len(data) - 768
        pal = [tuple(data[base + 3 * i:base + 3 * i + 3])
               for i in range(256)]
        end -= 769
    elif bpp == 8 and planes == 1:
        pal = [(i, i, i) for i in range(256)]
    else:
        pal = pal16
    rows = []
    pos = 128
    run_left, run_val = 0, 0
    for _y in range(h):
        row = bytearray()
        while len(row) < bpl * planes:
            if enc == 0:
                row += data[pos:pos + bpl * planes]
                pos += bpl * planes
                break
            if run_left:
                n = min(run_left, bpl * planes - len(row))
                row += bytes([run_val]) * n
                run_left -= n
                continue
            tok = data[pos]
            pos += 1
            if tok >= 0xC0:
                run_left = tok & 0x3F
                run_val = data[pos]
                pos += 1
            else:
                row.append(tok)
        rows.append(bytes(row))
    out = bytearray()
    for y in range(h):
        row = rows[y]
        for x in range(w):
            if bpp == 8 and planes == 1:
                r, g, b = pal[row[x]]
                a = 255
            elif bpp == 8 and planes == 3:
                r, g, b, a = row[x], row[bpl + x], row[2 * bpl + x], 255
            elif bpp == 8 and planes == 4:
                r, g, b, a = (row[x], row[bpl + x], row[2 * bpl + x],
                              row[3 * bpl + x])
            elif bpp == 1 and planes == 1:
                v = (row[x // 8] >> (7 - x % 8)) & 1
                r = g = b = v * 255
                a = 255
            elif bpp == 1:
                idx = 0
                for p in range(planes):
                    idx |= ((row[p * bpl + x // 8] >> (7 - x % 8)) & 1) << p
                r, g, b = pal[idx]
                a = 255
            elif bpp == 2:
                idx = (row[x // 4] >> (6 - 2 * (x % 4))) & 3
                r, g, b = pal[idx]
                a = 255
            else:  # 4bpp
                byte = row[x // 2]
                idx = byte >> 4 if x % 2 == 0 else byte & 15
                r, g, b = pal[idx]
                a = 255
            out += bytes([b, g, r, a])
    return w, h, bytes(out)


def pcx_bytes(w, h, bpp, planes, bpl, pal16, payload, palinfo=1, ver=5,
              enc=1, vga=None, xmin=0, ymin=0):
    hdr = bytearray(128)
    hdr[0], hdr[1], hdr[2], hdr[3] = 10, ver, enc, bpp
    struct.pack_into("<HHHH", hdr, 4, xmin, ymin, xmin + w - 1, ymin + h - 1)
    struct.pack_into("<HH", hdr, 12, 72, 72)
    hdr[16:16 + len(pal16)] = pal16
    hdr[65] = planes
    struct.pack_into("<HH", hdr, 66, bpl, palinfo)
    data = bytes(hdr) + payload
    if vga is not None:
        data += b"\x0c" + vga
    return data


def pcx_rle(raw):
    out = bytearray()
    i = 0
    while i < len(raw):
        run = 1
        while i + run < len(raw) and raw[i + run] == raw[i] and run < 63:
            run += 1
        if run >= 3 or raw[i] >= 0xC0:
            out += bytes([0xC0 | run, raw[i]])
            i += run
        else:
            out.append(raw[i])
            i += 1
    return bytes(out)


# ------------------------------------------------------------- reference PSD
def packbits(raw):
    out = bytearray()
    i = 0
    while i < len(raw):
        run = 1
        while i + run < len(raw) and raw[i + run] == raw[i] and run < 128:
            run += 1
        if run >= 3:
            out += struct.pack("bB", 1 - run, raw[i])
            i += run
        else:
            j = i
            while j < len(raw) and j - i < 128:
                r2 = 1
                while j + r2 < len(raw) and raw[j + r2] == raw[j] and r2 < 3:
                    r2 += 1
                if r2 >= 3 and j > i:
                    break
                j += r2
            out.append(j - i - 1)
            out += raw[i:j]
            i = j
    return bytes(out)


def psd_bytes(w, h, chan, depth, mode, comp, planes, colormode=b"", ver=1,
              zip_level=6, zip_strategy=zlib.Z_DEFAULT_STRATEGY):
    """planes: liste chan de listes h de lignes brutes (bytes)."""
    hdr = b"8BPS" + struct.pack(">H", ver) + bytes(6) + \
        struct.pack(">HIIHH", chan, h, w, depth, mode)
    body = struct.pack(">I", len(colormode)) + colormode
    body += struct.pack(">I", 0)
    body += struct.pack(">Q", 0) if ver == 2 else struct.pack(">I", 0)
    raw = b"".join(row for c in range(chan) for row in planes[c])
    if comp == 0:
        data = raw
    elif comp == 1:
        counts, enc = [], b""
        for c in range(chan):
            for y in range(h):
                e = packbits(planes[c][y])
                counts.append(len(e))
                enc += e
        fmt = ">I" if ver == 2 else ">H"
        data = b"".join(struct.pack(fmt, c) for c in counts) + enc
    elif comp == 2:
        co = zlib.compressobj(zip_level, zlib.DEFLATED, 15, 8, zip_strategy)
        data = co.compress(raw) + co.flush()
    else:  # prediction puis ZIP
        pred = bytearray()
        for c in range(chan):
            for y in range(h):
                row = planes[c][y]
                if depth == 16:
                    prev, out = 0, bytearray()
                    for i in range(0, len(row), 2):
                        v = struct.unpack(">H", row[i:i + 2])[0]
                        out += struct.pack(">H", (v - prev) & 0xFFFF)
                        prev = v
                    pred += out
                else:
                    prev, out = 0, bytearray()
                    for b in row:
                        out.append((b - prev) & 0xFF)
                        prev = b
                    pred += out
        data = zlib.compress(bytes(pred), zip_level)
    return hdr + body + struct.pack(">H", comp) + data


def psd_expected(w, h, chan, depth, mode, planes, colormode=b""):
    def sample(c, y, x):
        row = planes[c][y]
        if depth == 1:
            return ((row[x // 8] >> (7 - x % 8)) & 1) * 255
        if depth == 8:
            return row[x]
        if depth == 16:
            return row[2 * x]
        v = struct.unpack(">f", row[4 * x:4 * x + 4])[0]
        if math.isnan(v):
            return 0
        return int(min(1.0, max(0.0, v)) * 255.0 + 0.5)
    out = bytearray()
    for y in range(h):
        for x in range(w):
            s = [sample(c, y, x) for c in range(chan)]
            if mode == 3:
                r, g, b = s[0], s[1], s[2]
                a = s[3] if chan >= 4 else 255
            elif mode == 4:
                # stocke inverse : R = stockeC*stockeK/255 arrondi
                r = round(s[0] * s[3] / 255)
                g = round(s[1] * s[3] / 255)
                b = round(s[2] * s[3] / 255)
                a = s[4] if chan >= 5 else 255
            elif mode == 2:
                i = s[0]
                r, g, b = colormode[i], colormode[256 + i], colormode[512 + i]
                a = s[1] if chan >= 2 else 255
            else:  # bitmap, gris, duotone, multichannel
                r = g = b = s[0]
                a = s[1] if (mode == 1 and chan >= 2) else 255
            out += bytes([b, g, r, a])
    return bytes(out)


def rows8(w, h, chan, fn):
    return [[bytes(fn(c, x, y) & 0xFF for x in range(w))
             for y in range(h)] for c in range(chan)]


def main():
    build()
    from PIL import Image
    rnd = random.Random(20261224)

    # ---- corpus de Jerome : Pillow pixel-exact, MAE/max
    corpus = [("c", "Image3.pcx"), ("c", "Image5.pcx"),
              ("c", "chien_vole.pcx"), ("c", "Image52.pcx"),
              ("c", "tete5.pcx"), ("d", "alegrebac.pdd")]
    seeds = []
    for mode, name in corpus:
        data = open(os.path.join(FILES, name), "rb").read()
        seeds.append((mode, data))
        w, h, ref = pillow_bgra(data)
        got = run_asm(mode, data, name)
        ok = got and got[0][0] == 1 and got[0][1:5] == (w, h, w, h)
        mae, mx = mae_max(got[1], ref) if ok else (-1, -1)
        check("corpus %s Pillow" % name, ok and mae == 0 and mx == 0,
              "%dx%d MAE=%.4f max=%d sha=%s detail=%d fmt=%c" %
              (w, h, mae, mx, sha(ref), got[0][5] if got else -1,
               got[0][6] if got and got[0][6] else 63))

    # ---- PCX generes par Pillow (1/L/P/RGB, tailles impaires)
    for mode_pil, size in [("1", (13, 7)), ("L", (41, 17)),
                           ("P", (63, 31)), ("RGB", (37, 23)),
                           ("RGB", (320, 200))]:
        im = Image.new(mode_pil, size)
        if mode_pil == "P":
            im.putpalette([rnd.randrange(256) for _ in range(768)])
        if mode_pil == "RGB":
            im.putdata([(rnd.randrange(256), rnd.randrange(256),
                         rnd.randrange(256))
                        for _ in range(size[0] * size[1])])
        elif mode_pil in ("L", "P"):
            im.putdata([rnd.randrange(256)
                        for _ in range(size[0] * size[1])])
        else:
            im.putdata([rnd.choice([0, 255])
                        for _ in range(size[0] * size[1])])
        buf = io.BytesIO()
        im.save(buf, "PCX")
        data = buf.getvalue()
        w, h, ref = pillow_bgra(data)
        got = run_asm("c", data, "pil.pcx")
        mae, mx = mae_max(got[1], ref) if got and got[0][0] == 1 else (-1, -1)
        check("PCX Pillow %s %dx%d" % (mode_pil, size[0], size[1]),
              got and got[0][0] == 1 and mae == 0 and mx == 0,
              "MAE=%.4f max=%d" % (mae, mx))

    # ---- PCX synthetiques spec (reference ref_pcx)
    pal16 = b"".join(bytes([i * 16, 255 - i * 16, i * 8]) for i in range(16))
    vga = b"".join(bytes([i, 255 - i, 128]) for i in range(256))
    pcx_cases = []
    # EGA 4 plans + 3 plans (Pillow diverge sur EGA : mesure, pas echec)
    for planes in (4, 3):
        raw = b"".join(bytes([rnd.randrange(256)] * 2)
                       for _ in range(planes * 3))
        pcx_cases.append(("PCX EGA %d plans" % planes,
                          pcx_bytes(13, 3, 1, planes, 2, pal16,
                                    pcx_rle(raw)), planes == 4))
    raw8 = bytes(rnd.randrange(256) for _ in range(2 * 4 * 2))
    pcx_cases.append(("PCX EGA 4 plans bpl pad",
                      pcx_bytes(8, 2, 1, 4, 2, pal16, pcx_rle(raw8)),
                      "diverge"))
    raw = bytes(rnd.randrange(256) for _ in range(2 * 2))
    pcx_cases.append(("PCX 2bpp CGA",
                      pcx_bytes(7, 2, 2, 1, 2, pal16, pcx_rle(raw)), False))
    raw4 = bytes(rnd.randrange(256) for _ in range(4 * 2))
    pcx_cases.append(("PCX 4bpp packe",
                      pcx_bytes(7, 2, 4, 1, 4, pal16, pcx_rle(raw4)), False))
    raw = bytes(rnd.randrange(256) for _ in range(6 * 4 * 3))
    pcx_cases.append(("PCX RGBA 8x4",
                      pcx_bytes(5, 3, 8, 4, 6, pal16, pcx_rle(raw)), False))
    pcx_cases.append(("PCX mono palette ignoree",
                      pcx_bytes(13, 2, 1, 1, 2,
                                bytes([255, 0, 0, 0, 255, 0]) + bytes(42),
                                pcx_rle(bytes([0xAA, 0x80, 0x55, 0x40]))),
                      True))
    pcx_cases.append(("PCX 8bpp sans palette = gris",
                      pcx_bytes(4, 2, 8, 1, 4, pal16,
                                pcx_rle(bytes([0, 10, 200, 255,
                                               5, 6, 7, 8]))), True))
    pcx_cases.append(("PCX 8bpp VGA palInfo=2",
                      pcx_bytes(4, 1, 8, 1, 4, pal16,
                                pcx_rle(bytes([0, 10, 200, 255])),
                                palinfo=2, vga=vga), True))
    pcx_cases.append(("PCX encoding 0 brut",
                      pcx_bytes(3, 2, 8, 3, 4, pal16,
                                bytes([255, 0, 0, 0, 0, 255, 0, 0,
                                       0, 0, 9, 9, 9, 9, 9, 9, 9, 9,
                                       9, 9, 9, 9, 9, 9]),
                                enc=0), False))
    pcx_cases.append(("PCX run traverse ligne",
                      pcx_bytes(4, 2, 8, 1, 4, pal16, bytes([0xC8, 77]),
                                vga=vga), False))
    pcx_cases.append(("PCX compteur 0 tolere",
                      pcx_bytes(4, 1, 8, 1, 4, pal16,
                                bytes([0xC0, 77, 0xC4, 78]), vga=vga), True))
    # stride bytesPerLine > W+1 : spec (Pillow diverge, mesure)
    pcx_cases.append(("PCX bpl pad spec",
                      pcx_bytes(3, 2, 8, 1, 6, pal16,
                                pcx_rle(bytes([1, 2, 3, 9, 10, 11,
                                               4, 5, 6, 12, 13, 14])),
                                vga=vga), "diverge"))
    pcx_cases.append(("PCX xmin/ymin non nuls",
                      pcx_bytes(4, 1, 8, 1, 4, pal16,
                                pcx_rle(bytes([1, 2, 3, 4])),
                                vga=vga, xmin=10, ymin=20), True))
    for name, data, pillow_ok in pcx_cases:
        w, h, ref = ref_pcx(data)
        got = run_asm("c", data, "syn.pcx")
        ok = got and got[0][0] == 1 and got[0][1:3] == (w, h) and \
            got[1] == ref
        extra = ""
        if pillow_ok is True:
            pw, ph, pref = pillow_bgra(data)
            mae, mx = mae_max(got[1], pref) if ok else (-1, -1)
            ok = ok and mae == 0 and mx == 0
            extra = "Pillow MAE=%.4f max=%d" % (mae, mx)
        elif pillow_ok == "diverge":
            try:
                pw, ph, pref = pillow_bgra(data)
                mae, mx = mae_max(ref, pref)
                extra = "divergence Pillow mesuree MAE=%.2f max=%d" % (mae, mx)
            except Exception as e:
                extra = "Pillow refuse (%s)" % type(e).__name__
        check(name, ok, extra)

    # PCX rejets propres
    base = open(os.path.join(FILES, "Image3.pcx"), "rb").read()
    rejects = []
    d = bytearray(base); d[0] = 11; rejects.append(("PCX manuf!=10", bytes(d)))
    d = bytearray(base); d[1] = 6; rejects.append(("PCX version 6", bytes(d)))
    d = bytearray(base); d[2] = 2; rejects.append(("PCX encoding 2", bytes(d)))
    d = bytearray(base); d[3] = 3; rejects.append(("PCX bpp 3", bytes(d)))
    d = bytearray(base); d[65] = 2; rejects.append(("PCX 8bpp 2 plans", bytes(d)))
    d = bytearray(base); struct.pack_into("<H", d, 8, 0)
    struct.pack_into("<H", d, 4, 10); rejects.append(("PCX xmax<xmin", bytes(d)))
    d = bytearray(base); struct.pack_into("<H", d, 66, 100)
    rejects.append(("PCX bpl trop petit", bytes(d)))
    rejects.append(("PCX RLE tronque", base[:500]))
    rejects.append(("PCX en-tete tronque", base[:100]))
    d = bytearray(base)
    struct.pack_into("<HHHH", d, 4, 0, 0, 65535, 65535)
    rejects.append(("PCX >64Mpx", bytes(d)))
    for name, data in rejects:
        got = run_asm("c", data, "rej.pcx")
        check(name + " refuse", got and got[0][0] == 0,
              "detail=%d" % (got[0][5] if got else -1))

    # ---- PSD synthetiques (reference psd_expected, Pillow si possible)
    palplan = bytes(range(256)) + bytes(255 - i for i in range(256)) + \
        bytes([128] * 256)
    psd_cases = []  # (nom, data, w, h, attendu, pillow: exact|diverge|non)

    def add_psd(name, w, h, chan, depth, mode, comp, planes,
                colormode=b"", ver=1, pillow="non", **kw):
        data = psd_bytes(w, h, chan, depth, mode, comp, planes,
                         colormode, ver, **kw)
        exp = psd_expected(w, h, chan, depth, mode, planes, colormode)
        psd_cases.append((name, data, w, h, exp, pillow))

    add_psd("PSD RGB brut", 13, 7, 3, 8, 3, 0,
            rows8(13, 7, 3, lambda c, x, y: x * 17 + y * 31 + c * 90),
            pillow="exact")
    add_psd("PSD RGB RLE", 64, 40, 3, 8, 3, 1,
            rows8(64, 40, 3, lambda c, x, y: (x // 8) * 30 + c * 80),
            pillow="exact")
    add_psd("PSD RGBA RLE", 17, 9, 4, 8, 3, 1,
            rows8(17, 9, 4, lambda c, x, y: x * 13 + c * 60),
            pillow="exact")
    add_psd("PSD RGB+alpha+2 extra RLE", 11, 5, 6, 8, 3, 1,
            rows8(11, 5, 6, lambda c, x, y: x * 9 + c * 40),
            pillow="diverge")
    add_psd("PSD gris brut", 21, 6, 1, 8, 1, 0,
            rows8(21, 6, 1, lambda c, x, y: x * 11 + y), pillow="exact")
    add_psd("PSD gris+alpha", 21, 6, 2, 8, 1, 0,
            rows8(21, 6, 2, lambda c, x, y: x * 11 + c * 100),
            pillow="diverge")
    add_psd("PSD bitmap 13px", 13, 3, 1, 1, 0, 0,
            [[bytes([0b10110010, 0b10100000]),
              bytes([0b01001101, 0b01000000]),
              bytes([0xFF, 0xF8])]], pillow="exact")
    add_psd("PSD bitmap RLE", 29, 4, 1, 1, 0, 1,
            [[bytes([0xAA, 0xAA, 0xAA, 0xA8])] * 4], pillow="exact")
    add_psd("PSD indexe", 19, 5, 1, 8, 2, 1,
            rows8(19, 5, 1, lambda c, x, y: x * 13 + y * 7),
            colormode=palplan, pillow="exact")
    add_psd("PSD indexe+alpha", 19, 5, 2, 8, 2, 0,
            rows8(19, 5, 2, lambda c, x, y: x * 13 + c * 90),
            colormode=palplan, pillow="diverge")
    add_psd("PSD CMYK brut", 15, 6, 4, 8, 4, 0,
            rows8(15, 6, 4, lambda c, x, y: x * 15 + c * 55),
            pillow="exact")
    add_psd("PSD CMYK+alpha RLE", 15, 6, 5, 8, 4, 1,
            rows8(15, 6, 5, lambda c, x, y: x * 15 + c * 45))
    add_psd("PSD duotone", 9, 4, 1, 8, 8, 0,
            rows8(9, 4, 1, lambda c, x, y: 200 - x * 20),
            colormode=bytes(20), pillow="exact")
    add_psd("PSD multichannel 3 canaux", 9, 4, 3, 8, 7, 0,
            rows8(9, 4, 3, lambda c, x, y: x * 25 + c * 70),
            pillow="exact")
    # profondeur 16 : lignes BE, attendu octet haut
    def rows16(w, h, chan, fn):
        return [[b"".join(struct.pack(">H", fn(c, x, y) & 0xFFFF)
                          for x in range(w)) for y in range(h)]
                for c in range(chan)]
    add_psd("PSD RGB 16 bits RLE", 23, 8, 3, 16, 3, 1,
            rows16(23, 8, 3, lambda c, x, y: x * 2800 + c * 20000))
    add_psd("PSD gris+alpha 16 bits", 10, 4, 2, 16, 1, 0,
            rows16(10, 4, 2, lambda c, x, y: 0x1234 + x * 0x1111 + c))
    add_psd("PSD CMYK 16 bits", 8, 4, 4, 16, 4, 0,
            rows16(8, 4, 4, lambda c, x, y: c * 16000 + x * 1000))
    # profondeur 32 flottant, NaN/Inf/hors [0,1] inclus
    vals = [0.0, 0.5, 1.0, 0.25, 2.0, -1.0, float("nan"), float("inf"),
            float("-inf"), 0.1]
    planes32 = [[b"".join(struct.pack(">f", vals[(x + c) % len(vals)])
                          for x in range(10)) for _y in range(3)]
                for c in range(3)]
    add_psd("PSD RGB 32f brut (NaN/Inf)", 10, 3, 3, 32, 3, 0, planes32)
    add_psd("PSD gris 32f RLE", 10, 3, 1, 32, 1, 1, planes32[:1])
    # ZIP : niveaux/strategies, gros motif avec matches lointains
    big = rows8(300, 200, 3,
                lambda c, x, y: (x * x // 7 + y * 3 + c * 50) % 251)
    add_psd("PSD RGB ZIP niveau 9", 300, 200, 3, 8, 3, 2, big,
            zip_level=9)
    add_psd("PSD RGB ZIP stocke niveau 0", 37, 11, 3, 8, 3, 2,
            rows8(37, 11, 3, lambda c, x, y: rnd.randrange(256)),
            zip_level=0)
    add_psd("PSD RGB ZIP Huffman fixe", 64, 32, 3, 8, 3, 2,
            rows8(64, 32, 3, lambda c, x, y: (x + y + c) % 7),
            zip_strategy=zlib.Z_FIXED)
    add_psd("PSD RGB ZIP+prediction 8", 41, 13, 3, 8, 3, 3,
            rows8(41, 13, 3, lambda c, x, y: x * x + y + c * 90))
    add_psd("PSD RGBA ZIP+prediction 16", 19, 7, 4, 16, 3, 3,
            rows16(19, 7, 4, lambda c, x, y: x * 3000 + y * 700 + c))
    add_psd("PSD gris ZIP+prediction 8", 33, 9, 1, 8, 1, 3,
            rows8(33, 9, 1, lambda c, x, y: 255 - x * 7))
    # PSB
    add_psd("PSB RGB RLE compteurs 32", 31, 12, 3, 8, 3, 1,
            rows8(31, 12, 3, lambda c, x, y: x * 8 + c * 80), ver=2)
    add_psd("PSB RGBA brut", 12, 6, 4, 8, 3, 0,
            rows8(12, 6, 4, lambda c, x, y: x * 20 + c * 50), ver=2)
    add_psd("PSB RGB ZIP", 40, 20, 3, 8, 3, 2,
            rows8(40, 20, 3, lambda c, x, y: (x // 4) * 20 + c), ver=2)

    for name, data, w, h, exp, pillow in psd_cases:
        got = run_asm("d", data, "syn.psd")
        ok = got and got[0][0] == 1 and got[0][1:5] == (w, h, w, h) and \
            got[1] == exp
        extra = "sha=%s" % sha(exp)
        if pillow == "exact":
            pw, ph, pref = pillow_bgra(data)
            mae, mx = mae_max(got[1], pref) if ok else (-1, -1)
            ok = ok and mae == 0 and mx == 0
            extra += " Pillow MAE=%.4f max=%d" % (mae, mx)
        elif pillow == "diverge":
            pw, ph, pref = pillow_bgra(data)
            mae, mx = mae_max(exp, pref)
            extra += " divergence Pillow (alpha) MAE=%.2f max=%d" % (mae, mx)
        check(name, ok, extra)
    seeds.append(("d", next(d for n, d, *_ in psd_cases
                            if "ZIP niveau" in n)))  # ZIP pour fuzz
    seeds.append(("c", pcx_cases[0][1]))    # EGA pour fuzz

    # PSD rejets propres
    psd_base = open(os.path.join(FILES, "alegrebac.pdd"), "rb").read()
    hdr = lambda chan, h, w, depth, mode, comp, extra=b"", ver=1: \
        b"8BPS" + struct.pack(">H", ver) + bytes(6) + \
        struct.pack(">HIIHH", chan, h, w, depth, mode) + \
        struct.pack(">I", 0) + struct.pack(">I", 0) + \
        (struct.pack(">Q", 0) if ver == 2 else struct.pack(">I", 0)) + \
        struct.pack(">H", comp) + extra
    psd_rejects = [
        ("PSD signature", b"8BPX" + psd_base[4:]),
        ("PSD version 3", hdr(3, 2, 2, 8, 3, 0, bytes(12), ver=3)),
        ("PSD canaux 0", hdr(0, 2, 2, 8, 3, 0)),
        ("PSD canaux 57", hdr(57, 2, 2, 8, 3, 0)),
        ("PSD Lab refuse", hdr(3, 2, 2, 8, 9, 0, bytes(12))),
        ("PSD CMYK 32f refuse", hdr(4, 2, 2, 32, 4, 0, bytes(64))),
        ("PSD indexe 16 refuse", hdr(1, 2, 2, 16, 2, 0, bytes(8))),
        ("PSD RGB canaux<3", hdr(2, 2, 2, 8, 3, 0, bytes(8))),
        ("PSD compression 4", hdr(3, 2, 2, 8, 3, 4, bytes(12))),
        ("PSD ZIP+pred 32f refuse", hdr(3, 2, 2, 32, 3, 3, bytes(64))),
        ("PSD indexe sans palette", hdr(1, 2, 2, 8, 2, 0, bytes(4))),
        ("PSD brut tronque", hdr(3, 10, 10, 8, 3, 0, bytes(50))),
        ("PSD sections tronquees", psd_base[:1000]),
        ("PSD RLE tronque", psd_base[:-100]),
        ("PSD ZIP en-tete zlib faux",
         hdr(3, 2, 2, 8, 3, 2, b"\x00\x00" + bytes(20))),
        ("PSD ZIP tronque",
         hdr(3, 20, 20, 8, 3, 2, zlib.compress(bytes(1200))[:10])),
        ("PSD >64Mpx", hdr(3, 9000, 9000, 8, 3, 0)),
        ("PSD ZIP plafond 512Mio", hdr(9, 8000, 8000, 8, 3, 2)),
    ]
    # compteur RLE au-dela du fichier
    d = bytearray(psd_bytes(4, 2, 3, 8, 3, 1,
                            rows8(4, 2, 3, lambda c, x, y: x)))
    struct.pack_into(">H", d, 38, 0xFFFF)  # premier compteur (apres comp)
    psd_rejects.append(("PSD compteur RLE hors fichier", bytes(d)))
    for name, data in psd_rejects:
        got = run_asm("d", data, "rej.psd")
        check(name + " refuse", got and got[0][0] == 0,
              "detail=%d" % (got[0][5] if got else -1))

    # ---- retours 2/3 et budget via guard
    img3 = open(os.path.join(FILES, "Image3.pcx"), "rb").read()
    rc, out = guard("c", img3, 1024, 1 << 20)
    check("PCX outCap petit -> rc2 detail16",
          rc == 0 and "rc=2" in out and "detail=6160" in out, out)
    rc, out = guard("c", img3, 1 << 22, 1343)
    check("PCX workCap 1343 -> rc3 workNeeded=1344",
          rc == 0 and "rc=3" in out and "workNeeded=1344" in out, out)
    rc, out = guard("c", img3, 1 << 22, 1344)
    check("PCX workCap exact 1344 -> rc1", rc == 0 and "rc=1" in out, out)
    rc, out = guard("d", psd_base, 1024, 1 << 20)
    check("PSD outCap petit -> rc2", rc == 0 and "rc=2" in out, out)
    rc, out = guard("d", psd_base, 1 << 23, 16221)
    check("PSD workCap 16221 -> rc3 workNeeded=16222",
          rc == 0 and "rc=3" in out and "workNeeded=16222" in out, out)
    rc, out = guard("d", psd_base, 1 << 23, 16222)
    check("PSD workCap exact 16222 -> rc1", rc == 0 and "rc=1" in out, out)
    rc, out = guard("c", img3, 1 << 22, 1 << 20, 1000)
    check("PCX budget 1000 -> rc0 detail33",
          rc == 0 and "rc=0" in out and "detail=6177" in out, out)
    rc, out = guard("d", psd_base, 1 << 23, 1 << 20, 1000)
    check("PSD budget 1000 -> rc0 detail33",
          rc == 0 and "rc=0" in out and "detail=17302305" in out, out)
    # budget milieu de decodage (apres l'en-tete, pendant les lignes)
    rc, out = guard("d", psd_base, 1 << 23, 1 << 20, 200000)
    check("PSD budget 200000 -> rc0 detail33",
          rc == 0 and "rc=0" in out and "detail=17302305" in out, out)

    # ---- fuzz guard : mutations + troncatures, aucun crash/timeout
    crashes = 0
    total = 0
    for mode, seed in seeds:
        variants = []
        for cut in (0, 1, 5, 12, 26, 30, 64, 100, 128, 129, 500,
                    len(seed) // 3, len(seed) // 2, len(seed) - 1):
            if 0 <= cut < len(seed):
                variants.append(seed[:cut])
        for _ in range(90):
            d = bytearray(seed)
            for _ in range(rnd.randrange(1, 9)):
                d[rnd.randrange(len(d))] = rnd.randrange(256)
            variants.append(bytes(d))
        for _ in range(40):
            d = bytearray(seed)
            pos = rnd.randrange(min(80, len(d) - 4))
            struct.pack_into("<I", d, pos, rnd.choice(
                [0, 1, 0xFFFFFFFF, 0x7FFFFFFF, len(d), len(d) + 1,
                 rnd.randrange(1 << 31)]))
            variants.append(bytes(d))
            d = bytearray(seed)
            pos = rnd.randrange(min(80, len(d) - 4))
            struct.pack_into(">I", d, pos, rnd.choice(
                [0, 1, 0xFFFFFFFF, 0x7FFFFFFF, len(d), len(d) + 1,
                 rnd.randrange(1 << 31)]))
            variants.append(bytes(d))
        for v in variants:
            total += 1
            try:
                rc, out = guard(mode, v)
                if rc != 0:
                    crashes += 1
                    print("  crash mode=%s rc=%s %s" % (mode, rc, out))
            except subprocess.TimeoutExpired:
                crashes += 1
                print("  timeout mode=%s" % mode)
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
