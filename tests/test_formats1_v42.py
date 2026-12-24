#!/usr/bin/env python3
"""Preuves formats1 (formats1.inc, v42) : Netpbm P1-P7, XBM, XPM/PICON,
WBMP, RAS Sun, SGI RGB, XWD X11, decodeur unique DecodeFormats1Native
dispatch par signature/contenu, detail = 50 | contexte<<8.

Reference Pillow (pixel-exact exige, MAE/max imprimes) pour le corpus de
Jerome quand Pillow sait lire (SGI, RAS, PNM, PGM, PBM) ; divergence
Pillow XBM mesuree (Pillow inverse : bit 1 = blanc, alors que le corpus
XBM/PBM/WBMP du meme visuel prouve 1 = noir cote XBM/PBM, 1 = blanc
cote WBMP). Reference Python independante ecrite depuis les specs pour
XWD/XPM/WBMP/PAM/PICON du corpus et toutes les variantes synthetiques
(maxval 1..65535, PAM alpha, cpp 1-4, noms X11, RAS RLE/colormap,
SGI RLE 8/16 bits, XWD masques/colormap/XY/xoffset...), attendus
construits depuis les pixels connus. Harnais ELF reel
(tests/harness_formats1.asm) + harnais guard C genere en /tmp (pages
PROT_NONE apres fichier/pixels/work, meme objet asm -DGUARD_LIB) :
retours 2/3/4, budget 33, fuzz mutations et troncatures avec timeout,
aucun crash accepte.

Usage : python3 tests/test_formats1_v42.py
"""
import hashlib
import io
import os
import random
import re
import shutil
import struct
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FILES = os.environ.get("NAV_CORPUS", os.path.join(os.path.dirname(os.path.abspath(__file__)), "corpus-local"))
TMP = "/tmp/formats1-test"
FAILS = []
NASM = os.environ.get("NASM", "nasm")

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
extern __attribute__((ms_abi)) int DecodeFormats1Native(
    const uint8_t*, uint64_t, uint32_t, Info*);

extern int f1_check_regs(const uint8_t*, uint64_t, uint32_t, Info*);
/* Appelle le decodeur en convention Win64 avec des sentinelles dans
   tous les registres callee-saved (rbx, rdi, rsi, r12-r15) ;
   retourne -99 si l'un d'eux est ecrase. */
