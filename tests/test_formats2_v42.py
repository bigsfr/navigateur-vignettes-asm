#!/usr/bin/env python3
"""Preuves HDR/DDS/PCD/PES/MNG/PICT (formats2.inc, v42).

References Python independantes ecrites depuis les specs (Radiance
RGBE, DDS/BC1-5, PhotoYCC Kodak, PEC Brother, MNG->PNG, QuickDraw
PICT) + Pillow quand il sait lire (DDS DXT1 pixel-exact exige, PCD
Base MAE/max, MNG reconstruit en PNG pixel-exact). Corpus de Jerome :
sample_640_426.{hdr,dds,pcd,pict,mng} (le .dds est DXT1, pas DX10)
et sample1.pes (miniature PEC 48x38, 11 couleurs).
Synthetiques : HDR plat/RLE/ancien RLE/8 orientations/XYZE, DDS
BC1-5 + non compresse masques + DX10 (BC7/BC6H refus documente),
PCD Base/4 et Base/16 par troncature + orientation, PES synthetique,
MNG synthetique/JNG refuse, PICT packType 0/1/2/3/4, indexe
1/2/4/8, BitMap, v1, opcodes a sauter, refus propres.
Harnais ELF reel (tests/harness_formats2.asm) + harnais guard C
genere en /tmp (pages PROT_NONE apres fichier/pixels/work, meme
objet asm -DGUARD_LIB) : retours 2/3/4, budget 33, preservation
rbx/r12-r15 (wrapper asm genere), fuzz mutations/troncatures avec
timeout, aucun crash accepte.

Usage : python3 tests/test_formats2_v42.py
"""
import io
import os
import random
import shutil
import struct
import subprocess
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FILES = os.environ.get("NAV_CORPUS", os.path.join(os.path.dirname(os.path.abspath(__file__)), "corpus-local"))
TMP = "/tmp/formats2-test"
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
extern int CheckPreserve(const uint8_t*, uint64_t, uint32_t, Info*);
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
    if (argc < 2) { fprintf(stderr, "usage fichier [outCap] [workCap] [budget]\n"); return 2; }
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror("fopen"); return 2; }
    fseek(f, 0, SEEK_END); long len = ftell(f); fseek(f, 0, SEEK_SET);
    if (len < 0) len = 0;
    uint8_t *buf = guard_alloc(len > 0 ? len : 1, len > 0 ? len : 0);
    if (len > 0 && fread(buf, 1, len, f) != (size_t)len) return 2;
    fclose(f);
    size_t pixCap = argc > 2 ? strtoull(argv[2], NULL, 10) : (64u << 20);
    size_t workCap = argc > 3 ? strtoull(argv[3], NULL, 10) : (64u << 20);
    uint8_t *pix = guard_alloc(pixCap ? pixCap : 1, pixCap);
    uint8_t *work = guard_alloc(workCap ? workCap : 1, workCap);
    Info info; memset(&info, 0, sizeof(info));
    info.outPtr = pix; info.outCap = pixCap;
    info.workPtr = work; info.workSize = workCap;
    if (argc > 4) info.budget = strtoll(argv[4], NULL, 10);
    int rc = CheckPreserve(buf, len, 160, &info);
    printf("rc=%d src=%ux%u out=%ux%u detail=%u fmt=%c workNeeded=%llu budget=%lld\n",
           rc, info.srcW, info.srcH, info.outW, info.outH, info.detail,
           info.fmt ? (char)info.fmt : '-',
           (unsigned long long)info.workNeeded, (long long)info.budget);
    return (rc >= 0 && rc <= 4) ? 0 : 1;
}
"""

WRAPPER_ASM = r"""
BITS 64
default rel
section .text
global CheckPreserve
extern DecodeFormats2Native
; SysV (rdi=buf,rsi=len,edx=thumb,rcx=info) -> Win64, sentinelles
; rbx,r12-r15 ; retour rc, ou rc+100 si un registre est ecrase.
CheckPreserve:
    push rbx
    push r12
    push r13
    push r14
    push r15
    mov r9,rcx
    mov r8d,edx
    mov rdx,rsi
    mov rcx,rdi
    mov rbx,0x1111111111111111
    mov r12,0x2222222222222222
    mov r13,0x3333333333333333
    mov r14,0x4444444444444444
    mov r15,0x5555555555555555
    sub rsp,32
    call DecodeFormats2Native
    add rsp,32
    mov ecx,eax
    mov rax,0x1111111111111111
    cmp rbx,rax
    jne .bad
    mov rax,0x2222222222222222
    cmp r12,rax
    jne .bad
    mov rax,0x3333333333333333
    cmp r13,rax
    jne .bad
    mov rax,0x4444444444444444
    cmp r14,rax
    jne .bad
    mov rax,0x5555555555555555
    cmp r15,rax
    jne .bad
    mov eax,ecx
    jmp .out
.bad:
    lea eax,[rcx+100]
