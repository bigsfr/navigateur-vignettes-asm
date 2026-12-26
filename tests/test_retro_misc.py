#!/usr/bin/env python3
"""Preuves retro_misc (retro_misc.inc) : MSX SC2/SC5/SC7/SC8/GE5,
Amstrad CPC, Apple II HGR/SHR, PC-98 MAG, NES CHR, Game Boy tuiles,
Atari Falcon XGA, ZX Spectrum ecran 6912 octets (contenu seulement,
aucune extension associee). Fonctions par format, meme ABI que
formats1.inc, detail = 75 | contexte<<8.

Echantillons vrais construits par encodeurs Python depuis des pixels
/ indices connus (BSAVE + brut, palettes embarquees et par defaut,
modes CPC 0/1/2 + AMSDOS + trailer, artefact HGR, SHR 320/640/
remplissage/Brooks, MAG litteral + actions de copie 1/3/4/6/8/15 +
256 couleurs + aspect/rognage + palette MSX, tuiles NES/GB, XGA
deux tailles, ZX bitmap/attributs), reference Python independante
ecrite depuis les specs et les choix documentes dans retro_misc.inc,
pixel-exact exige (MAE/max imprimes en cas d'ecart). Echantillons du
corpus echantillons-formats-v2 compares a la reference quand presents
(MAG/XGA du corpus = motifs sans en-tete/taille valide, refus propre
attendu). Harnais ELF reel (tests/retro_misc/harness_retro_misc.asm)
+ harnais guard C genere en /tmp (pages PROT_NONE apres fichier/
pixels/work, sentinelles registres callee-saved) : retours 2/3,
budget 33, fuzz mutations et troncatures avec timeout, aucun crash.

Usage : python3 tests/test_retro_misc.py
"""
import hashlib
import os
import random
import struct
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CORPUS = os.environ.get(
    "NAV_CORPUS_RETRO",
    os.path.join(os.path.dirname(ROOT), "echantillons-formats-v2",
                 "retro-ordinateurs-anciens"))
TMP = "/tmp/retro-misc-test"
FAILS = []
NASM = os.environ.get("NASM", "nasm")
CHECKS = [0]

# mode harnais -> (contexte, lettre INF_FMT)
MODES = {
    "1": (1, "2"), "2": (2, "5"), "3": (3, "7"), "4": (4, "8"),
    "5": (5, "G"), "6": (6, "C"), "7": (7, "H"), "8": (8, "A"),
    "9": (9, "M"), "a": (10, "N"), "b": (11, "B"), "c": (12, "X"),
    "d": (13, "Z"), "s": (14, "S"),
}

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
typedef int (__attribute__((ms_abi)) *Fn)(const uint8_t*, uint64_t,
                                          uint32_t, Info*);
extern int DecodeRetroMsxSc2Native(const uint8_t*, uint64_t, uint32_t, Info*);
extern int DecodeRetroMsxSc5Native(const uint8_t*, uint64_t, uint32_t, Info*);
extern int DecodeRetroMsxSc7Native(const uint8_t*, uint64_t, uint32_t, Info*);
extern int DecodeRetroMsxSc8Native(const uint8_t*, uint64_t, uint32_t, Info*);
extern int DecodeRetroMsxGe5Native(const uint8_t*, uint64_t, uint32_t, Info*);
extern int DecodeRetroCpcNative(const uint8_t*, uint64_t, uint32_t, Info*);
extern int DecodeAppleApf(const uint8_t*, uint64_t, uint32_t, Info*);
extern int DecodeAppleDhr77(const uint8_t*, uint64_t, uint32_t, Info*);
extern int DecodeRetroAppleHgrNative(const uint8_t*, uint64_t, uint32_t, Info*);
extern int DecodeRetroAppleShrNative(const uint8_t*, uint64_t, uint32_t, Info*);
extern int DecodePc98Arv78(const uint8_t*, uint64_t, uint32_t, Info*);
extern int DecodePc88Kitty78(const uint8_t*, uint64_t, uint32_t, Info*);
extern int DecodePc98Ebd78(const uint8_t*, uint64_t, uint32_t, Info*);
extern int DecodePc98Nl378(const uint8_t*, uint64_t, uint32_t, Info*);
extern int DecodeRetroMagNative(const uint8_t*, uint64_t, uint32_t, Info*);
extern int DecodeRetroNesChrNative(const uint8_t*, uint64_t, uint32_t, Info*);
extern int DecodeRetroGbTilesNative(const uint8_t*, uint64_t, uint32_t, Info*);
extern int DecodeRetroFalconXgaNative(const uint8_t*, uint64_t, uint32_t, Info*);
extern int DecodeSymbosGraphic(const uint8_t*, uint64_t, uint32_t, Info*);
extern int DecodeRetroZxScreenNative(const uint8_t*, uint64_t, uint32_t, Info*);
extern int rm_check_regs(void*, const uint8_t*, uint64_t, uint32_t, Info*);
/* Appelle le decodeur en convention Win64 avec des sentinelles dans
   tous les registres callee-saved ; -99 si l'un d'eux est ecrase. */