__asm__(
".text\n"
".globl f1_check_regs\n"
"f1_check_regs:\n"
" push %rbx\n push %r12\n push %r13\n push %r14\n push %r15\n"
" push %rdi\n push %rsi\n"
" mov %rcx, %r9\n mov %rdx, %r8\n mov %rsi, %rdx\n mov %rdi, %rcx\n"
" movabs $0x1122334455667788, %rbx\n"
" movabs $0x2233445566778899, %r12\n"
" movabs $0x33445566778899aa, %r13\n"
" movabs $0x445566778899aabb, %r14\n"
" movabs $0x5566778899aabbcc, %r15\n"
" movabs $0x66778899aabbccdd, %rdi\n"
" movabs $0x778899aabbccddee, %rsi\n"
" sub $32, %rsp\n"
" call DecodeFormats1Native\n"
" add $32, %rsp\n"
" mov %eax, %r10d\n"
" movabs $0x1122334455667788, %rax\n cmp %rax, %rbx\n jne .Lbad\n"
" movabs $0x2233445566778899, %rax\n cmp %rax, %r12\n jne .Lbad\n"
" movabs $0x33445566778899aa, %rax\n cmp %rax, %r13\n jne .Lbad\n"
" movabs $0x445566778899aabb, %rax\n cmp %rax, %r14\n jne .Lbad\n"
" movabs $0x5566778899aabbcc, %rax\n cmp %rax, %r15\n jne .Lbad\n"
" movabs $0x66778899aabbccdd, %rax\n cmp %rax, %rdi\n jne .Lbad\n"
" movabs $0x778899aabbccddee, %rax\n cmp %rax, %rsi\n jne .Lbad\n"
" mov %r10d, %eax\n jmp .Ldone\n"
".Lbad:\n mov $-99, %eax\n"
".Ldone:\n"
" pop %rsi\n pop %rdi\n pop %r15\n pop %r14\n pop %r13\n"
" pop %r12\n pop %rbx\n"
" ret\n");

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
    if (argc < 3) { fprintf(stderr, "usage f fichier [outCap] [workCap] [budget]\n"); return 2; }
    FILE *f = fopen(argv[2], "rb");
    if (!f) { perror("fopen"); return 2; }
    fseek(f, 0, SEEK_END); long len = ftell(f); fseek(f, 0, SEEK_SET);
    if (len < 0) len = 0;
    uint8_t *buf = guard_alloc(len > 0 ? len : 1, len > 0 ? len : 0);
    if (len > 0 && fread(buf, 1, len, f) != (size_t)len) return 2;
    fclose(f);
    size_t pixCap = argc > 3 ? strtoull(argv[3], NULL, 10) : (8u << 20);
    size_t workCap = argc > 4 ? strtoull(argv[4], NULL, 10) : (8u << 20);
    uint8_t *pix = guard_alloc(pixCap ? pixCap : 1, pixCap);
    uint8_t *work = guard_alloc(workCap ? workCap : 1, workCap);
    Info info; memset(&info, 0, sizeof(info));
    info.outPtr = pix; info.outCap = pixCap;
    info.workPtr = work; info.workSize = workCap;
    if (argc > 5) info.budget = strtoll(argv[5], NULL, 10);
    int rc = f1_check_regs(buf, len, 160, &info);
    printf("rc=%d src=%ux%u out=%ux%u detail=%u fmt=%c workNeeded=%llu budget=%lld\n",
           rc, info.srcW, info.srcH, info.outW, info.outH, info.detail,
           info.fmt ? (char)info.fmt : '-',
           (unsigned long long)info.workNeeded, (long long)info.budget);
    return (rc >= 0 && rc <= 4) ? 0 : 1;
}
"""


def check(name, cond, detail=""):
    print(("OK   " if cond else "ECHEC") + " " + name +
          (" " + detail if detail else ""))
    if not cond:
        FAILS.append(name)


def build():
    os.makedirs(TMP, exist_ok=True)
    subprocess.run([NASM, "-f", "elf64", "-i", ROOT + "/",
                    "tests/harness_formats1.asm", "-o", TMP + "/hf.o"],
                   cwd=ROOT, check=True)
    subprocess.run(["ld", TMP + "/hf.o", "-o", TMP + "/harness"],
                   check=True)
    subprocess.run([NASM, "-f", "elf64", "-DGUARD_LIB", "-i", ROOT + "/",
                    "tests/harness_formats1.asm", "-o", TMP + "/hflib.o"],
                   cwd=ROOT, check=True)
    with open(TMP + "/guard.c", "w") as f:
        f.write(GUARD_C)
    subprocess.run(["gcc", "-O2", TMP + "/guard.c", TMP + "/hflib.o",
                    "-o", TMP + "/guard"], check=True, capture_output=True)


def run_asm(data, name="x.bin"):
    path = os.path.join(TMP, name)
    with open(path, "wb") as f:
        f.write(data)
    out = path + ".out"
    p = subprocess.run([TMP + "/harness", "f", path, out, "160"],
                       capture_output=True, timeout=20)
    if p.returncode != 0:
        return None
    d = open(out, "rb").read()
    hdr = struct.unpack("<10q", d[:80])
    # (rc,srcW,srcH,outW,outH,detail,fmt,workNeeded,scale,budget)
    return hdr, d[80:]


def guard(data, *args):
    path = os.path.join(TMP, "g.bin")
    with open(path, "wb") as f:
        f.write(data)
    p = subprocess.run([TMP + "/guard", "f", path] +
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


def scale(v, maxval):
    v = min(v, maxval)
    if maxval == 255:
        return v
    if maxval == 1:
        return v * 255
    return (v * 255 + maxval // 2) // maxval


def bgra(r, g, b, a=255):
    return bytes([b, g, r, a])


def gray(v, a=255):
    return bgra(v, v, v, a)


def expect(name, data, w, h, pixels, ctx):
    """Decode asm, exige rc=1, dims, detail=50|ctx<<8, pixels exacts."""
    r = run_asm(data)
    if r is None:
        check(name, False, "harnais en echec")
        return None
    hdr, pix = r
    mae, mx = (mae_max(pix, pixels) if len(pix) == len(pixels)
               else (float("nan"), -1))
    ok = (hdr[0] == 1 and hdr[1] == w and hdr[2] == h and
          hdr[3] == w and hdr[4] == h and hdr[5] == 50 + (ctx << 8) and
          pix == pixels)
    check(name, ok,
          f"rc={hdr[0]} {hdr[1]}x{hdr[2]} detail={hdr[5]} "
          f"mae={mae:.4f} max={mx} sha={sha(pix)}/{sha(pixels)}")
    return pix


# ------------------------------------------------- references independantes
X11 = {  # noms du picon corpus, valeurs X11 rgb.txt
    "black": (0, 0, 0), "darkslategray": (47, 79, 79),
    "firebrick": (178, 34, 34), "red": (255, 0, 0),
    "sienna": (160, 82, 45), "tomato": (255, 99, 71),
    "green": (0, 255, 0), "limegreen": (50, 205, 50),
    "seagreen": (46, 139, 87), "orange": (255, 165, 0),
    "peru": (205, 133, 63), "gold": (255, 215, 0),
    "yellow": (255, 255, 0), "navy": (0, 0, 128), "blue": (0, 0, 255),
    "magenta": (255, 0, 255), "slategray": (112, 128, 144),
    "dodgerblue": (30, 144, 255), "cyan": (0, 255, 255),
    "tan": (210, 180, 140), "palegreen": (152, 251, 152),
    "wheat": (245, 222, 179), "violet": (238, 130, 238),
    "skyblue": (135, 206, 235), "gainsboro": (220, 220, 220),
    "lemonchiffon": (255, 250, 205), "lavender": (230, 230, 250),
    "white": (255, 255, 255),
}


def ref_xpm(data):
    strings = re.findall(rb'"((?:[^"\\]|\\.)*)"', data, re.S)
    strings = [s.replace(b'\\"', b'"').replace(b"\\\\", b"\\")
               for s in strings]
    w, h, ncolors, cpp = [int(x) for x in strings[0].split()[:4]]
    pal = {}
    for s in strings[1:1 + ncolors]:
        key = s[:cpp]
        toks = s[cpp:].split()
        val = None
        for i, t in enumerate(toks):
            if t == b"c":
                val = toks[i + 1]
        assert val is not None, s
        if val == b"None":
            pal[key] = bgra(0, 0, 0, 0)
        elif val.startswith(b"#"):
            hx = val[1:].decode()
            d = len(hx) // 3
            comps = [scale(int(hx[i * d:(i + 1) * d], 16), (1 << (4 * d)) - 1)
                     for i in range(3)]
            pal[key] = bgra(*comps)
        else:
            pal[key] = bgra(*X11[val.decode().lower()])
    out = bytearray()
    for y in range(h):
        row = strings[1 + ncolors + y]
        for x in range(w):
            out += pal[row[x * cpp:(x + 1) * cpp]]
    return w, h, bytes(out)


def ref_wbmp(data):
    pos = 0

    def varint():
        nonlocal pos
        v = 0
        while True:
            b = data[pos]
            pos += 1
            v = (v << 7) | (b & 0x7F)
            if not b & 0x80:
                return v
    assert varint() == 0 and data[pos] == 0
    pos += 1
    w, h = varint(), varint()
    stride = (w + 7) // 8
    out = bytearray()
    for y in range(h):
        for x in range(w):
            bit = (data[pos + y * stride + x // 8] >> (7 - x % 8)) & 1
            out += gray(255 if bit else 0)
    return w, h, bytes(out)


def ref_xwd(data):
    f = struct.unpack(">25I", data[:100])
    (hdrsize, ver, fmt, depth, w, h, xoff, byteorder, unit, bitorder,
     pad, bpp, bpl, visual, rmask, gmask, bmask) = f[:17]
    ncolors = f[19]
    assert fmt == 2
    pos = hdrsize + ncolors * 12
    out = bytearray()
    for y in range(h):
        for x in range(w):
            off = pos + y * bpl + (xoff + x) * (bpp // 8)
            chunk = data[off:off + bpp // 8]
            val = int.from_bytes(chunk, "big" if byteorder else "little")
            comps = []
            for mask in (rmask, gmask, bmask):
                shift = (mask & -mask).bit_length() - 1
                mx = mask >> shift
                comps.append(scale((val & mask) >> shift, mx))
            out += bgra(*comps)
    return w, h, bytes(out)


def ref_pam(data):
    head, _, raster = data.partition(b"ENDHDR\n")
    kv = {}
    tupl = None
    for line in head.decode().splitlines()[1:]:
        parts = line.split()
        if len(parts) == 2:
            if parts[0] == "TUPLTYPE":
                tupl = parts[1]
            else:
                kv[parts[0]] = int(parts[1])
    w, h, depth, maxval = kv["WIDTH"], kv["HEIGHT"], kv["DEPTH"], kv["MAXVAL"]
    bps = 2 if maxval > 255 else 1
    out = bytearray()
    for i in range(w * h):
        s = []
        for c in range(depth):
            off = (i * depth + c) * bps
            v = int.from_bytes(raster[off:off + bps], "big")
            s.append(scale(v, maxval))
        if depth == 1:
            out += gray(s[0])
        elif depth == 2:
            out += gray(s[0], s[1])
        elif depth == 3:
            out += bgra(s[0], s[1], s[2])
        else:
            out += bgra(s[0], s[1], s[2], s[3])
    return w, h, bytes(out)


# ------------------------------------------------------------------- corpus
def corpus():
    cases = [  # ext, ctx, reference: pillow / python / divergence xbm
        ("xwd", 13, "python"), ("xpm", 9, "python"),
        ("xbm", 8, "xbm"), ("wbmp", 10, "python"),
        ("sgi", 12, "pillow"), ("ras", 11, "pillow"),
        ("pnm", 6, "pillow"), ("picon", 9, "python"),
        ("pgm", 5, "pillow"), ("pbm", 4, "pillow"),
        ("pam", 7, "python"),
    ]
    pix_by_ext = {}
    for ext, ctx, ref in cases:
        data = open(os.path.join(FILES, f"sample_640_426.{ext}"),
                    "rb").read()
        r = run_asm(data, f"corpus.{ext}")
        hdr, pix = r
        pix_by_ext[ext] = pix
        if ref == "pillow":
            w, h, want = pillow_bgra(data)
        elif ext in ("xpm", "picon"):
            w, h, want = ref_xpm(data)
        elif ext == "wbmp":
            w, h, want = ref_wbmp(data)
        elif ext == "xwd":
            w, h, want = ref_xwd(data)
        elif ext == "pam":
            w, h, want = ref_pam(data)
        else:  # xbm, traite ci-dessous
            w = h = 0
            want = b"" 
        if ref == "xbm":
            # Pillow inverse XBM ; attendu = inverse de Pillow (alpha garde)
            w, h, pil = pillow_bgra(data)
            want = bytes((255 - c) if i % 4 != 3 else c
                         for i, c in enumerate(pil))
            mae, mx = mae_max(pix, pil)
            print(f"     divergence Pillow XBM mesuree : mae={mae:.2f} "
                  f"max={mx} (inversion connue)")
        mae, mx = mae_max(pix, want)
        check(f"corpus {ext} vs {ref}", hdr[0] == 1 and
              hdr[1] == w and hdr[2] == h and
              hdr[5] == 50 + (ctx << 8) and pix == want,
              f"rc={hdr[0]} {w}x{h} detail={hdr[5]} mae={mae:.4f} "
              f"max={mx} sha={sha(pix)}")
    # coherence inter-formats du meme visuel
    check("corpus RGB xwd=sgi=ras=pnm=pam",
          len({sha(pix_by_ext[e]) for e in
               ("xwd", "sgi", "ras", "pnm", "pam")}) == 1)
    check("corpus mono xbm=wbmp=pbm",
          len({sha(pix_by_ext[e]) for e in ("xbm", "wbmp", "pbm")}) == 1)
    data = open(os.path.join(FILES, "sample_1280_853.pbm"), "rb").read()
    hdr, pix = run_asm(data, "corpus1280.pbm")
    w, h, want = pillow_bgra(data)
    check("corpus 1280x853 pbm vs pillow",
          hdr[0] == 1 and pix == want, f"{w}x{h} sha={sha(pix)}")


# ------------------------------------------------------------- synthetiques
def netpbm_cases():
    # P1 ASCII, commentaires, bits colles et separes, 1=noir
    bits = [[1, 0, 1, 0, 0], [0, 1, 1, 0, 1]]
    data = b"P1\n# commentaire\n5 2\n10100\n0 1 1 0 1\n"
    want = b"".join(gray(0 if b else 255) for row in bits for b in row)
    expect("P1 ascii", data, 5, 2, want, 1)
    # P2 maxval 15 et 65535
    vals = [0, 7, 15, 3, 15, 0]
    data = b"P2 3 2 15\n" + b" ".join(str(v).encode() for v in vals)
    expect("P2 maxval15", data, 3, 2,
           b"".join(gray(scale(v, 15)) for v in vals), 2)
    vals = [0, 32768, 65535, 12345]
    data = b"P2\n2 2\n65535\n" + b" ".join(str(v).encode() for v in vals)
    expect("P2 maxval65535", data, 2, 2,
           b"".join(gray(scale(v, 65535)) for v in vals), 2)
    # P3 maxval 100
    px = [(100, 0, 50), (25, 75, 100)]
    data = b"P3 2 1 100\n" + b" ".join(
        str(c).encode() for p in px for c in p)
    expect("P3 maxval100", data, 2, 1,
           b"".join(bgra(*[scale(c, 100) for c in p]) for p in px), 3)
    # P4 brut largeur impaire
    w, h = 13, 3
    bits = [[(x * y + x) % 3 == 0 for x in range(w)] for y in range(h)]
    raster = bytearray()
    for row in bits:
        for i in range(0, w, 8):
            byte = 0
            for j, b in enumerate(row[i:i + 8]):
                byte |= (1 if b else 0) << (7 - j)
            raster.append(byte)
    expect("P4 brut 13x3", b"P4\n13 3\n" + bytes(raster), w, h,
           b"".join(gray(0 if b else 255) for row in bits for b in row), 4)
    # P5 maxval 255 / 1 / 65535 (2 octets BE)
    vals = [0, 128, 255, 64]
    expect("P5 maxval255", b"P5 2 2 255\n" + bytes(vals), 2, 2,
           b"".join(gray(v) for v in vals), 5)
    expect("P5 maxval1", b"P5 4 1 1\n" + bytes([0, 1, 1, 0]), 4, 1,
           b"".join(gray(v * 255) for v in [0, 1, 1, 0]), 5)
    vals = [0, 0x8000, 0xFFFF, 0x1234]
    expect("P5 16 bits", b"P5 2 2 65535\n" +
           b"".join(struct.pack(">H", v) for v in vals), 2, 2,
           b"".join(gray(scale(v, 65535)) for v in vals), 5)
    # separateur CRLF et commentaire avant saut de ligne
    expect("P5 CRLF", b"P5\r\n2 1\r\n255\r\n" + bytes([10, 20]), 2, 1,
           gray(10) + gray(20), 5)
    expect("P5 commentaire en-tete", b"P5 2 1 255 # gris\n" +
           bytes([10, 20]), 2, 1, gray(10) + gray(20), 5)
    # P6 maxval 255 et 16 bits
    px = [(255, 0, 0), (0, 255, 0), (0, 0, 255), (10, 20, 30)]
    expect("P6 maxval255", b"P6 2 2 255\n" +
           bytes(c for p in px for c in p), 2, 2,
           b"".join(bgra(*p) for p in px), 6)
    px16 = [(65535, 0, 32768), (1000, 2000, 3000)]
    expect("P6 16 bits", b"P6 2 1 65535\n" +
           b"".join(struct.pack(">H", c) for p in px16 for c in p), 2, 1,
           b"".join(bgra(*[scale(c, 65535) for c in p]) for p in px16), 6)
    # PAM toutes variantes TUPLTYPE + sans TUPLTYPE + 16 bits
    def pam(w, h, depth, maxval, tupl, samples, extra=b""):
        head = (f"P7\nWIDTH {w}\nHEIGHT {h}\nDEPTH {depth}\n"
                f"MAXVAL {maxval}\n").encode() + extra
        if tupl:
            head += f"TUPLTYPE {tupl}\n".encode()
        head += b"ENDHDR\n"
        if maxval > 255:
            raster = b"".join(struct.pack(">H", s) for s in samples)
        else:
            raster = bytes(samples)
        return head + raster
    expect("PAM RGB", pam(2, 1, 3, 255, "RGB", [255, 0, 0, 0, 0, 255]),
           2, 1, bgra(255, 0, 0) + bgra(0, 0, 255), 7)
    expect("PAM RGB_ALPHA", pam(1, 1, 4, 255, "RGB_ALPHA", [10, 20, 30, 40]),
           1, 1, bgra(10, 20, 30, 40), 7)
    expect("PAM RGB+ALPHA combine",
           pam(1, 1, 4, 255, None, [10, 20, 30, 40],
               b"TUPLTYPE RGB\nTUPLTYPE ALPHA\n"),
           1, 1, bgra(10, 20, 30, 40), 7)
    expect("PAM GRAYSCALE", pam(2, 1, 1, 255, "GRAYSCALE", [0, 200]),
           2, 1, gray(0) + gray(200), 7)
    expect("PAM GRAYSCALE_ALPHA",
           pam(1, 1, 2, 255, "GRAYSCALE_ALPHA", [200, 90]),
           1, 1, gray(200, 90), 7)
    expect("PAM BLACKANDWHITE 0=noir 1=blanc",
           pam(2, 1, 1, 1, "BLACKANDWHITE", [0, 1]),
           2, 1, gray(0) + gray(255), 7)
    expect("PAM BLACKANDWHITE_ALPHA",
           pam(1, 1, 2, 1, "BLACKANDWHITE_ALPHA", [1, 0]),
           1, 1, gray(255, 0), 7)
    expect("PAM sans TUPLTYPE depth2", pam(1, 1, 2, 255, None, [77, 88]),
           1, 1, gray(77, 88), 7)
    expect("PAM 16 bits commentaire+cle inconnue",
           pam(1, 1, 3, 65535, "RGB", [65535, 32768, 0],
               b"# commentaire\nX-CUSTOM quelque chose\n"),
           1, 1, bgra(255, scale(32768, 65535), 0), 7)

    # valeur ASCII > maxval bornee, raster brut commencant par '#'
    expect("P2 valeur>maxval bornee", b"P2 2 1 15\n999 0\n", 2, 1,
           gray(255) + gray(0), 2)
    expect("P5 raster premier octet #",
           b"P5 2 1 255\n" + bytes([35, 36]), 2, 1,
           gray(35) + gray(36), 5)
    expect("P6 commentaires entre jetons",
           b"P6 # rgb\n1 1 # px\n255\n" + bytes([1, 2, 3]), 1, 1,
           bgra(1, 2, 3), 6)
    # Pillow synthetique P2/P3/P5/P6 maxval 255
    for name, data in [
            ("P2 pillow", b"P2 2 1 255\n10 200\n"),
            ("P3 pillow", b"P3 1 1 255\n10 20 30\n"),
            ("P6 pillow", b"P6 1 1 255\n10 20 30")]:
        hdr, pix = run_asm(data)
        w, h, want = pillow_bgra(data)
        check(name, pix == want, f"sha={sha(pix)}")


def xbm_cases():
    w, h = 13, 3
    bits = [[(x + y) % 2 == 0 for x in range(w)] for y in range(h)]
    vals = []
    for row in bits:
        for i in range(0, w, 8):
            byte = 0
            for j, b in enumerate(row[i:i + 8]):
                byte |= (1 if b else 0) << j  # LSB d'abord
            vals.append(byte)
    body = ", ".join(
        (f"0x{v:02x}" if i % 2 == 0 else str(v))
        for i, v in enumerate(vals))
    data = (f"#define img_width {w}\n#define img_height {h}\n"
            f"#define img_x_hot 1\n#define img_y_hot 2\n"
            f"static unsigned char img_bits[] = {{\n"
            f"/* valeurs */ {body} }};\n").encode()
    expect("XBM 13x3 hex+decimal+hotspot", data, w, h,
           b"".join(gray(0 if b else 255) for row in bits for b in row), 8)


def xpm_cases():
    # cpp1 : None, #RGB, nom, gray50, nom compose, #RRRGGGBBB,
    # cles echappees guillemet et backslash
    data = (b"/* XPM */\nstatic char *im[] = {\n"
            b'"8 1 8 1",\n'
            b'"  c None",\n'
            b'". c #F00",\n'
            b'"X c DarkSlateGray",\n'
            b'"o c gray50",\n'
            b'"O c dark slate gray",\n'
            b'"+ c #123456789",\n'
            b'"\\" c blue",\n'
            b'"\\\\ c yellow",\n'
            b'" .XoO+\\"\\\\"\n};\n')
    want = (bgra(0, 0, 0, 0) + bgra(255, 0, 0) + bgra(47, 79, 79) +
            gray(scale(50, 100)) + bgra(47, 79, 79) +
            bgra(scale(0x123, 0xFFF), scale(0x456, 0xFFF),
                 scale(0x789, 0xFFF)) +
            bgra(0, 0, 255) + bgra(255, 255, 0))
    expect("XPM cpp1 noms/None/hex/echappes", data, 8, 1, want, 9)
    # cpp2 : priorites m/g/g4/s/c
    data = (b"/* XPM */\nstatic char *im[] = {\n"
            b'"4 1 4 2",\n'
            b'"aa m black g white",\n'
            b'"bb s background c blue",\n'
            b'"cc g4 gray",\n'
            b'"dd c #00FF00 m black",\n'
            b'"aabbccdd"\n};\n')
    want = (gray(255) + bgra(0, 0, 255) + gray(190) + bgra(0, 255, 0))
    expect("XPM cpp2 priorites types", data, 4, 1, want, 9)
    # cpp3 et cpp4
    data = (b"static char *im[] = {\n"
            b'"2 1 2 3",\n"aaa c red",\n"bbb c #0000FF",\n'
            b'"aaabbb"\n};\n')
    expect("XPM cpp3 sans commentaire XPM", data, 2, 1,
           bgra(255, 0, 0) + bgra(0, 0, 255), 9)
    data = (b"/* XPM */\nstatic char *im[] = {\n"
            b'"2 1 2 4",\n"aaaa c #112233445566",\n"bbbb c white",\n'
            b'"aaaabbbb"\n};\n')
    expect("XPM cpp4 #RRRRGGGGBBBB", data, 2, 1,
           bgra(scale(0x1122, 0xFFFF), scale(0x3344, 0xFFFF),
                scale(0x5566, 0xFFFF)) + gray(255), 9)
    # 300 couleurs cpp2, pixels pseudo-aleatoires
    rng = random.Random(42)
    charset = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"
    keys = [charset[i // 62] + charset[i % 62] for i in range(300)]
    pal = [(rng.randrange(256), rng.randrange(256), rng.randrange(256))
           for _ in range(300)]
    w, h = 37, 11
    idx = [[rng.randrange(300) for _ in range(w)] for _ in range(h)]
    lines = ['/* XPM */', 'static char *im[] = {',
             f'"{w} {h} 300 2",']
    for k, (r, g, b) in zip(keys, pal):
        lines.append(f'"{k} c #{r:02X}{g:02X}{b:02X}",')
    for row in idx:
        lines.append('"' + "".join(keys[i] for i in row) + '",')
    lines.append("};")
    expect("XPM 300 couleurs", ("\n".join(lines)).encode(), w, h,
           b"".join(bgra(*pal[i]) for row in idx for i in row), 9)

    # nom inconnu et cle inconnue : echec propre
    hdr, _ = run_asm(b"/* XPM */\nstatic char *i[] = {\n"
                     b'"1 1 1 1",\n". c couleurinexistante",\n"."\n};\n')
    check("XPM nom inconnu rc0", hdr[0] == 0, f"detail={hdr[5]}")
    hdr, _ = run_asm(b"/* XPM */\nstatic char *i[] = {\n"
                     b'"2 1 1 1",\n". c red",\n".X"\n};\n')
    check("XPM cle ligne inconnue rc0", hdr[0] == 0)
    # cle dupliquee : la derniere definition gagne
    expect("XPM cle dupliquee",
           b"/* XPM */\nstatic char *i[] = {\n"
           b'"1 1 2 1",\n". c red",\n". c blue",\n"."\n};\n',
           1, 1, bgra(0, 0, 255), 9)


def wbmp_cases():
    def varint(v):
        groups = [v & 0x7F]
        v >>= 7
        while v:
            groups.append(v & 0x7F)
            v >>= 7
        groups.reverse()
        return bytes([g | (0x80 if i < len(groups) - 1 else 0)
                      for i, g in enumerate(groups)])
    for w, h in [(13, 3), (200, 2)]:
        bits = [[(x * 2 + y) % 3 == 0 for x in range(w)] for y in range(h)]
        raster = bytearray()
        for row in bits:
            for i in range(0, w, 8):
                byte = 0
                for j, b in enumerate(row[i:i + 8]):
                    byte |= (1 if b else 0) << (7 - j)
                raster.append(byte)
        data = b"\x00\x00" + varint(w) + varint(h) + bytes(raster)
        expect(f"WBMP {w}x{h} 1=blanc", data, w, h,
               b"".join(gray(255 if b else 0)
                        for row in bits for b in row), 10)


def ras_bytes(w, h, depth, rtype, maptype, cmap, raster):
    return (struct.pack(">8I", 0x59A66A95, w, h, depth, len(raster),
                        rtype, maptype, len(cmap)) + cmap + raster)


def ras_rle_encode(stream):
    out = bytearray()
    i = 0
    while i < len(stream):
        run = 1
        while i + run < len(stream) and stream[i + run] == stream[i] \
                and run < 256:
            run += 1
        if stream[i] == 0x80 and run == 1:
            out += b"\x80\x00"
            i += 1
        elif run >= 3:
            out += bytes([0x80, run - 1, stream[i]])
            i += run
        else:
            out.append(stream[i])
            i += 1
    return bytes(out)


def ras_cases():
    # depth1 brut, largeur impaire, pad 16 bits, bit1=noir
    w, h = 13, 2
    bits = [[(x + y) % 2 == 0 for x in range(w)] for y in range(h)]
    raster = bytearray()
    for row in bits:
        rowbytes = bytearray()
        for i in range(0, w, 8):
            byte = 0
            for j, b in enumerate(row[i:i + 8]):
                byte |= (1 if b else 0) << (7 - j)
            rowbytes.append(byte)
        while len(rowbytes) % 2:
            rowbytes.append(0)
        raster += rowbytes
    expect("RAS depth1", ras_bytes(w, h, 1, 1, 0, b"", bytes(raster)),
           w, h, b"".join(gray(0 if b else 255)
                          for row in bits for b in row), 11)
    # depth4 palette planaire type1
    pal = [(i * 16, 255 - i * 16, i * 8) for i in range(16)]
    cmap = (bytes(p[0] for p in pal) + bytes(p[1] for p in pal) +
            bytes(p[2] for p in pal))
    idx = [0, 1, 15, 7]
    raster = bytes([(idx[0] << 4) | idx[1], (idx[2] << 4) | idx[3]])
    expect("RAS depth4 palette", ras_bytes(4, 1, 4, 1, 1, cmap, raster),
           4, 1, b"".join(bgra(*pal[i]) for i in idx), 11)
    # depth8 palette type1, sans palette, palette type2 entrelacee
    pal = [(i, 255 - i, i // 2) for i in range(256)]
    cmap = (bytes(p[0] for p in pal) + bytes(p[1] for p in pal) +
            bytes(p[2] for p in pal))
    idx = [0, 10, 200, 255]
    expect("RAS depth8 palette planaire",
           ras_bytes(4, 1, 8, 1, 1, cmap, bytes(idx)), 4, 1,
           b"".join(bgra(*pal[i]) for i in idx), 11)
    expect("RAS depth8 sans palette gris",
           ras_bytes(4, 1, 8, 1, 0, b"", bytes(idx)), 4, 1,
           b"".join(gray(i) for i in idx), 11)
    cmap2 = bytes(c for p in pal for c in p)
    expect("RAS depth8 palette type2 entrelacee",
           ras_bytes(4, 1, 8, 1, 2, cmap2, bytes(idx)), 4, 1,
           b"".join(bgra(*pal[i]) for i in idx), 11)
    # depth24 type1 BGR / type3 RGB, depth32 X ignore
    px = [(255, 0, 0), (10, 20, 30)]
    expect("RAS 24 type1 BGR",
           ras_bytes(2, 1, 24, 1, 0, b"",
                     bytes(c for r, g, b in px for c in (b, g, r))),
           2, 1, b"".join(bgra(*p) for p in px), 11)
    expect("RAS 24 type3 RGB",
           ras_bytes(2, 1, 24, 3, 0, b"",
                     bytes(c for p in px for c in p)),
           2, 1, b"".join(bgra(*p) for p in px), 11)
    expect("RAS 32 type1 BGRX",
           ras_bytes(2, 1, 32, 1, 0, b"",
                     bytes(c for r, g, b in px for c in (b, g, r, 0))),
           2, 1, b"".join(bgra(*p) for p in px), 11)
    expect("RAS 32 type3 RGBX",
           ras_bytes(2, 1, 32, 3, 0, b"",
                     bytes(c for r, g, b in px for c in (r, g, b, 0))),
           2, 1, b"".join(bgra(*p) for p in px), 11)
    # RLE depth8 avec 0x80 litteral et repetitions, pad inclus
    stream = bytes([5, 5, 5, 5, 0x80, 9, 9, 9, 0])  # 8 px + pad
    expect("RAS RLE depth8",
           ras_bytes(8, 1, 8, 2, 0, b"", ras_rle_encode(stream)),
           8, 1, b"".join(gray(v) for v in stream[:8]), 11)
    # RLE depth24 type2 (ordre BGR)
    stream = bytes([0, 0, 255] * 4 + [30, 20, 10] * 2)
    expect("RAS RLE depth24",
           ras_bytes(6, 1, 24, 2, 0, b"", ras_rle_encode(stream)),
           6, 1, bgra(255, 0, 0) * 4 + bgra(10, 20, 30) * 2, 11)
    # Pillow synthetique RAS 24 type1
    data = ras_bytes(2, 1, 24, 1, 0, b"",
                     bytes(c for r, g, b in px for c in (b, g, r)))
    hdr, pix = run_asm(data)
    check("RAS pillow", pix == pillow_bgra(data)[2])


def sgi_header(storage, bpc, dim, w, h, z):
    return (struct.pack(">HBBHHHHII", 0x01DA, storage, bpc, dim, w, h, z,
                        0, 255 if bpc == 1 else 65535) +
            b"\x00" * 4 + b"\x00" * 80 + struct.pack(">I", 0) +
            b"\x00" * 404)


def sgi_raw(w, h, z, bpc, channels):
    """channels[c][y][x] en ordre image (y haut->bas) ; fichier bas->haut."""
    dim = 1 if h == 1 and z == 1 else (2 if z == 1 else 3)
    data = bytearray(sgi_header(0, bpc, dim, w, h, z))
    for c in range(z):
        for y in reversed(range(h)):
            for x in range(w):
                v = channels[c][y][x]
                data += bytes([v]) if bpc == 1 else struct.pack(">H", v)
    return bytes(data)


def sgi_rle_encode_row(vals, bpc):
    out = bytearray()
    i = 0
    while i < len(vals):
        run = 1
        while i + run < len(vals) and vals[i + run] == vals[i]:
            run += 1
        if run >= 3:
            n = min(run, 127 if bpc == 1 else 32767)
            if bpc == 1:
                out += bytes([n, vals[i]])
            else:
                out += struct.pack(">HH", n, vals[i])
            i += n
        else:
            start = i
            i += 1
            while i < len(vals) and i - start < (127 if bpc == 1 else 32767):
                r = 1
                while i + r < len(vals) and vals[i + r] == vals[i]:
                    r += 1
                if r >= 3:
                    break
                i += 1
            chunk = vals[start:i]
            if bpc == 1:
                out.append(0x80 | len(chunk))
                out += bytes(chunk)
            else:
                out += struct.pack(">H", 0x8000 | len(chunk))
                out += b"".join(struct.pack(">H", v) for v in chunk)
    out += b"\x00" if bpc == 1 else b"\x00\x00"
    return bytes(out)


def sgi_rle(w, h, z, bpc, channels):
    dim = 2 if z == 1 else 3
    rows = {}  # (c, ligne fichier) -> octets
    for c in range(z):
        for frow in range(h):
            y = h - 1 - frow
            rows[(c, frow)] = sgi_rle_encode_row(channels[c][y], bpc)
    tables = 512 + 8 * z * h
    starts, lengths, blob = [], [], bytearray()
    # ordre fichier : ligne par ligne, canaux ; tables indexees c*h+ligne
    offsets = {}
    for frow in range(h):
        for c in range(z):
            offsets[(c, frow)] = tables + len(blob)
            blob += rows[(c, frow)]
    for c in range(z):
        for frow in range(h):
            starts.append(offsets[(c, frow)])
            lengths.append(len(rows[(c, frow)]))
    return (sgi_header(1, bpc, dim, w, h, z) +
            struct.pack(f">{len(starts)}I", *starts) +
            struct.pack(f">{len(lengths)}I", *lengths) + bytes(blob))


def sgi_cases():
    # brut z=1,2,3,4 bpc1 ; origine bas-gauche verifiee (2 lignes)
    graych = [[[10, 20], [30, 40]]]
    expect("SGI brut gris", sgi_raw(2, 2, 1, 1, graych), 2, 2,
           b"".join(gray(v) for row in graych[0] for v in row), 12)
    expect("SGI brut gris+alpha",
           sgi_raw(2, 1, 2, 1, [[[100, 150]], [[255, 0]]]), 2, 1,
           gray(100, 255) + gray(150, 0), 12)
    rgb = [[[255, 0], [0, 10]], [[0, 255], [20, 30]],
           [[0, 0], [255, 40]]]
    want = (bgra(255, 0, 0) + bgra(0, 255, 0) +
            bgra(0, 20, 255) + bgra(10, 30, 40))
    expect("SGI brut RGB", sgi_raw(2, 2, 3, 1, rgb), 2, 2, want, 12)
    rgba = rgb + [[[255, 128], [64, 0]]]
    want = (bgra(255, 0, 0, 255) + bgra(0, 255, 0, 128) +
            bgra(0, 20, 255, 64) + bgra(10, 30, 40, 0))
    expect("SGI brut RGBA", sgi_raw(2, 2, 4, 1, rgba), 2, 2, want, 12)
    # brut 16 bits
    ch = [[[0, 32768], [65535, 12345]]]
    expect("SGI brut gris 16 bits", sgi_raw(2, 2, 1, 2, ch), 2, 2,
           b"".join(gray(scale(v, 65535)) for row in ch[0] for v in row),
           12)
    # dimension 1
    expect("SGI dimension1", sgi_raw(3, 1, 1, 1, [[[1, 2, 3]]]), 3, 1,
           gray(1) + gray(2) + gray(3), 12)
    # RLE RGB bpc1 avec repetitions et litteraux
    w, h = 10, 3
    channels = [[[((x // 4) * 60 + c * 30 + y * 7) % 256
                  for x in range(w)] for y in range(h)] for c in range(3)]
    want = b"".join(bgra(channels[0][y][x], channels[1][y][x],
                         channels[2][y][x])
                    for y in range(h) for x in range(w))
    expect("SGI RLE RGB", sgi_rle(w, h, 3, 1, channels), w, h, want, 12)
    # RLE gris 16 bits
    ch = [[[1000, 1000, 1000, 50000, 0, 65535]]]
    expect("SGI RLE gris 16 bits", sgi_rle(6, 1, 1, 2, ch), 6, 1,
           b"".join(gray(scale(v, 65535)) for v in ch[0][0]), 12)
    # RLE gris+alpha
    expect("SGI RLE gris+alpha",
           sgi_rle(3, 1, 2, 1, [[[10, 10, 10]], [[200, 100, 50]]]),
           3, 1, gray(10, 200) + gray(10, 100) + gray(10, 50), 12)
    # Pillow synthetique SGI brut RGB
    data = sgi_raw(2, 2, 3, 1, rgb)
    hdr, pix = run_asm(data)
    check("SGI pillow", pix == pillow_bgra(data)[2])


def xwd_bytes(fmt, depth, w, h, xoff, byteorder, unit, bitorder, pad,
              bpp, bpl, masks, cmap, raster, name=b""):
    hdr = struct.pack(
        ">25I", 100 + len(name), 7, fmt, depth, w, h, xoff, byteorder,
        unit, bitorder, pad, bpp, bpl, 5 if masks[0] else 3,
        masks[0], masks[1], masks[2], depth, 256, len(cmap),
        w, h, 0, 0, 0)
    cmapb = b"".join(struct.pack(">IHHHBx", pix, r, g, b, 7)
                     for pix, r, g, b in cmap)
    return hdr + name + cmapb + raster


def xwd_cases():
    # depth8 colormap, nom de fenetre present
    cmap = [(0, 0, 0, 0), (1, 65535, 0, 0), (2, 0, 32768, 65535),
            (200, 1000, 2000, 3000)]
    idx = [0, 1, 2, 200]
    pal = {p: bgra(scale(r, 65535), scale(g, 65535), scale(b, 65535))
           for p, r, g, b in cmap}
    data = xwd_bytes(2, 8, 4, 1, 0, 1, 32, 1, 32, 8, 4, (0, 0, 0),
                     cmap, bytes(idx), name=b"fenetre\x00")
    expect("XWD depth8 colormap", data, 4, 1,
           b"".join(pal[i] for i in idx), 13)
    # depth8 sans colormap : gris
    expect("XWD depth8 gris",
           xwd_bytes(2, 8, 3, 1, 0, 1, 32, 1, 32, 8, 3, (0, 0, 0), [],
                     bytes([0, 128, 255])),
           3, 1, gray(0) + gray(128) + gray(255), 13)
    # depth16 masques 565 MSB et LSB
    vals = [0xF800, 0x07E0, 0x001F, 0x8410]
    want = b"".join(bgra(scale((v >> 11) & 31, 31),
                         scale((v >> 5) & 63, 63), scale(v & 31, 31))
                    for v in vals)
    for order, endian in [(1, "big"), (0, "little")]:
        raster = b"".join(v.to_bytes(2, endian) for v in vals)
        expect(f"XWD depth16 565 byteorder={order}",
               xwd_bytes(2, 16, 4, 1, 0, order, 32, 1, 32, 16, 8,
                         (0xF800, 0x07E0, 0x001F), [], raster),
               4, 1, want, 13)
    # depth24 bpp24 MSB masques, bpp32 LSB masques
    px = [(255, 0, 0), (10, 20, 30)]
    raster = bytes(c for p in px for c in p)
    expect("XWD depth24 bpp24 MSB",
           xwd_bytes(2, 24, 2, 1, 0, 1, 32, 1, 32, 24, 6,
                     (0xFF0000, 0xFF00, 0xFF), [], raster),
           2, 1, b"".join(bgra(*p) for p in px), 13)
    raster = b"".join(bytes([b, g, r, 0]) for r, g, b in px)
    expect("XWD depth24 bpp32 LSB",
           xwd_bytes(2, 24, 2, 1, 0, 0, 32, 1, 32, 32, 8,
                     (0xFF0000, 0xFF00, 0xFF), [], raster),
           2, 1, b"".join(bgra(*p) for p in px), 13)
    # depth32 alpha octet fort, masques RGB
    raster = bytes([255, 10, 20, 30, 128, 40, 50, 60])
    expect("XWD depth32 alpha",
           xwd_bytes(2, 32, 2, 1, 0, 1, 32, 1, 32, 32, 8,
                     (0xFF0000, 0xFF00, 0xFF), [], raster),
           2, 1, bgra(10, 20, 30, 255) + bgra(40, 50, 60, 128), 13)
    # depth24 sans masques : BGR
    raster = bytes([30, 20, 10, 0, 60, 50, 40, 0])
    expect("XWD depth24 sans masques BGR",
           xwd_bytes(2, 24, 2, 1, 0, 0, 32, 1, 32, 32, 8,
                     (0, 0, 0), [], raster),
           2, 1, bgra(10, 20, 30) + bgra(40, 50, 60), 13)
    # xoffset ZPixmap depth8 colormap
    raster = bytes([9, 9, 9] + idx)
    expect("XWD xoffset=3",
           xwd_bytes(2, 8, 4, 1, 3, 1, 32, 1, 32, 8, 7, (0, 0, 0),
                     cmap, raster),
           4, 1, b"".join(pal[i] for i in idx), 13)

    def xy_encode(vals, w, h, depth, unit, bitorder, byteorder, pad,
                  xoff=0):
        """Plans du bit fort au faible ; stride aligne sur pad."""
        stride = ((xoff + w + pad - 1) // pad) * (pad // 8)
        out = bytearray()
        for plane in range(depth):
            bitpos_of_plane = depth - 1 - plane
            for y in range(h):
                row = bytearray(stride)
                for x in range(w):
                    bit = (vals[y][x] >> bitpos_of_plane) & 1
                    if not bit:
                        continue
                    p = xoff + x
                    u, within = divmod(p, unit)
                    shift = unit - 1 - within if bitorder else within
                    unitval = 1 << shift
                    base = u * (unit // 8)
                    chunk = unitval.to_bytes(
                        unit // 8, "big" if byteorder else "little")
                    for i, byte in enumerate(chunk):
                        row[base + i] |= byte
                out += row
        return bytes(out), stride

    # XYPixmap depth8 colormap, unit32 MSB et unit8 LSB
    vals = [[0, 1, 2, 200, 1, 2, 0, 200, 2, 1]]
    for unit, bitorder, byteorder in [(32, 1, 1), (8, 0, 0), (16, 1, 0)]:
        raster, stride = xy_encode(vals, 10, 1, 8, unit, bitorder,
                                   byteorder, 32)
        expect(f"XWD XYPixmap depth8 unit{unit} bitorder{bitorder}",
               xwd_bytes(1, 8, 10, 1, 0, byteorder, unit, bitorder, 32,
                         8, stride, (0, 0, 0), cmap, raster),
               10, 1, b"".join(pal[i] for i in vals[0]), 13)
    # XYBitmap depth1 colormap
    cmap1 = [(0, 65535, 65535, 65535), (1, 0, 0, 0)]
    vals = [[1, 0, 1, 1, 0, 0, 1, 0, 1]]
    raster, stride = xy_encode(vals, 9, 1, 1, 32, 1, 1, 32)
    expect("XWD XYBitmap depth1",
           xwd_bytes(0, 1, 9, 1, 0, 1, 32, 1, 32, 1, stride,
                     (0, 0, 0), cmap1, raster),
           9, 1, b"".join(gray(0 if v else 255) for v in vals[0]), 13)
    # XYPixmap depth24 masques
    vals = [[0xFF0000, 0x0A141E]]
    raster, stride = xy_encode(vals, 2, 1, 24, 32, 1, 1, 32)
    expect("XWD XYPixmap depth24 masques",
           xwd_bytes(1, 24, 2, 1, 0, 1, 32, 1, 32, 24, stride,
                     (0xFF0000, 0xFF00, 0xFF), [], raster),
           2, 1, bgra(255, 0, 0) + bgra(10, 20, 30), 13)

    # depth16 colormap (table 65536 entrees dans work)
    cmap16 = [(0, 0, 0, 0), (40000, 65535, 32768, 0)]
    raster = struct.pack(">HH", 0, 40000)
    expect("XWD depth16 colormap",
           xwd_bytes(2, 16, 2, 1, 0, 1, 32, 1, 32, 16, 4,
                     (0, 0, 0), cmap16, raster),
           2, 1, gray(0) + bgra(255, scale(32768, 65535), 0), 13)
    # XYPixmap avec xoffset
    vals = [[0, 1, 2, 200]]
    raster, stride = xy_encode(vals, 4, 1, 8, 32, 1, 1, 32, xoff=5)
    expect("XWD XYPixmap xoffset=5",
           xwd_bytes(1, 8, 4, 1, 5, 1, 32, 1, 32, 8, stride,
                     (0, 0, 0), cmap, raster),
           4, 1, b"".join(pal[i] for i in vals[0]), 13)


def caps_cases():
    pnm = open(os.path.join(FILES, "sample_640_426.pnm"), "rb").read()
    xpm = open(os.path.join(FILES, "sample_640_426.xpm"), "rb").read()
    rc, out = guard(pnm, 100)
    check("outCap insuffisant rc2 detail16+ctx6",
          rc == 0 and "rc=2" in out and
          f"detail={16 + (6 << 8)}" in out and "src=640x426" in out, out)
    rc, out = guard(xpm, 8 << 20, 1024)
    check("workCap insuffisant rc3 detail17+ctx9",
          rc == 0 and "rc=3" in out and
          f"detail={17 + (9 << 8)}" in out and
          "workNeeded=16384" in out, out)
    rc, out = guard(xpm, 8 << 20, 16384)
    check("workCap exact rc1", rc == 0 and "rc=1" in out, out)
    rc, out = guard(pnm, 8 << 20, 8 << 20, 10)
    check("budget minuscule rc0 detail33+ctx6",
          rc == 0 and "rc=0" in out and
          f"detail={33 + (6 << 8)}" in out, out)
    for name, data in [("inconnu texte", b"bonjour le monde\n"),
                       ("vide", b""),
                       ("P8 non Netpbm", b"P8\n2 2\n255\n1234"),
                       ("binaire aleatoire", bytes(range(256)))]:
        hdr, pix = run_asm(data)
        check(f"retour 4 {name}", hdr[0] == 4 and hdr[5] == 50,
              f"rc={hdr[0]} detail={hdr[5]}")
    # tronques : rc0, jamais de crash (guard)
    for ext in ["xwd", "xpm", "xbm", "wbmp", "sgi", "ras", "pnm",
                "picon", "pgm", "pbm", "pam"]:
        data = open(os.path.join(FILES, f"sample_640_426.{ext}"),
                    "rb").read()
        for cut in [len(data) // 2, 64]:
            rc, out = guard(data[:cut])
            check(f"tronque {ext} a {cut}", rc == 0 and
                  ("rc=0" in out or "rc=4" in out), out)
    # dimensions absurdes / >64Mpx
    hdr, _ = run_asm(b"P6\n100000 100000\n255\n")
    check("P6 10 Gpx refuse", hdr[0] == 0, f"rc={hdr[0]} detail={hdr[5]}")
    hdr, _ = run_asm(b"P6\n0 10\n255\n")
    check("P6 largeur 0 refuse", hdr[0] == 0)
    hdr, _ = run_asm(b"P6\n2 2\n0\n123456789012")
    check("P6 maxval 0 refuse", hdr[0] == 0)
    hdr, _ = run_asm(b"P6\n2 2\n65536\n123456789012")
    check("P6 maxval 65536 refuse", hdr[0] == 0)


def fuzz_cases():
    seeds = []
    for ext in ["xwd", "xpm", "xbm", "wbmp", "sgi", "ras", "pnm",
                "picon", "pgm", "pbm", "pam"]:
        seeds.append(open(os.path.join(
            FILES, f"sample_640_426.{ext}"), "rb").read())
    seeds += [
        b"P3 4 4 255\n" + b"10 20 30 " * 16,
        b"P7\nWIDTH 4\nHEIGHT 4\nDEPTH 4\nMAXVAL 255\n"
        b"TUPLTYPE RGB_ALPHA\nENDHDR\n" + bytes(range(64)),
        b"/* XPM */\nstatic char *i[] = {\n\"4 4 2 1\",\n"
        b"\". c red\",\n\"X c None\",\n\".X.X\",\n\"X.X.\",\n"
        b"\".X.X\",\n\"X.X.\"};\n",
        b"#define i_width 16\n#define i_height 4\n"
        b"static char i_bits[] = { 0x55, 0xaa, 0x55, 0xaa,"
        b" 0x55, 0xaa, 0x55, 0xaa };\n",
        ras_bytes(8, 4, 8, 2, 0, b"", ras_rle_encode(bytes(range(36)))),
        sgi_rle(8, 4, 3, 1, [[[x * 10 + y for x in range(8)]
                              for y in range(4)] for _ in range(3)]),
        xwd_bytes(2, 24, 8, 4, 0, 1, 32, 1, 32, 24, 24,
                  (0xFF0000, 0xFF00, 0xFF), [], bytes(range(96))),
        b"\x00\x00\x08\x04" + bytes([0x55, 0xAA] * 4),
    ]
    total = 0
    crashes = 0
    # troncatures systematiques
    for seed in seeds:
        cuts = {0, 1, 2, 3, 5, 8, 13, 21, 34, 55, 89, 144, 233, 377,
                610, 987, len(seed) // 3, len(seed) // 2,
                len(seed) - 1}
        for cut in sorted(c for c in cuts if 0 <= c < len(seed)):
            total += 1
            try:
                rc, out = guard(seed[:cut])
            except subprocess.TimeoutExpired:
                crashes += 1
                print(f"TIMEOUT troncature {cut}")
                continue
            if rc != 0:
                crashes += 1
                print(f"CRASH troncature {cut} rc={rc} {out}")
    # mutations aleatoires graine fixe
    rng = random.Random(20261224)
    for trial in range(900):
        seed = bytearray(rng.choice(seeds))
        for _ in range(rng.randrange(1, 9)):
            if seed:
                seed[rng.randrange(len(seed))] = rng.randrange(256)
        if rng.random() < 0.3 and seed:
            seed = seed[:rng.randrange(len(seed))]
        total += 1
        try:
            rc, out = guard(bytes(seed))
        except subprocess.TimeoutExpired:
            crashes += 1
            print(f"TIMEOUT mutation {trial}")
            continue
        if rc != 0:
            crashes += 1
            print(f"CRASH mutation {trial} rc={rc} {out}")
    check(f"fuzz guard {total} cas", crashes == 0,
          f"crashs/timeouts={crashes}")


def main():
    build()
    corpus()
    netpbm_cases()
    xbm_cases()
    xpm_cases()
    wbmp_cases()
    ras_cases()
    sgi_cases()
    xwd_cases()
    caps_cases()
    fuzz_cases()
    print()
    if FAILS:
        print(f"{len(FAILS)} ECHEC(S) : {FAILS}")
        return 1
    print("TOUT PASSE")
    return 0


if __name__ == "__main__":
    sys.exit(main())