.out:
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    ret
"""


def check(name, cond, detail=""):
    print(("OK   " if cond else "ECHEC") + " " + name +
          (" " + detail if detail else ""))
    if not cond:
        FAILS.append(name)


def build():
    os.makedirs(TMP, exist_ok=True)
    subprocess.run([NASM, "-f", "elf64", "-i", ROOT + "/",
                    "tests/harness_formats2.asm", "-o", TMP + "/h.o"],
                   cwd=ROOT, check=True)
    subprocess.run(["ld", TMP + "/h.o", "-o", TMP + "/harness"],
                   check=True)
    subprocess.run([NASM, "-f", "elf64", "-DGUARD_LIB", "-i", ROOT + "/",
                    "tests/harness_formats2.asm", "-o", TMP + "/hlib.o"],
                   cwd=ROOT, check=True)
    with open(TMP + "/guard.c", "w") as f:
        f.write(GUARD_C)
    with open(TMP + "/wrapper.asm", "w") as f:
        f.write(WRAPPER_ASM)
    subprocess.run([NASM, "-f", "elf64", TMP + "/wrapper.asm",
                    "-o", TMP + "/wrapper.o"], check=True)
    subprocess.run(["gcc", "-O2", TMP + "/guard.c", TMP + "/hlib.o",
                    TMP + "/wrapper.o", "-o", TMP + "/guard"],
                   check=True, capture_output=True)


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
    p = subprocess.run([TMP + "/guard", path] + [str(a) for a in args],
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


def bgra_of(pixels):
    out = bytearray()
    for r, g, b, a in pixels:
        out += bytes([b, g, r, a])
    return bytes(out)


# ------------------------------------------------------------ reference HDR
def rgbe_conv(c, e):
    if c == 0 or e == 0:
        return 0
    s = e - 128
    if s >= 0:
        return min(255, c << s)
    k = -s
    if k > 8:
        return 0
    return (c + (1 << (k - 1))) >> k


def ref_hdr(data):
    assert data[:2] == b"#?"
    pos = 0
    while True:
        eol = data.index(b"\n", pos)
        line = data[pos:eol]
        pos = eol + 1
        if line in (b"", b"\r"):
            break
    eol = data.index(b"\n", pos)
    toks = data[pos:eol].split()
    pos = eol + 1
    (a_axis, a_sign, da) = (toks[0][1:2].decode(),
                            1 if toks[0][:1] == b"+" else -1,
                            int(toks[1]))
    (b_axis, b_sign, db) = (toks[2][1:2].decode(),
                            1 if toks[2][:1] == b"+" else -1,
                            int(toks[3]))
    w, h = (db, da) if a_axis == "Y" else (da, db)
    out = bytearray(w * h * 4)
    run_left, prev = 0, None
    for s in range(da):
        planes = None
        if 8 <= db <= 32767 and data[pos:pos + 2] == b"\x02\x02" \
                and data[pos + 2] < 0x80:
            assert ((data[pos + 2] << 8) | data[pos + 3]) == db
            pos += 4
            planes = []
            for _c in range(4):
                ch = bytearray()
                while len(ch) < db:
                    n = data[pos]
                    pos += 1
                    if n > 128:
                        ch += bytes([data[pos]]) * (n - 128)
                        pos += 1
                    else:
                        ch += data[pos:pos + n]
                        pos += n
                planes.append(bytes(ch))
            pixels = [(planes[0][i], planes[1][i], planes[2][i],
                       planes[3][i]) for i in range(db)]
        else:
            pixels = []
            while len(pixels) < db:
                if run_left:
                    run_left -= 1
                    pixels.append(prev)
                    continue
                px = tuple(data[pos:pos + 4])
                pos += 4
                if px[:3] == (1, 1, 1):
                    run_left = px[3] - 1
                    pixels.append(prev)
                else:
                    prev = px
                    pixels.append(px)
        for i, (r, g, b, e) in enumerate(pixels):
            cb = i if b_sign > 0 else db - 1 - i
            ca = s if a_sign < 0 else da - 1 - s
            x, y = (cb, ca) if a_axis == "Y" else (ca, cb)
            o = (y * w + x) * 4
            out[o:o + 4] = bytes([rgbe_conv(b, e), rgbe_conv(g, e),
                                  rgbe_conv(r, e), 255])
    return w, h, bytes(out)


# ------------------------------------------------------------ reference DDS
def expand565(v):
    r, g, b = (v >> 11) & 31, (v >> 5) & 63, v & 31
    return ((r << 3) | (r >> 2), (g << 2) | (g >> 4),
            (b << 3) | (b >> 2))


def bc_color_pal(block, force4):
    c0, c1 = struct.unpack("<HH", block[:4])
    cols = [expand565(c0) + (255,), expand565(c1) + (255,)]
    if force4 or c0 > c1:
        cols.append(tuple((2 * cols[0][i] + cols[1][i]) // 3
                          for i in range(3)) + (255,))
        cols.append(tuple((2 * cols[1][i] + cols[0][i]) // 3
                          for i in range(3)) + (255,))
    else:
        cols.append(tuple((cols[0][i] + cols[1][i]) // 2
                          for i in range(3)) + (255,))
        cols.append((0, 0, 0, 0))
    return cols


def bc4_vals(block):
    a0, a1 = block[0], block[1]
    if a0 > a1:
        return [a0, a1] + [((7 - i) * a0 + i * a1) // 7
                           for i in range(1, 7)]
    return [a0, a1] + [((5 - i) * a0 + i * a1) // 5
                       for i in range(1, 5)] + [0, 255]


def ref_dds_bc(data, w, h, kind, off):
    bs = 8 if kind in (1, 4) else 16
    out = bytearray(w * h * 4)
    for by in range((h + 3) // 4):
        for bx in range((w + 3) // 4):
            blk = data[off + (by * ((w + 3) // 4) + bx) * bs:
                       off + (by * ((w + 3) // 4) + bx + 1) * bs]
            if kind == 1:
                pal = bc_color_pal(blk, False)
                idx = struct.unpack("<I", blk[4:8])[0]
            elif kind == 2:
                pal = bc_color_pal(blk[8:], True)
                idx = struct.unpack("<I", blk[12:16])[0]
            elif kind == 3:
                pal = bc_color_pal(blk[8:], True)
                idx = struct.unpack("<I", blk[12:16])[0]
                alphas = bc4_vals(blk)
                aidx = int.from_bytes(blk[2:8], "little")
            elif kind == 4:
                alphas = bc4_vals(blk)
                aidx = int.from_bytes(blk[2:8], "little")
            elif kind == 5:
                alphas = bc4_vals(blk)
                aidx = int.from_bytes(blk[2:8], "little")
                alphas2 = bc4_vals(blk[8:])
                aidx2 = int.from_bytes(blk[10:16], "little")
            for i in range(16):
                x, y = bx * 4 + i % 4, by * 4 + i // 4
                if x >= w or y >= h:
                    continue
                o = (y * w + x) * 4
                if kind in (1, 2, 3):
                    r, g, b, a = pal[(idx >> (2 * i)) & 3]
                    if kind == 2:
                        nib = blk[i // 2]
                        a = ((nib >> 4) if i & 1 else (nib & 15)) * 17
                    if kind == 3:
                        a = alphas[(aidx >> (3 * i)) & 7]
                elif kind == 4:
                    v = alphas[(aidx >> (3 * i)) & 7]
                    r = g = b = v
                    a = 255
                else:
                    r = alphas[(aidx >> (3 * i)) & 7]
                    g = alphas2[(aidx2 >> (3 * i)) & 7]
                    b, a = 0, 255
                out[o:o + 4] = bytes([b, g, r, a])
    return bytes(out)


def mask_val(px, mask):
    if not mask:
        return 0
    shift = (mask & -mask).bit_length() - 1
    bits = bin(mask).count("1")
    v = (px & mask) >> shift
    if bits == 8:
        return v
    if bits < 8:
        return v * 255 // ((1 << bits) - 1)
    return v >> (bits - 8)


def make_dds(w, h, pf_flags, fourcc, bitcount, masks, payload,
             pitch=None, dx10=None):
    hdr = bytearray(128)
    hdr[0:4] = b"DDS "
    struct.pack_into("<I", hdr, 4, 124)
    flags = 0x1007 | (0x8 if pitch else 0)
    struct.pack_into("<I", hdr, 8, flags)
    struct.pack_into("<I", hdr, 12, h)
    struct.pack_into("<I", hdr, 16, w)
    struct.pack_into("<I", hdr, 20, pitch or 0)
    struct.pack_into("<I", hdr, 76, 32)
    struct.pack_into("<I", hdr, 80, pf_flags)
    hdr[84:88] = fourcc
    struct.pack_into("<I", hdr, 88, bitcount)
    for i, m in enumerate(masks):
        struct.pack_into("<I", hdr, 92 + 4 * i, m)
    struct.pack_into("<I", hdr, 108, 0x1000)
    if dx10 is not None:
        return bytes(hdr) + struct.pack("<5I", dx10, 3, 0, 1, 0) + payload
    return bytes(hdr) + payload


# ------------------------------------------------------------ reference PCD
def ref_pcd(data, w, h, off, orient=0):
    ow, oh = (h, w) if orient in (1, 3) else (w, h)
    out = bytearray(ow * oh * 4)
    for y in range(h):
        blk = off + (y // 2) * 3 * w
        for x in range(w):
            lum = data[blk + (y % 2) * w + x]
            c1 = data[blk + 2 * w + x // 2]
            c2 = data[blk + 2 * w + w // 2 + x // 2]
            ll = 1.3584 * lum
            cc1 = 2.2179 * (c1 - 156)
            cc2 = 1.8215 * (c2 - 137)
            r = max(0, min(255, round(ll + cc2)))
            g = max(0, min(255, round(ll - 0.194 * cc1 - 0.509 * cc2)))
            b = max(0, min(255, round(ll + cc1)))
            if orient == 1:
                xo, yo = y, w - 1 - x
            elif orient == 3:
                xo, yo = h - 1 - y, x
            elif orient == 2:
                xo, yo = w - 1 - x, h - 1 - y
            else:
                xo, yo = x, y
            o = (yo * ow + xo) * 4
            out[o:o + 4] = bytes([b, g, r, 255])
    return ow, oh, bytes(out)


# ------------------------------------------------------------ reference PES
PEC_PAL = [
    0x1A0A94, 0x0F75FF, 0x00934C, 0xBABDFE, 0xEC0000, 0xE4995A,
    0xCC48AB, 0xFDC4FA, 0xDD84CD, 0x6BD38A, 0xE4A945, 0xFFBD42,
    0xFFE600, 0x6CD900, 0xC1A941, 0xB5AD97, 0xBA9C5F, 0xFAF59E,
    0x808080, 0x000000, 0x001CDF, 0xDF00B8, 0x626262, 0x69260D,
    0xFF0060, 0xBF8200, 0xF39178, 0xFF6805, 0xF0F0F0, 0xC832CD,
    0xB0BF9B, 0x65BFEB, 0xFFBA04, 0xFFF06C, 0xFECA15, 0xF38101,
    0x37A923, 0x23465F, 0xA6A695, 0xCEBFA6, 0x96AA02, 0xFFE3C6,
    0xFF99D7, 0x007004, 0xEDCCFB, 0xC089D8, 0xE7D9B4, 0xE90E86,
    0xCF6829, 0x408615, 0xDB1797, 0xFFA704, 0xB9FFFF, 0x228927,
    0xB612CD, 0x00AA00, 0xFEA9DC, 0xFED510, 0x0097DF, 0xFFFF84,
    0xCFE774, 0xFFC864, 0xFFC8C8, 0xFFC8C8]


def ref_pes(data):
    if data[:4] == b"#PES":
        pec = struct.unpack("<I", data[8:12])[0]
    elif data[:4] == b"#PEC":
        pec = 8
    else:
        pec = 0
    stride, height = data[pec + 34], data[pec + 35]
    ncolors = data[pec + 48] + 1
    indices = data[pec + 49:pec + 49 + ncolors]
    goff = pec + 512 + int.from_bytes(data[pec + 514:pec + 517],
                                      "little")
    w = stride * 8
    out = bytearray(b"\xff\xff\xff\xff" * (w * height))
    for ci in range(ncolors):
        idx = indices[ci]
        rgb = PEC_PAL[idx - 1] if 1 <= idx <= 64 else 0xFF00FF
        bgra = bytes([rgb & 255, (rgb >> 8) & 255, (rgb >> 16) & 255,
                      255])
        mask = goff + (ci + 1) * stride * height
        for y in range(height):
            for x in range(w):
                if data[mask + y * stride + x // 8] >> (7 - x % 8) & 1:
                    o = (y * w + x) * 4
                    out[o:o + 4] = bgra
    return w, height, bytes(out)


# ----------------------------------------------------------- reference PICT
def packbits_encode(row):
    """PackBits simple : litteraux par paquets de 128 max."""
    out = bytearray()
    i = 0
    while i < len(row):
        n = min(128, len(row) - i)
        out.append(n - 1)
        out += row[i:i + n]
        i += n
    return bytes(out)


def pict_rect(t, l, b, r):
    return struct.pack(">hhhh", t, l, b, r)


def make_pict_v2(body, frame=(0, 0, 3, 5), header512=True):
    pic = struct.pack(">H", 0) + pict_rect(*frame)
    pic += struct.pack(">HH", 0x0011, 0x02FF)
    pic += struct.pack(">H", 0x0C00) + bytes(24)
    pic += body
    pic += struct.pack(">H", 0x00FF)
    if len(pic) % 2:
        pic += b"\0"
    return (bytes(512) + pic) if header512 else pic


def pict_pixmap(rowbytes, w, h, packtype, pixelsize, cmpcount=3,
                 cmpsize=8):
    pm = struct.pack(">H", rowbytes | 0x8000)
    pm += pict_rect(0, 0, h, w)
    pm += struct.pack(">HHI", 0, packtype, 0)
    pm += struct.pack(">II", 0x00480000, 0x00480000)
    pm += struct.pack(">HHHH", 16, pixelsize, cmpcount, cmpsize)
    pm += bytes(12)
    return pm


def pict_direct32(pixels, w, h, packtype):
    """pixels RGBA ligne par ligne ; DirectBitsRect."""
    rowbytes = w * 4
    body = struct.pack(">H", 0x009A) + b"\0\0\0\xff"
    body += pict_pixmap(rowbytes, w, h, packtype, 32)
    body += pict_rect(0, 0, h, w) * 2 + struct.pack(">H", 0)
    for y in range(h):
        row = pixels[y * w:(y + 1) * w]
        if packtype in (0, 4):
            planes = bytes([p[0] for p in row] + [p[1] for p in row] +
                           [p[2] for p in row])
            packed = packbits_encode(planes)
            if rowbytes > 250:
                body += struct.pack(">H", len(packed))
            else:
                body += bytes([len(packed)])
            body += packed
        elif packtype == 1:
            body += b"".join(bytes([0, p[0], p[1], p[2]]) for p in row)
        elif packtype == 2:
            body += b"".join(bytes(p[:3]) for p in row)
    return body


def load(name):
    with open(os.path.join(FILES, name), "rb") as f:
        return f.read()


def expect_exact(name, data, w, h, ref_bgra, detail=None, fmt=None):
    r = run_asm(data)
    if r is None:
        check(name, False, "harnais en echec")
        return None
    hdr, pix = r
    ok = hdr[0] == 1 and hdr[1] == w and hdr[2] == h and \
        hdr[3] == w and hdr[4] == h and pix == ref_bgra
    if detail is not None:
        ok = ok and hdr[5] == detail
    if fmt is not None:
        ok = ok and hdr[6] == fmt
    mae, mx = (mae_max(pix, ref_bgra) if len(pix) == len(ref_bgra)
               else (-1, -1))
    check(name, ok, "rc=%d src=%dx%d detail=%#x fmt=%s mae=%.4f max=%d"
          % (hdr[0], hdr[1], hdr[2], hdr[5],
             chr(hdr[6]) if hdr[6] else "-", mae, mx))
    return hdr, pix


def expect_refusal(name, data, rc=0, detail_low=None, subctx=None):
    r = run_asm(data)
    if r is None:
        check(name, False, "harnais en echec")
        return
    hdr, _pix = r
    ok = hdr[0] == rc
    if detail_low is not None:
        ok = ok and (hdr[5] & 0xFF) == detail_low
    if subctx is not None:
        ok = ok and ((hdr[5] >> 16) & 0xFF) == subctx
    check(name, ok, "rc=%d detail=%#x" % (hdr[0], hdr[5]))


def test_corpus():
    print("== corpus Jerome ==")
    hdr_data = load("sample_640_426.hdr")
    w, h, ref = ref_hdr(hdr_data)
    expect_exact("HDR sample vs ref Python", hdr_data, w, h, ref,
                 detail=60 | 1 << 8, fmt=ord("H"))
    dds = load("sample_640_426.dds")
    check("DDS sample = DXT1 (pas DX10)", dds[84:88] == b"DXT1",
          "fourcc=%r" % dds[84:88])
    ref = ref_dds_bc(dds, 640, 426, 1, 128)
    expect_exact("DDS sample DXT1 vs ref", dds, 640, 426, ref,
                 detail=60 | 2 << 8 | 1 << 16, fmt=ord("X"))
    pw, ph, pref = pillow_bgra(dds)
    check("DDS sample pixel-exact Pillow", (pw, ph) == (640, 426)
          and pref == ref)
    pcd = load("sample_640_426.pcd")
    w, h, ref = ref_pcd(pcd, 768, 512, 196608)
    r = run_asm(pcd)
    hdr, pix = r
    mae, mx = mae_max(pix, ref)
    check("PCD sample Base vs ref float (virgule fixe asm)",
          hdr[0] == 1 and (hdr[1], hdr[2]) == (768, 512)
          and mae < 0.6 and mx <= 2,
          "mae=%.4f max=%d detail=%#x" % (mae, mx, hdr[5]))
    pw, ph, pref = pillow_bgra(pcd)
    mae, mx = mae_max(pix, pref)
    check("PCD sample vs Pillow (tables Pillow approx.)",
          (pw, ph) == (768, 512) and mae < 1.0 and mx <= 4,
          "mae=%.4f max=%d" % (mae, mx))
    pict = load("sample_640_426.pict")
    r = run_asm(pict)
    hdr, pix = r
    _w, _h, href = ref_hdr(hdr_data)
    mae, mx = mae_max(pix, href)
    check("PICT sample DirectBitsRect packType4 (vs HDR meme photo)",
          hdr[0] == 1 and (hdr[1], hdr[2]) == (640, 426)
          and mae < 0.05 and mx <= 1,
          "mae=%.4f max=%d detail=%#x" % (mae, mx, hdr[5]))
    mng = load("sample_640_426.mng")
    # reconstruction PNG de reference + Pillow
    pos, chunks = 8, b""
    while pos < len(mng):
        ln = struct.unpack(">I", mng[pos:pos + 4])[0]
        typ = mng[pos + 4:pos + 8]
        if typ in (b"IHDR", b"PLTE", b"tRNS", b"IDAT", b"IEND"):
            chunks += mng[pos:pos + 12 + ln]
        pos += 12 + ln
        if typ == b"IEND":
            break
    pw, ph, pref = pillow_bgra(b"\x89PNG\r\n\x1a\n" + chunks)
    expect_exact("MNG sample vs PNG reconstruit Pillow", mng, pw, ph,
                 pref, detail=60 | 5 << 8 | 13 << 16, fmt=ord("M"))
    pes = load("sample1.pes")
    w, h, ref = ref_pes(pes)
    expect_exact("PES sample miniature PEC vs ref", pes, w, h, ref,
                 detail=60 | 4 << 8 | 11 << 16, fmt=ord("E"))
    check("PES sample 48x38 11 couleurs", (w, h) == (48, 38))


def test_hdr():
    print("== HDR synthetiques ==")
    # plat 4x2, exposants varies
    px = [(10, 20, 30, 128), (200, 100, 50, 129), (255, 255, 255, 120),
          (1, 2, 3, 0), (90, 80, 70, 127), (0, 0, 0, 200),
          (64, 32, 16, 126), (255, 0, 128, 136)]
    data = b"#?RGBE\nFORMAT=32-bit_rle_rgbe\n\n-Y 2 +X 4\n" + \
        b"".join(bytes(p) for p in px)
    w, h, ref = ref_hdr(data)
    expect_exact("HDR plat exposants", data, w, h, ref)
    # ancien RLE : 1 pixel + repetition 5 + 2 pixels, largeur 8
    data = b"#?RADIANCE\n\n-Y 1 +X 8\n" + bytes([50, 60, 70, 128]) + \
        bytes([1, 1, 1, 5]) + bytes([9, 9, 9, 128, 8, 8, 8, 128])
    w, h, ref = ref_hdr(data)
    expect_exact("HDR ancien RLE", data, w, h, ref)
    # RLE nouveau largeur 16 avec runs
    planes = [bytes([i * 7 % 256 for i in range(16)]),
              bytes([200] * 16), bytes([i for i in range(16)]),
              bytes([128] * 16)]
    body = b""
    for ch in planes:
        # un run si constant sinon litteral
        if len(set(ch)) == 1:
            body += bytes([128 + 16, ch[0]])
        else:
            body += bytes([16]) + ch
    data = b"#?RGBE\nFORMAT=32-bit_rle_rgbe\nEXPOSURE=1.0\n\n" \
        b"-Y 1 +X 16\n\x02\x02\x00\x10" + body
    w, h, ref = ref_hdr(data)
    expect_exact("HDR RLE nouveau runs+litteraux", data, w, h, ref)
    # 8 orientations, image 3x2 connue
    img = [[(10 + 30 * x, 20 + 40 * y, 5, 128) for x in range(3)]
           for y in range(2)]
    for a_axis, a_sign, b_axis, b_sign in [
            ("Y", -1, "X", 1), ("Y", -1, "X", -1), ("Y", 1, "X", 1),
            ("Y", 1, "X", -1), ("X", 1, "Y", -1), ("X", -1, "Y", -1),
            ("X", 1, "Y", 1), ("X", -1, "Y", 1)]:
        da = 2 if a_axis == "Y" else 3
        db = 3 if a_axis == "Y" else 2
        body = b""
        for s in range(da):
            for i in range(db):
                cb = i if b_sign > 0 else db - 1 - i
                ca = s if a_sign < 0 else da - 1 - s
                x, y = (cb, ca) if a_axis == "Y" else (ca, cb)
                body += bytes(img[y][x])
        resol = ("%s%s %d %s%s %d\n" % (
            "+" if a_sign > 0 else "-", a_axis, da,
            "+" if b_sign > 0 else "-", b_axis, db)).encode()
        data = b"#?RGBE\nFORMAT=32-bit_rle_rgbe\n\n" + resol + body
        w, h, ref = ref_hdr(data)
        expect_exact("HDR orientation %s" % resol.decode().strip(),
                     data, w, h, ref)
    # XYZE tolere
    data = b"#?XYZE\nFORMAT=32-bit_rle_xyze\n\n-Y 1 +X 2\n" + \
        bytes([10, 20, 30, 128, 40, 50, 60, 128])
    w, h, ref = ref_hdr(data)
    expect_exact("HDR XYZE tolere en RGB", data, w, h, ref,
                 detail=60 | 1 << 8 | 1 << 16)
    expect_refusal("HDR FORMAT inconnu refuse",
                   b"#?RGBE\nFORMAT=32-bit_rle_foo\n\n-Y 1 +X 1\n"
                   b"\0\0\0\0", subctx=2)
    expect_refusal("HDR tronque refuse",
                   b"#?RGBE\n\n-Y 2 +X 4\n" + bytes(8))
    expect_refusal("HDR resolution axes identiques refuse",
                   b"#?RGBE\n\n-Y 2 -Y 4\n" + bytes(64), subctx=3)
    expect_refusal("HDR RLE largeur incoherente refuse",
                   b"#?RGBE\n\n-Y 1 +X 16\n\x02\x02\x00\x08" + bytes(64))


def test_dds():
    print("== DDS synthetiques ==")
    # BC1 8x4 : bloc 4 couleurs + bloc 3 couleurs/transparent, clip 6x3
    blk1 = struct.pack("<HHI", 0xF800, 0x001F, 0xE4E4E4E4)
    blk2 = struct.pack("<HHI", 0x0000, 0xFFFF, 0x1B1B1B1B)
    payload = blk1 + blk2
    data = make_dds(6, 3, 0x4, b"DXT1", 0, [0, 0, 0, 0], payload)
    ref = ref_dds_bc(data, 6, 3, 1, 128)
    expect_exact("DDS BC1 clip+transparent", data, 6, 3, ref)
    # BC2
    blk = bytes(range(8)) + struct.pack("<HHI", 0x07E0, 0xF800,
                                        0x01234567)
    data = make_dds(4, 4, 0x4, b"DXT3", 0, [0] * 4, blk)
    expect_exact("DDS BC2 alpha 4 bits", data, 4, 4,
                 ref_dds_bc(data, 4, 4, 2, 128))
    # BC3 alpha a0>a1 et a0<a1
    for a0, a1 in [(200, 50), (30, 220)]:
        ablk = bytes([a0, a1]) + (0x0123456789AB).to_bytes(6, "little")
        blk = ablk + struct.pack("<HHI", 0xFFFF, 0x0000, 0x55555555)
        data = make_dds(4, 4, 0x4, b"DXT5", 0, [0] * 4, blk)
        expect_exact("DDS BC3 alpha %d/%d" % (a0, a1), data, 4, 4,
                     ref_dds_bc(data, 4, 4, 3, 128))
    # BC4 / BC5
    blk = bytes([255, 0]) + (0x0123456789AB).to_bytes(6, "little")
    data = make_dds(4, 4, 0x4, b"ATI1", 0, [0] * 4, blk)
    expect_exact("DDS BC4 gris", data, 4, 4,
                 ref_dds_bc(data, 4, 4, 4, 128))
    blk2 = bytes([0, 255]) + (0xFEDCBA987654).to_bytes(6, "little")
    data = make_dds(4, 4, 0x4, b"ATI2", 0, [0] * 4, blk + blk2)
    expect_exact("DDS BC5 RG B=0", data, 4, 4,
                 ref_dds_bc(data, 4, 4, 5, 128))
    # non compresse 32 BGRA + pitch padde
    rows = []
    px = []
    for y in range(2):
        row = b""
        for x in range(3):
            b, g, r, a = 10 * x, 20 * y, 100 + x, 200 - y
            row += bytes([b, g, r, a])
            px.append((r, g, b, a))
        rows.append(row + b"\xEE" * 4)
    data = make_dds(3, 2, 0x41, b"\0\0\0\0", 32,
                    [0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000],
                    b"".join(rows), pitch=16)
    expect_exact("DDS 32 BGRA pitch", data, 3, 2, bgra_of(px))
    # 24 BGR, 16 565, 16 4444, 8 luminance, A8
    data = make_dds(2, 1, 0x40, b"\0\0\0\0", 24,
                    [0xFF0000, 0x00FF00, 0x0000FF, 0],
                    bytes([1, 2, 3, 4, 5, 6]))
    expect_exact("DDS 24 BGR", data, 2, 1,
                 bgra_of([(3, 2, 1, 255), (6, 5, 4, 255)]))
    vals = [0xF800, 0x07E0, 0x001F, 0x8410]
    data = make_dds(4, 1, 0x40, b"\0\0\0\0", 16,
                    [0xF800, 0x07E0, 0x001F, 0],
                    b"".join(struct.pack("<H", v) for v in vals))
    expect_exact("DDS 16 565 masques (echelle v*255/max)", data, 4, 1,
                 bgra_of([(mask_val(v, 0xF800), mask_val(v, 0x07E0),
                           mask_val(v, 0x001F), 255) for v in vals]))
    vals = [0xF00F, 0x0F0F, 0x00FF, 0x1234]
    data = make_dds(4, 1, 0x41, b"\0\0\0\0", 16,
                    [0x0F00, 0x00F0, 0x000F, 0xF000],
                    b"".join(struct.pack("<H", v) for v in vals))
    ref = bgra_of([(mask_val(v, 0x0F00), mask_val(v, 0x00F0),
                    mask_val(v, 0x000F), mask_val(v, 0xF000))
                   for v in vals])
    expect_exact("DDS 16 4444 masques", data, 4, 1, ref)
    data = make_dds(3, 1, 0x20000, b"\0\0\0\0", 8, [0xFF, 0, 0, 0],
                    bytes([0, 128, 255]))
    expect_exact("DDS L8", data, 3, 1,
                 bgra_of([(0, 0, 0, 255), (128, 128, 128, 255),
                          (255, 255, 255, 255)]))
    data = make_dds(2, 1, 0x2, b"\0\0\0\0", 8, [0, 0, 0, 0xFF],
                    bytes([0, 77]))
    expect_exact("DDS A8 blanc+alpha", data, 2, 1,
                 bgra_of([(255, 255, 255, 0), (255, 255, 255, 77)]))
    # DX10 : BC3, RGBA, R8 ; BC7/BC6H/SNORM refus documentes
    ablk = bytes([255, 0]) + bytes(6)
    blk = ablk + struct.pack("<HHI", 0xF800, 0x001F, 0)
    data = make_dds(4, 4, 0x4, b"DX10", 0, [0] * 4, blk, dx10=77)
    expect_exact("DDS DX10 BC3", data, 4, 4,
                 ref_dds_bc(data, 4, 4, 3, 148),
                 detail=60 | 2 << 8 | 77 << 16)
    data = make_dds(2, 1, 0x4, b"DX10", 0, [0] * 4,
                    bytes([10, 20, 30, 40, 50, 60, 70, 80]), dx10=28)
    expect_exact("DDS DX10 R8G8B8A8", data, 2, 1,
                 bgra_of([(10, 20, 30, 40), (50, 60, 70, 80)]))
    data = make_dds(2, 1, 0x4, b"DX10", 0, [0] * 4, bytes([9, 200]),
                    dx10=61)
    expect_exact("DDS DX10 R8 gris", data, 2, 1,
                 bgra_of([(9, 9, 9, 255), (200, 200, 200, 255)]))
    for dxgi, nom in [(98, "BC7"), (99, "BC7 SRGB"), (95, "BC6H"),
                      (81, "BC4 SNORM"), (84, "BC5 SNORM")]:
        data = make_dds(4, 4, 0x4, b"DX10", 0, [0] * 4, bytes(64),
                        dx10=dxgi)
        expect_refusal("DDS DX10 %s refuse documente" % nom, data,
                       subctx=dxgi)
    expect_refusal("DDS fourcc inconnu refuse",
                   make_dds(4, 4, 0x4, b"XYZW", 0, [0] * 4, bytes(64)),
                   subctx=0xF0)
    expect_refusal("DDS BC tronque refuse",
                   make_dds(64, 64, 0x4, b"DXT1", 0, [0] * 4, bytes(8)))
    expect_refusal("DDS masque non contigu refuse",
                   make_dds(1, 1, 0x40, b"\0\0\0\0", 32,
                            [0xF0F00000, 0xFF00, 0xFF, 0], bytes(4)))


def test_pcd_pes():
    print("== PCD/PES synthetiques ==")
    pcd = load("sample_640_426.pcd")
    trunc4 = pcd[:47104 + 147456]
    w, h, ref = ref_pcd(trunc4, 384, 256, 47104)
    r = run_asm(trunc4)
    hdr, pix = r
    mae, mx = mae_max(pix, ref)
    check("PCD Base/4 par troncature", hdr[0] == 1
          and (hdr[1], hdr[2]) == (384, 256) and mae < 0.6 and mx <= 2
          and ((hdr[5] >> 16) & 0xFF) == 1,
          "mae=%.4f max=%d" % (mae, mx))
    trunc16 = pcd[:8192 + 36864]
    w, h, ref = ref_pcd(trunc16, 192, 128, 8192)
    r = run_asm(trunc16)
    hdr, pix = r
    mae, mx = mae_max(pix, ref)
    check("PCD Base/16 par troncature", hdr[0] == 1
          and (hdr[1], hdr[2]) == (192, 128) and mae < 0.6 and mx <= 2
          and ((hdr[5] >> 16) & 0xFF) == 2,
          "mae=%.4f max=%d" % (mae, mx))
    # orientation 1 : dims echangees, ref float
    mut = bytearray(pcd)
    mut[2048 + 1538] = 1
    w, h, ref = ref_pcd(bytes(mut), 768, 512, 196608, orient=1)
    r = run_asm(bytes(mut))
    hdr, pix = r
    mae, mx = mae_max(pix, ref)
    check("PCD orientation 1", hdr[0] == 1
          and (hdr[1], hdr[2]) == (512, 768) and mae < 0.6 and mx <= 2,
          "mae=%.4f max=%d" % (mae, mx))
    expect_refusal("PCD trop court refuse", pcd[:8192])
    # PES synthetique : stride 2 (16 px), hauteur 2, 2 couleurs
    def make_pes(indices, masks, direct_la=False):
        pec = bytearray(512)
        pec[0:3] = b"LA:"
        pec[3:19] = b"Test            "[:16]
        pec[19] = 13
        pec[32] = 0xFF
        pec[34] = 2
        pec[35] = 2
        pec[48] = len(indices) - 1
        pec[49:49 + len(indices)] = bytes(indices)
        stitch = bytes([0, 0, 0xFF])
        goff = 20 + len(stitch)
        second = bytearray(20)
        second[2:5] = goff.to_bytes(3, "little")
        body = bytes(pec) + bytes(second) + stitch + b"".join(masks)
        if direct_la:
            return body
        return b"#PES0001" + struct.pack("<I", 16) + b"XXXX" + body
    # masque global + rouge (index 5) + noir (20)
    masks = [bytes([0xFF, 0xFF, 0xFF, 0xFF]),
             bytes([0xF0, 0x00, 0x0F, 0x00]),
             bytes([0x0F, 0x00, 0xF0, 0x00])]
    data = make_pes([5, 20], masks)
    w, h, ref = ref_pes(data)
    expect_exact("PES synthetique 2 couleurs", data, w, h, ref)
    data = make_pes([5, 20], masks, direct_la=True)
    w, h, ref = ref_pes(data)
    expect_exact("PEC direct LA:", data, w, h, ref)
    # indice hors palette -> magenta
    data = make_pes([99], masks[:2])
    w, h, ref = ref_pes(data)
    expect_exact("PES indice hors palette magenta", data, w, h, ref)
    data = b"#PEC0001" + make_pes([5, 20], masks, direct_la=True)
    w, h, ref = ref_pes(data)
    expect_exact("PEC #PEC0001", data, w, h, ref)
    bad = bytearray(make_pes([5], masks[:2]))
    bad[16 + 48] = 0xFF
    expect_refusal("PES 0 couleur refuse", bytes(bad))
    expect_refusal("PES masques tronques refuse",
                   make_pes([5, 20], masks)[:-3])


def png_chunk(typ, payload):
    c = struct.pack(">I", len(payload)) + typ + payload
    c += struct.pack(">I", zlib.crc32(typ + payload) & 0xFFFFFFFF)
    return c


def test_mng():
    print("== MNG synthetiques ==")
    from PIL import Image
    im = Image.new("RGB", (7, 5))
    im.putdata([(x * 30, y * 40, 99) for y in range(5)
                for x in range(7)])
    buf = io.BytesIO()
    im.save(buf, "PNG")
    png = buf.getvalue()
    # extraire les chunks du PNG
    pos, chunks = 8, []
    while pos < len(png):
        ln = struct.unpack(">I", png[pos:pos + 4])[0]
        chunks.append(png[pos:pos + 12 + ln])
        pos += 12 + ln
    mhdr = png_chunk(b"MHDR", struct.pack(">7I", 7, 5, 1000, 0, 0, 0, 1))
    mend = png_chunk(b"MEND", b"")
    term = png_chunk(b"TERM", struct.pack(">4I", 10, 0, 0, 0x7FFFFFFF))
    mng = b"\x8aMNG\r\n\x1a\n" + mhdr + term + b"".join(chunks) + mend
    pw, ph, pref = pillow_bgra(png)
    expect_exact("MNG synthetique IHDR/IDAT + TERM ignore", mng,
                 pw, ph, pref)
    # deux images : seule la premiere
    mng2 = b"\x8aMNG\r\n\x1a\n" + mhdr + b"".join(chunks) + \
        b"".join(chunks) + mend
    expect_exact("MNG premiere image seulement", mng2, pw, ph, pref)
    # JNG refuse
    jhdr = png_chunk(b"JHDR", bytes(16))
    mngj = b"\x8aMNG\r\n\x1a\n" + mhdr + jhdr + mend
    expect_refusal("MNG JNG refuse documente", mngj, subctx=0xF1)
    expect_refusal("MNG sans IHDR refuse",
                   b"\x8aMNG\r\n\x1a\n" + mhdr + mend, subctx=0xF2)
    expect_refusal("MNG chunk tronque refuse", mng[:-20])


def test_pict():
    print("== PICT synthetiques ==")
    w, h = 5, 3
    pixels = [(x * 40, y * 70, 200 - x * 10, 255)
              for y in range(h) for x in range(w)]
    ref = bgra_of(pixels)
    for packtype in (4, 0, 1, 2):
        body = pict_direct32(pixels, w, h, packtype)
        data = make_pict_v2(body, frame=(0, 0, h, w))
        expect_exact("PICT Direct32 packType %d" % packtype, data,
                     w, h, ref, detail=60 | 6 << 8 | 0x9A << 16,
                     fmt=ord("Q"))
    # sans en-tete 512
    body = pict_direct32(pixels, w, h, 4)
    data = make_pict_v2(body, frame=(0, 0, h, w), header512=False)
    expect_exact("PICT sans en-tete 512", data, w, h, ref)
    # opcodes a sauter avant bitmap : clip, commentaire, rect, texte
    pre = struct.pack(">H", 0x0001) + struct.pack(">H", 10) + \
        pict_rect(0, 0, h, w)
    pre += struct.pack(">HHH", 0x00A1, 42, 4) + b"abcd"
    pre += struct.pack(">H", 0x0030) + pict_rect(0, 0, 1, 1)
    pre += struct.pack(">H", 0x001A) + bytes(6)
    pre += struct.pack(">H", 0x0028) + struct.pack(">hh", 1, 2) + \
        bytes([3]) + b"abc"
    data = make_pict_v2(pre + body, frame=(0, 0, h, w))
    expect_exact("PICT opcodes sautes avant bitmap", data, w, h, ref)
    # 16bpp packType 3 (PackBits mots) et 1 (brut)
    vals = [0x7C00, 0x03E0, 0x001F, 0x4210, 0x7FFF, 0x0000]
    px16 = []
    for v in vals:
        r = ((v >> 10) & 31)
        g = ((v >> 5) & 31)
        b = v & 31
        px16.append(((r << 3) | (r >> 2), (g << 3) | (g >> 2),
                     (b << 3) | (b >> 2), 255))
    for packtype in (3, 1):
        body = struct.pack(">H", 0x009A) + b"\0\0\0\xff"
        body += pict_pixmap(6, 3, 2, packtype, 16, cmpcount=3,
                            cmpsize=5)
        body += pict_rect(0, 0, 2, 3) * 2 + struct.pack(">H", 0)
        for y in range(2):
            row = b"".join(struct.pack(">H", v)
                           for v in vals[y * 3:(y + 1) * 3])
            if packtype == 3:
                # rowBytes=6 <8 : brut malgre packType 3 (regle PICT)
                body += row
            else:
                body += row
        data = make_pict_v2(body, frame=(0, 0, 2, 3))
        expect_exact("PICT Direct16 packType %d rowBytes<8 brut"
                     % packtype, data, 3, 2, bgra_of(px16))
    # 16bpp large : rowBytes >= 8, PackBits mots avec run
    w16 = 8
    vals = [0x7C00] * 4 + [0x03E0, 0x001F, 0x4210, 0x7FFF]
    body = struct.pack(">H", 0x009A) + b"\0\0\0\xff"
    body += pict_pixmap(w16 * 2, w16, 1, 3, 16, cmpcount=3, cmpsize=5)
    body += pict_rect(0, 0, 1, w16) * 2 + struct.pack(">H", 0)
    packed = bytes([256 - 3]) + struct.pack(">H", 0x7C00) + \
        bytes([3]) + b"".join(struct.pack(">H", v) for v in vals[4:])
    body += bytes([len(packed)]) + packed
    px16 = []
    for v in vals:
        r, g, b = (v >> 10) & 31, (v >> 5) & 31, v & 31
        px16.append(((r << 3) | (r >> 2), (g << 3) | (g >> 2),
                     (b << 3) | (b >> 2), 255))
    data = make_pict_v2(body, frame=(0, 0, 1, w16))
    expect_exact("PICT Direct16 PackBits mots run+litteral", data,
                 w16, 1, bgra_of(px16))
    # indexe 8bpp PackBitsRect + table (valeurs sequentielles device)
    pal = [(255, 0, 0), (0, 255, 0), (0, 0, 255), (9, 8, 7)]
    idx = [0, 1, 2, 3, 3, 2, 1, 0]
    body = struct.pack(">H", 0x0098)
    body += pict_pixmap(8, 8, 1, 0, 8, cmpcount=1, cmpsize=8)
    body += struct.pack(">IHH", 0, 0x8000, len(pal) - 1)
    for i, (r, g, b) in enumerate(pal):
        body += struct.pack(">HHHH", i, r << 8, g << 8, b << 8)
    body += pict_rect(0, 0, 1, 8) * 2 + struct.pack(">H", 0)
    packed = packbits_encode(bytes(idx))
    body += bytes([len(packed)]) + packed
    data = make_pict_v2(body, frame=(0, 0, 1, 8))
    expect_exact("PICT indexe 8bpp table device", data, 8, 1,
                 bgra_of([pal[i] + (255,) for i in idx]))
    # indexe 4bpp, table par valeur (ctFlags=0, valeurs melangees)
    body = struct.pack(">H", 0x0098)
    body += pict_pixmap(4, 8, 1, 0, 4, cmpcount=1, cmpsize=4)
    body += struct.pack(">IHH", 0, 0, len(pal) - 1)
    for val in (3, 2, 1, 0):
        r, g, b = pal[val]
        body += struct.pack(">HHHH", val, r << 8, g << 8, b << 8)
    body += pict_rect(0, 0, 1, 8) * 2 + struct.pack(">H", 0)
    body += bytes([0x01, 0x23, 0x32, 0x10])  # rowBytes<8 : brut
    data = make_pict_v2(body, frame=(0, 0, 1, 8))
    expect_exact("PICT indexe 4bpp table par valeur", data, 8, 1,
                 bgra_of([pal[i] + (255,) for i in idx]))
    # BitMap 1bpp BitsRect brut
    body = struct.pack(">H", 0x0090)
    body += struct.pack(">H", 2) + pict_rect(0, 0, 2, 10)
    body += pict_rect(0, 0, 2, 10) * 2 + struct.pack(">H", 0)
    body += bytes([0xAA, 0xC0, 0x55, 0x40])
    data = make_pict_v2(body, frame=(0, 0, 2, 10))
    refpx = []
    for row in (0xAAC0, 0x5540):
        for x in range(10):
            bit = (row >> (15 - x)) & 1
            refpx.append((0, 0, 0, 255) if bit else (255, 255, 255,
                                                      255))
    expect_exact("PICT BitMap 1bpp BitsRect", data, 10, 2,
                 bgra_of(refpx))
    # v1 : opcode 1 octet, BitMap
    pic = struct.pack(">H", 0) + pict_rect(0, 0, 1, 8)
    pic += bytes([0x11, 0x01])
    pic += bytes([0x90]) + struct.pack(">H", 1) + pict_rect(0, 0, 1, 8)
    pic += pict_rect(0, 0, 1, 8) * 2 + struct.pack(">H", 0)
    pic += bytes([0x81, 0xFF])
    refpx = [(0, 0, 0, 255)] + [(255, 255, 255, 255)] * 6 + \
        [(0, 0, 0, 255)]
    expect_exact("PICT v1 BitMap", bytes(512) + pic, 8, 1,
                 bgra_of(refpx))

    # indexe 2bpp brut (rowBytes<8)
    body = struct.pack(">H", 0x0098)
    body += pict_pixmap(2, 8, 1, 0, 2, cmpcount=1, cmpsize=2)
    body += struct.pack(">IHH", 0, 0x8000, len(pal) - 1)
    for i, (r, g, b) in enumerate(pal):
        body += struct.pack(">HHHH", i, r << 8, g << 8, b << 8)
    body += pict_rect(0, 0, 1, 8) * 2 + struct.pack(">H", 0)
    body += bytes([0x1B, 0xE4])  # indices 0,1,2,3, 3,2,1,0
    data = make_pict_v2(body, frame=(0, 0, 1, 8))
    expect_exact("PICT indexe 2bpp", data, 8, 1,
                 bgra_of([pal[i] + (255,) for i in idx]))
    # DirectBitsRgn : region masque sautee
    body = struct.pack(">H", 0x009B) + b"\0\0\0\xff"
    body += pict_pixmap(w * 4, w, h, 4, 32)
    body += pict_rect(0, 0, h, w) * 2 + struct.pack(">H", 0)
    body += struct.pack(">H", 10) + pict_rect(0, 0, h, w)
    for y in range(h):
        row = pixels[y * w:(y + 1) * w]
        planes = bytes([p[0] for p in row] + [p[1] for p in row] +
                       [p[2] for p in row])
        packed = packbits_encode(planes)
        body += bytes([len(packed)]) + packed
    data = make_pict_v2(body, frame=(0, 0, h, w))
    expect_exact("PICT DirectBitsRgn region sautee", data, w, h, ref)
    # refus
    expect_refusal("PICT QuickTime 8200 refuse",
                   make_pict_v2(struct.pack(">H", 0x8200) + bytes(16),
                                frame=(0, 0, 3, 5)), subctx=0xF1)
    expect_refusal("PICT sans bitmap refuse",
                   make_pict_v2(struct.pack(">H", 0x0030) +
                                pict_rect(0, 0, 1, 1),
                                frame=(0, 0, 3, 5)))
    expect_refusal("PICT opcode inconnu refuse",
                   make_pict_v2(struct.pack(">H", 0x1234) + bytes(8),
                                frame=(0, 0, 3, 5)), subctx=0x34)
    body = pict_direct32(pixels, w, h, 4)
    data = make_pict_v2(body, frame=(0, 0, h, w))
    expect_refusal("PICT tronque refuse", data[:-5])


def test_guard_fuzz():
    print("== guard / capacites / budget / fuzz ==")
    corpus = {n: load(n) for n in
              ["sample_640_426.hdr", "sample_640_426.dds",
               "sample_640_426.pcd", "sample_640_426.pict",
               "sample_640_426.mng", "sample1.pes"]}
    for name, data in corpus.items():
        rc, out = guard(data)
        check("guard corpus %s (registres preserves)" % name,
              rc == 0 and "rc=1" in out, out)
    # signature inconnue -> 4
    r = run_asm(b"\x00\x01\x02\x03garbagegarbage")
    check("signature inconnue rc=4 detail 60",
          r[0][0] == 4 and r[0][5] == 60, "rc=%d detail=%#x"
          % (r[0][0], r[0][5]))
    # outCap insuffisant -> 2, src pose, detail bas 16
    rc, out = guard(corpus["sample_640_426.dds"], 100)
    check("outCap rc=2 detail16 src pose",
          rc == 0 and "rc=2" in out and "src=640x426" in out
          and "detail=66064" in out, out)  # 16|2<<8|1<<16
    # workCap insuffisant -> 3 + workNeeded (HDR, MNG, PICT)
    for name in ["sample_640_426.hdr", "sample_640_426.mng",
                 "sample_640_426.pict"]:
        rc, out = guard(corpus[name], 64 << 20, 64)
        check("workCap rc=3 %s" % name,
              rc == 0 and "rc=3" in out and "workNeeded=0" not in out,
              out)
    # budget minuscule -> detail 33
    rc, out = guard(corpus["sample_640_426.hdr"], 64 << 20,
                    64 << 20, 1000)
    check("budget depasse detail 33",
          rc == 0 and "rc=0" in out and "detail=131361" in out, out)
    # fuzz mutations + troncatures, aucun crash, rc 0..4
    rng = random.Random(42)
    crashes = 0
    total = 0
    for name, data in corpus.items():
        for trial in range(60):
            mut = bytearray(data)
            mode = trial % 3
            if mode == 0:
                mut = mut[:rng.randrange(len(mut) + 1)]
            elif mode == 1:
                for _ in range(rng.randrange(1, 40)):
                    mut[rng.randrange(len(mut))] = rng.randrange(256)
            else:
                # mutations concentrees en-tete
                for _ in range(rng.randrange(1, 40)):
                    mut[rng.randrange(min(600, len(mut)))] = \
                        rng.randrange(256)
            total += 1
            try:
                rc, out = guard(bytes(mut))
            except subprocess.TimeoutExpired:
                crashes += 1
                print("TIMEOUT", name, trial)
                continue
            if rc != 0:
                crashes += 1
                print("CRASH", name, trial, rc, out)
    check("fuzz %d cas 0 crash" % total, crashes == 0,
          "crashes=%d" % crashes)


def main():
    build()
    test_corpus()
    test_hdr()
    test_dds()
    test_pcd_pes()
    test_mng()
    test_pict()
    test_guard_fuzz()
    print()
    if FAILS:
        print("ECHECS (%d) : %s" % (len(FAILS), ", ".join(FAILS)))
        return 1
    print("TOUT PASSE")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