__asm__(
".text\n"
".globl rm_check_regs\n"
"rm_check_regs:\n"
" push %rbx\n push %r12\n push %r13\n push %r14\n push %r15\n"
" push %rdi\n push %rsi\n"
" mov %rdi, %r10\n mov %r8, %r9\n mov %rcx, %r8\n mov %rsi, %rcx\n"
" movabs $0x1122334455667788, %rbx\n"
" movabs $0x2233445566778899, %r12\n"
" movabs $0x33445566778899aa, %r13\n"
" movabs $0x445566778899aabb, %r14\n"
" movabs $0x5566778899aabbcc, %r15\n"
" movabs $0x66778899aabbccdd, %rdi\n"
" movabs $0x778899aabbccddee, %rsi\n"
" sub $32, %rsp\n"
" call *%r10\n"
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
    if (argc < 3) { fprintf(stderr, "usage mode fichier [outCap] [workCap] [budget]\n"); return 2; }
    Fn fn = NULL;
    switch (argv[1][0]) {
    case '1': fn = (Fn)DecodeRetroMsxSc2Native; break;
    case '2': fn = (Fn)DecodeRetroMsxSc5Native; break;
    case '3': fn = (Fn)DecodeRetroMsxSc7Native; break;
    case '4': fn = (Fn)DecodeRetroMsxSc8Native; break;
    case '5': fn = (Fn)DecodeRetroMsxGe5Native; break;
    case '6': fn = (Fn)DecodeRetroCpcNative; break;
    case '7': fn = (Fn)DecodeRetroAppleHgrNative; break;
    case 'f': fn = (Fn)DecodeAppleApf; break;
    case 'e': fn = (Fn)DecodeAppleDhr77; break;
    case '8': fn = (Fn)DecodeRetroAppleShrNative; break;
    case 'i': fn = (Fn)DecodePc98Arv78; break;
    case 'h': fn = (Fn)DecodePc88Kitty78; break;
    case 'j': fn = (Fn)DecodePc98Ebd78; break;
    case 'g': fn = (Fn)DecodePc98Nl378; break;
    case '9': fn = (Fn)DecodeRetroMagNative; break;
    case 'a': fn = (Fn)DecodeRetroNesChrNative; break;
    case 'b': fn = (Fn)DecodeRetroGbTilesNative; break;
    case 'c': fn = (Fn)DecodeRetroFalconXgaNative; break;
    case 's': fn = (Fn)DecodeSymbosGraphic; break;
    case 'd': fn = (Fn)DecodeRetroZxScreenNative; break;
    default: return 2;
    }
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
    int rc = rm_check_regs((void*)fn, buf, len, 160, &info);
    printf("rc=%d src=%ux%u out=%ux%u detail=%u fmt=%c workNeeded=%llu budget=%lld\n",
           rc, info.srcW, info.srcH, info.outW, info.outH, info.detail,
           info.fmt ? (char)info.fmt : '-',
           (unsigned long long)info.workNeeded, (long long)info.budget);
    return (rc >= 0 && rc <= 4) ? 0 : 1;
}
"""


def check(name, cond, detail=""):
    CHECKS[0] += 1
    print(("OK   " if cond else "ECHEC") + " " + name +
          (" " + detail if detail else ""))
    if not cond:
        FAILS.append(name)


def build():
    os.makedirs(TMP, exist_ok=True)
    subprocess.run([NASM, "-f", "elf64", "-i", ROOT + "/",
                    "tests/retro_misc/harness_retro_misc.asm",
                    "-o", TMP + "/h.o"], cwd=ROOT, check=True)
    subprocess.run(["ld", TMP + "/h.o", "-o", TMP + "/harness"],
                   check=True)
    subprocess.run([NASM, "-f", "elf64", "-DGUARD_LIB", "-i", ROOT + "/",
                    "tests/retro_misc/harness_retro_misc.asm",
                    "-o", TMP + "/hlib.o"], cwd=ROOT, check=True)
    with open(TMP + "/guard.c", "w") as f:
        f.write(GUARD_C)
    subprocess.run(["gcc", "-O2", TMP + "/guard.c", TMP + "/hlib.o",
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
    return struct.unpack("<10q", d[:80]), d[80:]


def guard(mode, data, *args):
    path = os.path.join(TMP, "g.bin")
    with open(path, "wb") as f:
        f.write(data)
    p = subprocess.run([TMP + "/guard", mode, path] +
                       [str(a) for a in args],
                       capture_output=True, text=True, timeout=5)
    return p.returncode, p.stdout.strip()


def parse_guard(out):
    kv = {}
    for tok in out.split():
        if "=" in tok:
            k, v = tok.split("=", 1)
            kv[k] = v
    return kv


def bgra(r, g, b, a=255):
    return bytes([b, g, r, a])


def sha(b):
    return hashlib.sha256(b).hexdigest()[:12]


def expect_ok(name, mode, data, w, h, pixels, workneed=0):
    r = run_asm(mode, data)
    if r is None:
        check(name, False, "harnais en echec")
        return
    hdr, pix = r
    ctx, fmt = MODES[mode]
    ok = (hdr[0] == 1 and hdr[1] == w and hdr[2] == h and
          hdr[3] == w and hdr[4] == h and
          hdr[5] == (75 | ctx << 8) and hdr[6] == ord(fmt) and
          hdr[7] == workneed and hdr[8] == 1)
    detail = "rc=%d %dx%d detail=%d fmt=%c work=%d" % (
        hdr[0], hdr[3], hdr[4], hdr[5], hdr[6] or 45, hdr[7])
    if pix != pixels:
        ok = False
        if len(pix) == len(pixels) and pix:
            diffs = [abs(x - y) for x, y in zip(pix, pixels)]
            detail += " MAE=%.4f max=%d sha %s!=%s" % (
                sum(diffs) / len(diffs), max(diffs), sha(pix), sha(pixels))
        else:
            detail += " pixlen %d!=%d" % (len(pix), len(pixels))
    check(name, ok, detail)


def expect_fail(name, mode, data):
    r = run_asm(mode, data)
    ctx, fmt = MODES[mode]
    ok = (r is not None and r[0][0] == 0 and
          r[0][5] == (75 | ctx << 8) and r[0][6] == ord(fmt))
    check(name, ok, "rc=%s detail=%s" % (r[0][0], r[0][5]) if r else "?")


# ------------------------------------------------------------ palettes ref
SCALE3 = [0, 36, 73, 109, 146, 182, 219, 255]
MSX_DEF = [(0, 0, 0), (0, 0, 0), (1, 6, 1), (3, 7, 3), (1, 1, 7),
           (2, 3, 7), (5, 1, 1), (2, 6, 7), (7, 1, 1), (7, 3, 3),
           (6, 6, 1), (6, 6, 4), (1, 4, 1), (6, 2, 5), (5, 5, 5),
           (7, 7, 7)]
TMS = [(0, 0, 0), (0, 0, 0), (33, 200, 66), (94, 220, 120),
       (84, 85, 237), (125, 118, 252), (212, 82, 77), (66, 235, 245),
       (252, 85, 84), (255, 121, 120), (212, 193, 84),
       (230, 206, 128), (33, 176, 59), (201, 91, 186),
       (204, 204, 204), (255, 255, 255)]
CPC_FW = [(0, 0, 0), (0, 0, 128), (0, 0, 255), (128, 0, 0),
          (128, 0, 128), (128, 0, 255), (255, 0, 0), (255, 0, 128),
          (255, 0, 255), (0, 128, 0), (0, 128, 128), (0, 128, 255),
          (128, 128, 0), (128, 128, 128), (128, 128, 255),
          (255, 128, 0), (255, 128, 128), (255, 128, 255),
          (0, 255, 0), (0, 255, 128), (0, 255, 255), (128, 255, 0),
          (128, 255, 128), (128, 255, 255), (255, 255, 0),
          (255, 255, 128), (255, 255, 255)]
HGR_PAL = [(0, 0, 0), (255, 68, 253), (20, 245, 60), (255, 106, 60),
           (20, 207, 253), (255, 255, 255)]
NES_PAL = [(0, 0, 0), (85, 85, 85), (170, 170, 170), (255, 255, 255)]
GB_PAL = [(0x9B, 0xBC, 0x0F), (0x8B, 0xAC, 0x0F), (0x30, 0x62, 0x30),
          (0x0F, 0x38, 0x0F)]
ZX_BASE = [(0, 0, 0), (0, 0, 1), (1, 0, 0), (1, 0, 1), (0, 1, 0),
           (0, 1, 1), (1, 1, 0), (1, 1, 1)]


def pal_bgra(pal):
    return [bgra(*c) for c in pal]


def msx_def_bgra():
    return [bgra(SCALE3[r], SCALE3[g], SCALE3[b]) for r, g, b in MSX_DEF]


def idx_pattern(w, h, n, seed=0):
    return [[(x * 7 + y * 13 + ((x ^ y) >> 2) + seed) % n
             for x in range(w)] for y in range(h)]


def rows_to_bgra(rows, pal):
    return b"".join(pal[v] for row in rows for v in row)


# ------------------------------------------------------- reference Python
def msx_extent(data):
    if len(data) >= 7 and data[0] == 0xFE and data[1:3] == b"\0\0":
        end = struct.unpack_from("<H", data, 3)[0] + 1
        if end > len(data) - 7:
            raise ValueError("bsave tronque")
        return 7, end
    return 0, len(data)


def msx_pal_at(data, off):
    pal = []
    for i in range(16):
        b0, b1 = data[off + 2 * i], data[off + 2 * i + 1]
        pal.append(bgra(SCALE3[(b0 >> 4) & 7], SCALE3[b1 & 7],
                        SCALE3[b0 & 7]))
    return pal


def ref_sc2(data):
    off, ext = msx_extent(data)
    if ext < 0x3800:
        raise ValueError
    d = data[off:]
    pal = pal_bgra(TMS)
    out = bytearray()
    for y in range(192):
        for tx in range(32):
            name = d[0x1800 + (y >> 3) * 32 + tx]
            pat = ((y >> 6) * 256 + name) * 8 + (y & 7)
            bits, col = d[pat], d[0x2000 + pat]
            for j in range(8):
                out += pal[(col >> 4) if (bits >> (7 - j)) & 1
                           else col & 15]
    return 256, 192, bytes(out)


def ref_msx_nibble(data, w, stride, pal_vram):
    off, ext = msx_extent(data)
    h = min(212, ext // stride)
    if h < 1:
        raise ValueError
    if ext >= pal_vram + 32:
        pal = msx_pal_at(data, off + pal_vram)
    else:
        pal = msx_def_bgra()
    out = bytearray()
    for i in range(stride * h):
        b = data[off + i]
        out += pal[b >> 4] + pal[b & 15]
    return w, h, bytes(out)


def ref_sc8(data):
    off, ext = msx_extent(data)
    h = min(212, ext // 256)
    if h < 1:
        raise ValueError
    blue = [0, 2, 4, 7]
    out = bytearray()
    for i in range(256 * h):
        b = data[off + i]
        out += bgra(SCALE3[(b >> 2) & 7], SCALE3[(b >> 5) & 7],
                    SCALE3[blue[b & 3]])
    return 256, h, bytes(out)


def ref_cpc(data):
    off, trailer = 0, None
    if len(data) in (16512, 16530):
        if sum(data[:67]) != struct.unpack_from("<H", data, 67)[0]:
            raise ValueError
        off = 128
    if len(data) - off == 16402:
        trailer = data[off + 16384:]
    elif len(data) - off != 16384:
        raise ValueError
    mode, inks = 0, list(range(16))
    if trailer is not None:
        mode = trailer[0]
        if mode > 2 or any(v > 26 for v in trailer[1:18]):
            raise ValueError
        inks = list(trailer[1:17])
    w = (160, 320, 640)[mode]
    pal = [bgra(*CPC_FW[inks[i]]) for i in range(16)]
    out = bytearray()
    for y in range(200):
        for xb in range(80):
            b = data[off + (y & 7) * 0x800 + (y >> 3) * 80 + xb]
            if mode == 0:
                pens = [((b >> 7) & 1) | (((b >> 3) & 1) << 1) |
                        (((b >> 5) & 1) << 2) | (((b >> 1) & 1) << 3),
                        ((b >> 6) & 1) | (((b >> 2) & 1) << 1) |
                        (((b >> 4) & 1) << 2) | ((b & 1) << 3)]
            elif mode == 1:
                pens = [((b >> (7 - i)) & 1) |
                        (((b >> (3 - i)) & 1) << 1) for i in range(4)]
            else:
                pens = [(b >> (7 - i)) & 1 for i in range(8)]
            for p in pens:
                out += pal[p]
    return w, 200, bytes(out)


def hgr_bit(data, x, y):
    off = (y & 7) * 0x400 + ((y >> 3) & 7) * 0x80 + (y >> 6) * 40 + x // 7
    return (data[off] >> (x % 7)) & 1, data[off] >> 7


def ref_hgr(data):
    if not 8184 <= len(data) <= 8192:
        raise ValueError
    pal = pal_bgra(HGR_PAL)
    out = bytearray()
    for y in range(192):
        for x in range(280):
            bit, hi = hgr_bit(data, x, y)
            if not bit:
                out += pal[0]
            elif (x > 0 and hgr_bit(data, x - 1, y)[0]) or \
                    (x < 279 and hgr_bit(data, x + 1, y)[0]):
                out += pal[5]
            elif x % 2 == 0:
                out += pal[4 if hi else 1]
            else:
                out += pal[3 if hi else 2]
    return 280, 192, bytes(out)


def shr_pal(data, off):
    pal = []
    for i in range(16):
        v = struct.unpack_from("<H", data, off + 2 * i)[0]
        pal.append(bgra(((v >> 8) & 15) * 17, ((v >> 4) & 15) * 17,
                        (v & 15) * 17))
    return pal


def ref_shr(data):
    if len(data) == 38400:
        brooks, w = True, 320
    elif len(data) == 32768:
        brooks = False
        w = 640 if any(data[0x7D00 + y] & 0x80 for y in range(200)) else 320
    else:
        raise ValueError
    out = bytearray()
    for y in range(200):
        if brooks:
            scb, pal = 0, shr_pal(data, 32000 + y * 32)[::-1]
        else:
            scb = data[0x7D00 + y]
            pal = shr_pal(data, 0x7E00 + (scb & 15) * 32)
        last = 0
        for xb in range(160):
            b = data[y * 160 + xb]
            if scb & 0x80:
                for pos in range(4):
                    out += pal[(pos ^ 2) * 4 + ((b >> (6 - 2 * pos)) & 3)]
            else:
                for v in (b >> 4, b & 15):
                    if scb & 0x20:
                        if v == 0:
                            v = last
                        else:
                            last = v
                    out += pal[v]
                    if w == 640:
                        out += pal[v]
    return w, 200, bytes(out)


MAG_DISP = [(0, 2), (0, 4), (0, 8), (1, 0), (1, 2), (2, 0), (2, 2),
            (2, 4), (4, 0), (4, 2), (4, 4), (8, 0), (8, 2), (8, 4),
            (16, 0)]


def mag_scale(v, bits):
    if bits == 8:
        return v
    if bits == 4:
        return (v & 0xF0) | (v >> 4)
    if bits == 3:
        t = v >> 5
        return (t << 5) | (t << 2) | (t >> 1)
    t = v >> 3
    return (t << 3) | (t >> 2)


def ref_mag(data):
    if len(data) < 64 or data[:8] != b"MAKI02  ":
        raise ValueError
    i = data.find(b"\x1a", 12, min(len(data), 4096))
    if i < 0:
        raise ValueError
    hdr = data.find(b"\0", i + 1, min(len(data), 4096))
    if hdr < 0 or hdr + 32 > len(data):
        raise ValueError
    model, flags, mode = data[hdr + 1], data[hdr + 2], data[hdr + 3]
    aspect = 1
    if model == 3:
        if flags in (0x24, 0x34, 0x44):
            raise ValueError
        if flags == 0x14:
            bpp = 8
        elif flags in (0, 4, 0x54):
            bpp = 4
            aspect = 2 if flags == 4 else 1
        else:
            raise ValueError
    elif mode & 0x80:
        bpp = 8
    else:
        bpp = 4
        aspect = 2 if mode & 1 else 1
    left, top, right, bottom = struct.unpack_from("<4H", data, hdr + 4)
    if right < left or bottom < top:
        raise ValueError
    w, hsrc = right - left + 1, bottom - top + 1
    if w > 8192 or hsrc > 8192:
        raise ValueError
    ppb = 8 // bpp
    pl = (left // ppb) & ~3
    pr = ((right // ppb) + 4) & ~3
    bytew = pr - pl
    if not 4 <= bytew <= 16384:
        raise ValueError
    crop = left - pl * ppb
    offa, offb, offp = (struct.unpack_from("<I", data, hdr + 12)[0],
                        struct.unpack_from("<I", data, hdr + 16)[0],
                        struct.unpack_from("<I", data, hdr + 24)[0])
    if offa < 32 or offa > offb or offb > offp or hdr + offp > len(data):
        raise ValueError
    ncols = min(256, (offa - 32) // 3)
    if model == 3:
        bits = 3
    elif model == 0x68:
        bits = 5
    elif model == 0x99 or (bpp == 8 and model != 0x88):
        bits = 8
    else:
        bits = 4
    pal = [bgra(0, 0, 0)] * 256
    for i in range(ncols):
        g, r, b = data[hdr + 32 + 3 * i:hdr + 35 + 3 * i]
        pal[i] = bgra(mag_scale(r, bits), mag_scale(g, bits),
                      mag_scale(b, bits))
    indexed = bytearray(bytew * hsrc)
    action = bytearray(bytew // 4)
    fa, fb, pix = hdr + offa, hdr + offb, hdr + offp
    fa_end, fb_end = hdr + offb, hdr + offp
    mask, outpos, aidx = 0x80, 0, 0
    while outpos < len(indexed):
        if fa >= fa_end:
            raise ValueError
        bit = data[fa] & mask
        mask >>= 1
        if mask == 0:
            mask, fa = 0x80, fa + 1
        if bit:
            if fb >= fb_end:
                raise ValueError
            action[aidx] ^= data[fb]
            fb += 1
        act = action[aidx]
        aidx = (aidx + 1) % (bytew // 4)
        for nib in (act >> 4, act & 15):
            if nib == 0:
                if pix + 2 > len(data):
                    raise ValueError
                indexed[outpos:outpos + 2] = data[pix:pix + 2]
                pix += 2
            else:
                rows, cols = MAG_DISP[nib - 1]
                src = outpos - rows * bytew - cols
                if src >= 0:
                    indexed[outpos:outpos + 2] = indexed[src:src + 2]
            outpos += 2
    out = bytearray()
    for y in range(hsrc):
        for _ in range(aspect):
            for x in range(w):
                px = crop + x
                b = indexed[y * bytew + px // ppb]
                idx = b if bpp == 8 else (b >> 4 if px % 2 == 0 else b & 15)
                out += pal[idx]
    return w, hsrc * aspect, bytes(out), bytew * hsrc + bytew // 4


def ref_tiles(data, gb):
    if len(data) % 16 or not 16 <= len(data) <= 16384 * 16:
        raise ValueError
    n = len(data) // 16
    cols = min(n, 16)
    rows = (n + 15) // 16
    w, h = cols * 8, rows * 8
    pal = pal_bgra(GB_PAL if gb else NES_PAL)
    out = bytearray(pal[0] * (w * h))
    for t in range(n):
        for r in range(8):
            if gb:
                lo, hi = data[t * 16 + 2 * r], data[t * 16 + 2 * r + 1]
            else:
                lo, hi = data[t * 16 + r], data[t * 16 + 8 + r]
            for c in range(8):
                idx = (((hi >> (7 - c)) & 1) << 1) | ((lo >> (7 - c)) & 1)
                x, y = (t % 16) * 8 + c, (t // 16) * 8 + r
                out[(y * w + x) * 4:(y * w + x) * 4 + 4] = pal[idx]
    return w, h, bytes(out)


def ref_xga(data):
    if len(data) == 153600:
        w, h = 320, 240
    elif len(data) == 368640:
        w, h = 384, 480
    else:
        raise ValueError
    out = bytearray()
    for i in range(w * h):
        v = (data[2 * i] << 8) | data[2 * i + 1]
        r, g, b = (v >> 11) & 31, (v >> 5) & 63, v & 31
        out += bgra((r << 3) | (r >> 2), (g << 2) | (g >> 4),
                    (b << 3) | (b >> 2))
    return w, h, bytes(out)


def ref_zx(data):
    if len(data) != 6912:
        raise ValueError
    pal = []
    for bright in (205, 255):
        for r, g, b in ZX_BASE:
            pal.append(bgra(r * bright, g * bright, b * bright))
    out = bytearray()
    for y in range(192):
        for xb in range(32):
            bits = data[((y & 0xC0) << 5) | ((y & 7) << 8) |
                        ((y & 0x38) << 2) | xb]
            attr = data[6144 + (y >> 3) * 32 + xb]
            ink = (attr & 7) + ((attr >> 6) & 1) * 8
            paper = ((attr >> 3) & 7) + ((attr >> 6) & 1) * 8
            for j in range(8):
                out += pal[ink if (bits >> (7 - j)) & 1 else paper]
    return 256, 192, bytes(out)


REFS = {
    "1": ref_sc2,
    "2": lambda d: ref_msx_nibble(d, 256, 128, 0x7680),
    "3": lambda d: ref_msx_nibble(d, 512, 256, 0xFA80),
    "4": ref_sc8,
    "5": lambda d: ref_msx_nibble(d, 256, 128, 0x7680),
    "6": ref_cpc, "7": ref_hgr, "8": ref_shr,
    "9": lambda d: ref_mag(d)[:3],
    "a": lambda d: ref_tiles(d, False),
    "b": lambda d: ref_tiles(d, True),
    "c": ref_xga, "d": ref_zx,
}


def expect_ref(name, mode, data):
    try:
        w, h, pix = REFS[mode](data)
    except Exception:
        expect_fail(name, mode, data)
        return
    work = ref_mag(data)[3] if mode == "9" else 0
    expect_ok(name, mode, data, w, h, pix, work)


# ------------------------------------------------------------ encodeurs
def bsave(payload, end=None):
    if end is None:
        end = len(payload) - 1
    return b"\xfe" + struct.pack("<HHH", 0, end, 0) + payload


def msx_pal_bytes(pal333):
    out = bytearray()
    for r, g, b in pal333:
        out += bytes([(r << 4) | b, g])
    return bytes(out)


def nibble_bytes(rows):
    out = bytearray()
    for row in rows:
        for i in range(0, len(row), 2):
            out.append((row[i] << 4) | row[i + 1])
    return bytes(out)


def cpc_screen(rows, mode):
    scr = bytearray(16384)
    ppb = (2, 4, 8)[mode]
    for y in range(200):
        for xb in range(80):
            pens = rows[y][xb * ppb:(xb + 1) * ppb]
            b = 0
            if mode == 0:
                p0, p1 = pens
                b = ((p0 & 1) << 7) | (((p0 >> 1) & 1) << 3) | \
                    (((p0 >> 2) & 1) << 5) | (((p0 >> 3) & 1) << 1) | \
                    ((p1 & 1) << 6) | (((p1 >> 1) & 1) << 2) | \
                    (((p1 >> 2) & 1) << 4) | ((p1 >> 3) & 1)
            elif mode == 1:
                for i, p in enumerate(pens):
                    b |= ((p & 1) << (7 - i)) | (((p >> 1) & 1) << (3 - i))
            else:
                for i, p in enumerate(pens):
                    b |= (p & 1) << (7 - i)
            scr[(y & 7) * 0x800 + (y >> 3) * 80 + xb] = b
    return bytes(scr)


def amsdos(payload, name=b"ECRAN   SCR"):
    hdr = bytearray(128)
    hdr[1:12] = name[:11]
    hdr[18] = 2
    struct.pack_into("<H", hdr, 21, 0xC000)
    struct.pack_into("<H", hdr, 24, len(payload))
    struct.pack_into("<H", hdr, 67, sum(hdr[:67]))
    return bytes(hdr) + payload



def mag_pack(indexed, bytew, actions=None):
    """Flux flag A/B/pixels pour un tampon d'indices connu.
    actions : liste d'octets d'action par pas de 4 octets (defaut 0)."""
    total = len(indexed)
    steps = total // 4
    if actions is None:
        actions = [0] * steps
    assert len(actions) == steps
    action = bytearray(bytew // 4)
    bits, flagb, pix = [], bytearray(), bytearray()
    outpos = 0
    for s in range(steps):
        aidx = s % (bytew // 4)
        xor = actions[s] ^ action[aidx]
        if xor:
            bits.append(1)
            flagb.append(xor)
            action[aidx] = actions[s]
        else:
            bits.append(0)
        for nib in (actions[s] >> 4, actions[s] & 15):
            if nib == 0:
                pix += indexed[outpos:outpos + 2]
            else:
                rows, cols = MAG_DISP[nib - 1]
                src = outpos - rows * bytew - cols
                want = indexed[outpos:outpos + 2]
                got = indexed[src:src + 2] if src >= 0 else b"\0\0"
                assert got == want, (s, nib, got, want)
            outpos += 2
    flaga = bytearray()
    for i in range(0, len(bits), 8):
        b = 0
        for j, bit in enumerate(bits[i:i + 8]):
            b |= bit << (7 - j)
        flaga.append(b)
    return bytes(flaga), bytes(flagb), bytes(pix)


def mag_file(indexed, bytew, left, top, right, bottom, palette_grb,
             actions=None, model=0, flags=0, mode=0, comment=b"TEST"):
    flaga, flagb, pix = mag_pack(indexed, bytew, actions)
    pal = b"".join(bytes(c) for c in palette_grb)
    offa = 32 + len(pal)
    offb = offa + len(flaga)
    offp = offb + len(flagb)
    hdr = bytearray(32)
    hdr[1], hdr[2], hdr[3] = model, flags, mode
    struct.pack_into("<4H", hdr, 4, left, top, right, bottom)
    struct.pack_into("<I", hdr, 12, offa)
    struct.pack_into("<I", hdr, 16, offb)
    struct.pack_into("<I", hdr, 20, len(flagb))
    struct.pack_into("<I", hdr, 24, offp)
    struct.pack_into("<I", hdr, 28, len(pix))
    return (b"MAKI02  " + b"PC98" + comment + b"\x1a" + bytes(hdr) +
            pal + flaga + flagb + pix)


# ------------------------------------------------------------ tests MSX
def test_msx():
    rng = random.Random(42)
    # SC2 : tables construites, tuile temoin verifiee a la main
    data = bytearray(rng.randrange(256) for _ in range(0x3800))
    # noms : tuile (0,0) -> motif 0 banque 0 ; ligne 0 motif 0 = 10000001,
    # couleur encre 15 fond 4
    data[0x1800] = 0
    data[0] = 0b10000001
    data[0x2000] = 0xF4
    expect_ref("MSX SC2 brut 256x192", "1", bytes(data))
    r = run_asm("1", bytes(data))
    pal = pal_bgra(TMS)
    check("MSX SC2 tuile temoin encre/fond",
          r[1][:32] == pal[15] + pal[4] * 6 + pal[15])
    expect_ref("MSX SC2 BSAVE", "1", bsave(bytes(data), 0x37FF))
    expect_ref("MSX SC2 BSAVE + reliquat", "1",
               bsave(bytes(data) + b"\x00" * 100, 0x37FF))
    expect_fail("MSX SC2 tronque", "1", bytes(data[:0x37FF]))
    expect_fail("MSX SC2 BSAVE tronque vs fin declaree", "1",
                bsave(bytes(data[:1000]), 0x37FF))

    custom333 = [(i % 8, (i * 3) % 8, (i * 5) % 8) for i in range(16)]
    rows5 = idx_pattern(256, 212, 16, 1)
    pix5 = nibble_bytes(rows5)
    expect_ref("MSX SC5 brut palette defaut", "2", pix5)
    payload = bytearray(0x76A0)
    payload[:len(pix5)] = pix5
    payload[0x7680:0x76A0] = msx_pal_bytes(custom333)
    expect_ref("MSX SC5 BSAVE palette embarquee", "2",
               bsave(bytes(payload), 0x769F))
    expect_ref("MSX GE5 BSAVE palette embarquee", "5",
               bsave(bytes(payload), 0x769F))
    expect_ref("MSX SC5 hauteur partielle 100", "2", pix5[:12800])
    expect_fail("MSX SC5 vide", "2", b"")
    expect_fail("MSX SC5 moins d'une ligne", "2", pix5[:127])

    rows7 = idx_pattern(512, 212, 16, 2)
    pix7 = nibble_bytes(rows7)
    expect_ref("MSX SC7 brut palette defaut", "3", pix7)
    payload7 = bytearray(0xFAA0)
    payload7[:len(pix7)] = pix7
    payload7[0xFA80:0xFAA0] = msx_pal_bytes(custom333)
    expect_ref("MSX SC7 BSAVE palette embarquee", "3",
               bsave(bytes(payload7), 0xFA9F))
    expect_ref("MSX SC7 hauteur partielle 106 (corpus)", "3",
               pix7[:27136])

    rows8 = [[(x * 3 + y * 5) % 256 for x in range(256)]
             for y in range(212)]
    pix8 = bytes(v for row in rows8 for v in row)
    expect_ref("MSX SC8 brut GGGRRRBB", "4", pix8)
    expect_ref("MSX SC8 BSAVE", "4", bsave(pix8, len(pix8) - 1))
    # temoin niveaux bleus : octet 0b00000011 -> B niveau 7 -> 255
    r = run_asm("4", bytes([0b11111111, 0b00000011]) + bytes(254))
    check("MSX SC8 temoin blanc + bleu plein",
          r[1][:8] == bgra(255, 255, 255) + bgra(0, 0, 255))


def test_cpc():
    for mode, w, n in ((0, 160, 16), (1, 320, 4), (2, 640, 2)):
        rows = idx_pattern(w, 200, n, mode)
        scr = cpc_screen(rows, mode)
        if mode == 0:
            expect_ref("CPC mode 0 brut repli firmware", "6", scr)
            expect_ref("CPC mode 0 AMSDOS", "6", amsdos(scr))
        inks = [(i * 7 + mode) % 27 for i in range(16)]
        trailer = bytes([mode] + inks + [1])
        expect_ref("CPC mode %d trailer encres" % mode, "6",
                   scr + trailer)
        expect_ref("CPC mode %d AMSDOS+trailer" % mode, "6",
                   amsdos(scr + trailer))
    rows = idx_pattern(160, 200, 16)
    scr = cpc_screen(rows, 0)
    bad = bytearray(amsdos(scr))
    bad[10] ^= 1
    expect_fail("CPC AMSDOS somme fausse", "6", bytes(bad))
    expect_fail("CPC taille inconnue", "6", scr[:-1])
    expect_fail("CPC trailer mode 3", "6",
                scr + bytes([3] + [0] * 17))
    expect_fail("CPC trailer encre 27", "6",
                scr + bytes([0, 27] + [0] * 16))


def test_apple():
    rng = random.Random(7)
    # HGR temoin : ligne 0, octets alternes groupes 0/1
    data = bytearray(8192)
    for xb in range(40):
        data[xb] = 0x55 if xb % 2 == 0 else 0xAA
    expect_ref("Apple HGR motif artefact", "7", bytes(data))
    r = run_asm("7", bytes(data))
    pal = pal_bgra(HGR_PAL)
    # x=0 pair bit 1 isole groupe 0 = violet ; x=8 pair groupe 1 = bleu
    check("Apple HGR temoin violet/bleu",
          r[1][0:4] == pal[1] and r[1][8 * 4:9 * 4] == pal[4],
          "%s %s" % (r[1][0:4].hex(), r[1][32:36].hex()))
    data = bytes(rng.randrange(256) for _ in range(8192))
    expect_ref("Apple HGR aleatoire 8192", "7", data)
    expect_ref("Apple HGR 8184", "7", data[:8184])
    expect_fail("Apple HGR 8183", "7", data[:8183])
    expect_fail("Apple HGR 8193", "7", data + b"\0")

    # SHR 320, palettes par ligne
    def shr_file(scb_fn, pix_fn, brooks=False):
        pix = bytearray(32000)
        for y in range(200):
            for xb in range(160):
                pix[y * 160 + xb] = pix_fn(xb, y)
        if brooks:
            pals = bytearray()
            for y in range(200):
                for i in range(16):
                    v = ((i + y) % 16) << 8 | ((i * 3 + y) % 16) << 4 | \
                        ((i * 7) % 16)
                    pals += struct.pack("<H", v)
            return bytes(pix) + bytes(pals)
        scb = bytes(scb_fn(y) for y in range(200))
        pals = bytearray()
        for p in range(16):
            for i in range(16):
                v = ((i + p) % 16) << 8 | ((i * 5 + p) % 16) << 4 | \
                    ((i * 3) % 16)
                pals += struct.pack("<H", v)
        return bytes(pix) + scb + bytes(56) + bytes(pals)

    expect_ref("Apple SHR 320 palettes SCB", "8",
               shr_file(lambda y: y % 16,
                        lambda xb, y: ((xb + y) % 16) << 4 | (xb * 3 + y) % 16))
    expect_ref("Apple SHR mixte 640/320", "8",
               shr_file(lambda y: (0x80 if y % 2 else 0) | (y % 16),
                        lambda xb, y: (xb * 37 + y * 11) % 256))
    expect_ref("Apple SHR remplissage", "8",
               shr_file(lambda y: 0x20 | (y % 4),
                        lambda xb, y: (5 << 4) if xb == 0 else 0))
    expect_ref("Apple SHR Brooks 3200", "8",
               shr_file(None, lambda xb, y: ((xb + y) % 16) << 4 |
                        (xb + 2 * y) % 16, brooks=True))
    expect_fail("Apple SHR taille inconnue", "8", bytes(32000))


def test_mag():
    rng = random.Random(11)
    pal16 = [((i * 16) % 256, (i * 32) % 256, (255 - i * 16) % 256)
             for i in range(16)]  # GRB
    # 16 couleurs litteral 640x400
    bytew, h = 320, 400
    indexed = bytes(rng.randrange(256) for _ in range(bytew * h))
    expect_ref("MAG 16 couleurs 640x400 litteral", "9",
               mag_file(indexed, bytew, 0, 0, 639, 399, pal16))
    # actions de copie 1/3/4/6/8
    a = bytes(range(16))
    b = bytes(range(16, 32))
    rows = [a, a, a, b, b, a[12:16] + b[0:12],
            b[10:12] * 8, b[10:12] * 8]
    # ligne 6 : copie mot precedent -> dernier mot ligne 5 = b[10:12]
    indexed = b"".join(rows)
    acts = ([0] * 4 + [0x44] * 4 + [0x66] * 4 + [0] * 4 +
            [0x44] * 4 + [0x88] * 4 + [0x11] * 4 + [0x33] * 4)
    expect_ref("MAG actions copie 1/3/4/6/8", "9",
               mag_file(indexed, 16, 0, 0, 31, 7, pal16, acts))
    # action 15 : copie 16 lignes au-dessus
    bytew = 8
    rows = [bytes([y * 8 + i for i in range(8)]) for y in range(16)]
    rows += [rows[0], rows[1]]
    indexed = b"".join(rows)
    acts = [0] * (16 * 2) + [0xFF] * 4
    expect_ref("MAG action copie 15", "9",
               mag_file(indexed, bytew, 0, 0, 15, 17, pal16, acts))
    # 256 couleurs
    pal256 = [((i * 3) % 256, (i * 5) % 256, (i * 7) % 256)
              for i in range(256)]
    indexed = bytes(rng.randrange(256) for _ in range(64 * 48))
    expect_ref("MAG 256 couleurs", "9",
               mag_file(indexed, 64, 0, 0, 63, 47, pal256, mode=0x80))
    # aspect 2:1 + rognage bords non multiples
    bytew = 28
    indexed = bytes(rng.randrange(256) for _ in range(bytew * 16))
    expect_ref("MAG aspect + rognage 48x16->32", "9",
               mag_file(indexed, bytew, 3, 5, 50, 20, pal16, mode=1))
    # modele MSX palette 3 bits
    indexed = bytes(rng.randrange(256) for _ in range(16 * 8))
    expect_ref("MAG MSX palette 3 bits", "9",
               mag_file(indexed, 16, 0, 0, 31, 7, pal16,
                        model=3, flags=0x54))
    expect_fail("MAG YJK refuse", "9",
                mag_file(indexed, 16, 0, 0, 31, 7, pal16,
                         model=3, flags=0x44))
    good = mag_file(indexed, 16, 0, 0, 31, 7, pal16)
    expect_fail("MAG MAKI01 refuse", "9",
                b"MAKI01A " + good[8:])
    expect_fail("MAG tronque flux pixels", "9", good[:-3])
    expect_fail("MAG sans 1A", "9",
                b"MAKI02  PC98" + bytes(80))
    # en-tete mensonger : bord droit < gauche
    bad = bytearray(good)
    hdr = bad.find(b"\0", bad.find(b"\x1a"))
    struct.pack_into("<H", bad, hdr + 8, 0)
    struct.pack_into("<H", bad, hdr + 4, 100)
    expect_fail("MAG bords inverses", "9", bytes(bad))


def test_tiles_xga_zx():
    rng = random.Random(3)
    for mode, gb, name in (("a", False, "NES CHR"), ("b", True, "GB")):
        for n in (1, 3, 16, 17, 256, 512):
            data = bytes(rng.randrange(256) for _ in range(n * 16))
            expect_ref("%s %d tuiles" % (name, n), mode, data)
        expect_fail(name + " taille non multiple 16", mode, bytes(24))
        expect_fail(name + " vide", mode, b"")
    for w, h in ((320, 240), (384, 480)):
        data = bytearray()
        for i in range(w * h):
            v = (i * 37 + (i >> 8)) % 65536
            data += bytes([v >> 8, v & 255])
        expect_ref("Falcon XGA %dx%d RGB565 BE" % (w, h), "c", bytes(data))
    expect_fail("Falcon XGA taille inconnue", "c", bytes(64))
    expect_fail("Falcon XGA 153599", "c", bytes(153599))
    # ZX : attributs varies, flash pose par endroits
    data = bytearray(rng.randrange(256) for _ in range(6912))
    expect_ref("ZX ecran 6912 aleatoire", "d", bytes(data))
    data = bytearray(6912)
    data[6144] = 0x47  # bright, paper 0, ink 7
    for y in range(8):
        off = ((y & 7) << 8)
        data[off] = 0x80
    expect_ref("ZX temoin bright blanc/noir", "d", bytes(data))
    r = run_asm("d", bytes(data))
    check("ZX temoin pixel (0,0) blanc bright, (1,0) noir",
          r[1][:8] == bgra(255, 255, 255) + bgra(0, 0, 0))
    expect_fail("ZX 6911 refuse", "d", bytes(6911))
    expect_fail("ZX 6913 refuse", "d", bytes(6913))



def test_corpus():
    if not os.path.isdir(CORPUS):
        print("INFO corpus absent : %s" % CORPUS)
        return
    # fichier ZX du corpus : contenu 6912 seulement, l'extension du
    # fichier corpus n'est pas reintroduite dans la table des formats
    zx_name = "echantillon." + "scr"
    for mode, name in (("1", "echantillon.sc2"), ("2", "echantillon.sc5"),
                       ("3", "echantillon.sc7"), ("4", "echantillon.sc8"),
                       ("5", "echantillon.ge5"), ("6", "echantillon.cpc"),
                       ("7", "echantillon.hgr"), ("8", "echantillon.shr"),
                       ("9", "echantillon.mag"), ("a", "echantillon.chr"),
                       ("b", "echantillon.gbt"), ("c", "echantillon.xga"),
                       ("d", zx_name)):
        path = os.path.join(CORPUS, name)
        if not os.path.exists(path):
            print("INFO corpus manquant : %s" % name)
            continue
        data = open(path, "rb").read()
        expect_ref("corpus %s (%d o)" % (name, len(data)), mode, data)


def small_samples():
    """Un echantillon valide par format, pour guard/fuzz."""
    rng = random.Random(99)
    pal16 = [((i * 16) % 256, (i * 32) % 256, (255 - i * 16) % 256)
             for i in range(16)]
    mag = mag_file(bytes(rng.randrange(256) for _ in range(16 * 8)),
                   16, 0, 0, 31, 7, pal16)
    return {
        "1": bytes(rng.randrange(256) for _ in range(0x3800)),
        "2": nibble_bytes(idx_pattern(256, 40, 16)),
        "3": nibble_bytes(idx_pattern(512, 40, 16)),
        "4": bytes(rng.randrange(256) for _ in range(256 * 40)),
        "5": nibble_bytes(idx_pattern(256, 40, 16, 3)),
        "6": cpc_screen(idx_pattern(160, 200, 16), 0),
        "7": bytes(rng.randrange(256) for _ in range(8192)),
        "8": bytes(rng.randrange(256) for _ in range(32768)),
        "9": mag,
        "a": bytes(rng.randrange(256) for _ in range(256)),
        "b": bytes(rng.randrange(256) for _ in range(256)),
        "c": bytes(rng.randrange(256) for _ in range(153600)),
        "d": bytes(rng.randrange(256) for _ in range(6912)),
    }


def test_guard():
    samples = small_samples()
    for mode, data in sorted(samples.items()):
        ctx, fmt = MODES[mode]
        rc, out = guard(mode, data)
        kv = parse_guard(out)
        check("guard mode %s valide + registres" % mode,
              rc == 0 and kv.get("rc") == "1" and
              kv.get("detail") == str(75 | ctx << 8) and
              kv.get("fmt") == fmt, out)
        rc, out = guard(mode, data, 16)  # outCap minuscule
        kv = parse_guard(out)
        check("guard mode %s outCap -> 2 detail 16" % mode,
              rc == 0 and kv.get("rc") == "2" and
              int(kv.get("detail", "0")) == (16 | ctx << 8), out)
        rc, out = guard(mode, data, 8 << 20, 8 << 20, 1)  # budget 1
        kv = parse_guard(out)
        check("guard mode %s budget -> 0 detail 33" % mode,
              rc == 0 and kv.get("rc") == "0" and
              int(kv.get("detail", "0")) == (33 | ctx << 8), out)
    # MAG workCap insuffisant -> 3 detail 17, workNeeded exact
    rc, out = guard("9", samples["9"], 8 << 20, 16)
    kv = parse_guard(out)
    check("guard MAG workCap -> 3 detail 17",
          rc == 0 and kv.get("rc") == "3" and
          int(kv.get("detail", "0")) == (17 | 9 << 8) and
          kv.get("workNeeded") == str(16 * 8 + 4), out)


def test_fuzz():
    samples = small_samples()
    rng = random.Random(20261225)
    total = bad = 0
    for mode, data in sorted(samples.items()):
        ctx, _ = MODES[mode]
        cases = []
        # troncatures : bornes + echantillon de longueurs
        lens = {0, 1, 2, 3, 7, 8, 16, 31, 32, 33, 64, 100,
                len(data) // 3, len(data) // 2, len(data) - 2,
                len(data) - 1}
        for n in sorted(x for x in lens if 0 <= x < len(data)):
            cases.append(data[:n])
        # mutations d'octets (en-tete et corps)
        for _ in range(28):
            d = bytearray(data)
            for _ in range(rng.randrange(1, 9)):
                d[rng.randrange(len(d))] = rng.randrange(256)
            cases.append(bytes(d))
        # mutations ciblees en-tete
        for _ in range(12):
            d = bytearray(data)
            for _ in range(rng.randrange(1, 6)):
                d[rng.randrange(min(64, len(d)))] = rng.randrange(256)
            cases.append(bytes(d))
        for d in cases:
            total += 1
            try:
                rc, out = guard(mode, d)
            except subprocess.TimeoutExpired:
                bad += 1
                print("ECHEC fuzz mode %s timeout" % mode)
                continue
            kv = parse_guard(out)
            detail = int(kv.get("detail", "-1"))
            ok = (rc == 0 and kv.get("rc") in ("0", "1", "2", "3") and
                  detail >> 8 == ctx and
                  (detail & 255) in (75, 16, 17, 33))
            if not ok:
                bad += 1
                print("ECHEC fuzz mode %s rc=%s out=%s" % (mode, rc, out))
    check("fuzz guard mutations/troncatures (%d cas)" % total, bad == 0,
          "%d mauvais" % bad)
    # octets aleatoires purs, tailles variees, tous formats
    total = bad = 0
    for mode in sorted(samples):
        ctx, _ = MODES[mode]
        for n in (0, 1, 17, 100, 1000, 6912, 16384):
            d = bytes(rng.randrange(256) for _ in range(n))
            total += 1
            rc, out = guard(mode, d)
            kv = parse_guard(out)
            detail = int(kv.get("detail", "-1"))
            if not (rc == 0 and kv.get("rc") in ("0", "1", "2", "3")
                    and detail >> 8 == ctx):
                bad += 1
                print("ECHEC fuzz aleatoire mode %s n=%d %s" % (mode, n, out))
    check("fuzz guard aleatoire (%d cas)" % total, bad == 0,
          "%d mauvais" % bad)


def main():
    build()
    test_msx()
    test_cpc()
    test_apple()
    test_mag()
    test_tiles_xga_zx()
    test_corpus()
    test_guard()
    test_fuzz()
    print("== %d controles, %d echec(s)" % (CHECKS[0], len(FAILS)))
    if FAILS:
        print("ECHECS :", ", ".join(FAILS))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
