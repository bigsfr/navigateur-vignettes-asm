#!/usr/bin/env python3
"""Preuves PSP maison (psp.inc, DecodePspNative, detail 43).

Reference Python independante : parseur de blocs PSP ecrit depuis la
specification publique recoupee sur chat.psp (zlib pour le LZ77, PIL
seulement en contre-epreuve du composite JPEG), compare pixel a pixel
(BGRA) au harnais assembleur ELF vrai (tests/harness_psp.asm, memes
sources decoders.inc + psp.inc que le binaire Windows).

Couverture : corpus chat.psp (couche exacte gris+masque, miniature
composite, JPEG composite, replis apres corruption), synthetiques
gris/palette 1/4/8, gris 16, RVB entrelace/plans types/plans DIB,
RVBA, compressions aucune/RLE (3 variantes essayees)/LZ77 (zlib,
DEFLATE brut, stored, fixed, dynamic), multi-couches, couche cachee,
rect decale/rogné, opacite, blocs inconnus, versions, outCap/workCap
aux bornes exactes, budget detail 33. Fuzz guard (pages PROT_NONE,
entree/sortie/work colles a la garde) : troncatures, mutations
aleatoires graine fixe, longueurs de blocs falsifiees, ordures signees.

Reel prouve le 2026-12-25 (tests/test_psp_reel.py, fichiers v4
2000x1454 et 1680x1050 de Jerome) : 24 bits, planeCount=1, canaux
(bitmap 0, canal 1=R/2=V/3=B), RLE compte exact, haut vers bas,
miniature JPEG 200x145/125 en contre-epreuve. Limites restantes :
entrelace BGR/BGRA, plans repetes B,V,R, alpha canal 4 et 48/64 bits
sont des lectures de specification non prouvees par un fichier reel ;
les synthetiques prouvent le code, pas le format sur ces points.
Melange de couche ignore hors composite.

Usage : python3 tests/test_psp_v41.py
"""
import hashlib
import io
import os
import random
import struct
import subprocess
import sys
import time
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CORPUS = os.path.join(os.environ.get("NAV_CORPUS", os.path.join(os.path.dirname(os.path.abspath(__file__)), "corpus-local")), "chat.psp")
TMP = "/tmp/psp-test-v41"
FAILS = []
CHECKS = [0]


def check(name, cond, detail=""):
    CHECKS[0] += 1
    print(("OK   " if cond else "ECHEC") + " " + name +
          (" " + detail if detail else ""))
    if not cond:
        FAILS.append(name)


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
    uint32_t scaleDenom, fmt; uint64_t outCap; uint64_t workNeeded;
    uint32_t detail; uint32_t pad; int64_t budget; uint64_t deadline;
    uint64_t diag0; uint64_t diag1; uint8_t reserved[24];
} Info;
extern __attribute__((ms_abi)) int DecodePspNative(
    const uint8_t*, uint64_t, uint32_t, Info*);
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
    if (argc < 2) return 2;
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror("fopen"); return 2; }
    fseek(f, 0, SEEK_END); long len = ftell(f); fseek(f, 0, SEEK_SET);
    if (len < 0) len = 0;
    uint8_t *buf = guard_alloc(len > 0 ? len : 1, len > 0 ? len : 0);
    if (len > 0 && fread(buf, 1, len, f) != (size_t)len) return 2;
    fclose(f);
    size_t pixCap = argc > 2 ? strtoull(argv[2], NULL, 10) : (32u << 20);
    size_t workCap = argc > 3 ? strtoull(argv[3], NULL, 10) : (32u << 20);
    uint8_t *pix = guard_alloc(pixCap ? pixCap : 1, pixCap);
    uint8_t *work = guard_alloc(workCap ? workCap : 1, workCap);
    Info info; memset(&info, 0, sizeof(info));
    info.outPtr = pix; info.outCap = pixCap;
    info.workPtr = work; info.workSize = workCap;
    int rc = DecodePspNative(buf, len, 160, &info);
    printf("rc=%d src=%ux%u out=%ux%u detail=%u fmt=%c workNeeded=%llu\n",
           rc, info.srcW, info.srcH, info.outW, info.outH, info.detail,
           info.fmt ? (char)info.fmt : '-',
           (unsigned long long)info.workNeeded);
    return (rc >= 0 && rc <= 3) ? 0 : 1;
}
"""


def build():
    os.makedirs(TMP, exist_ok=True)
    subprocess.run(["nasm", "-f", "elf64", "-i", ROOT + "/",
                    "tests/harness_psp.asm", "-o", TMP + "/harness.o"],
                   cwd=ROOT, check=True)
    subprocess.run(["ld", TMP + "/harness.o", "-o", TMP + "/harness"],
                   check=True)
    subprocess.run(["nasm", "-f", "elf64", "-DPSP_GUARD", "-i", ROOT + "/",
                    "tests/harness_psp.asm", "-o", TMP + "/guard.o"],
                   cwd=ROOT, check=True)
    with open(TMP + "/guard.c", "w") as f:
        f.write(GUARD_C)
    subprocess.run(["gcc", "-O2", TMP + "/guard.c", TMP + "/guard.o",
                    "-o", TMP + "/guard"], check=True, capture_output=True)


def run_asm(data, out_cap=0, work=0, budget=0, name="x.psp"):
    path = os.path.join(TMP, name)
    with open(path, "wb") as f:
        f.write(data)
    out = path + ".out"
    p = subprocess.run([TMP + "/harness", path, out, "160",
                        str(out_cap), str(work), str(budget)],
                       capture_output=True, timeout=20)
    if p.returncode != 0:
        return None
    d = open(out, "rb").read()
    hdr = struct.unpack("<12q", d[:96])
    keys = ("rc", "srcW", "srcH", "outW", "outH", "scale", "fmt",
            "detail", "workNeeded", "diag0", "diag1", "budget")
    return dict(zip(keys, hdr)), d[96:]


def run_guard(data, out_cap=None, work=None):
    path = os.path.join(TMP, "fuzz.psp")
    with open(path, "wb") as f:
        f.write(data)
    args = [TMP + "/guard", path]
    if out_cap is not None:
        args.append(str(out_cap))
    if work is not None:
        args.append(str(work))
    p = subprocess.run(args, capture_output=True, timeout=20)
    return p


def mul255(a, m):
    return (a * m + 127) // 255


# ------------------------------------------------- reference corpus (parse)
def parse_blocks(data, start, end):
    """[(type, data_start, data_end)] blocs ~BK dans [start,end)."""
    out = []
    pos = start
    while pos + 10 <= end:
        marker, typ, length = struct.unpack("<IHI", data[pos:pos + 10])
        assert marker == 0x004B427E, (pos, hex(marker))
        assert pos + 10 + length <= end, (pos, typ, length)
        out.append((typ, pos + 10, pos + 10 + length))
        pos += 10 + length
    assert pos == end, (pos, end)
    return out


def ref_channel(data, start, end):
    chunk, comp, dib, typ = struct.unpack("<IIII", data[start:start + 16])
    assert chunk == 16 and start + chunk + comp == end
    raw = zlib.decompress(data[start + chunk:start + chunk + comp])
    return typ, raw, start + chunk, comp


def ref_corpus(data):
    assert data[:27] == b"Paint Shop Pro Image File\n\x1a"
    major, minor = struct.unpack("<HH", data[32:36])
    top = parse_blocks(data, 36, len(data))
    ref = {"major": major, "minor": minor, "top": top}
    for typ, s, e in top:
        if typ == 0:
            d = data[s:e]
            ref["w"], ref["h"] = struct.unpack("<ii", d[4:12])
            ref["comp"], ref["bit"], ref["plane"] = \
                struct.unpack("<HHH", d[21:27])
            ref["colors"] = struct.unpack("<I", d[27:31])[0]
            ref["grey"] = d[31]
        elif typ == 2:
            cnt = struct.unpack("<I", data[s + 4:s + 8])[0]
            ref["palette"] = [tuple(data[s + 8 + i * 4:s + 11 + i * 4])
                              for i in range(cnt)]
        elif typ == 16:
            sub = parse_blocks(data, s + 8, e)
            ref["comp_sub"] = sub
            for st, ss, se in sub:
                if st == 9:
                    tsub = parse_blocks(data, ss + 8, se)
                    for tt, ts, te in tsub:
                        if tt == 2:
                            cnt = struct.unpack(
                                "<I", data[ts + 4:ts + 8])[0]
                            ref["thumb_palette"] = [
                                tuple(data[ts + 8 + i * 4:ts + 11 + i * 4])
                                for i in range(cnt)]
                        elif tt == 5:
                            ref["thumb_chan"] = ref_channel(data, ts, te)
                elif st == 18:
                    chunk, clen = struct.unpack("<II", data[ss:ss + 8])
                    ref["jpeg"] = data[ss + chunk:ss + chunk + clen]
        elif typ == 3:
            layers = parse_blocks(data, s, e)
            ref["layers"] = layers
            lt, ls, le = layers[0]
            assert lt == 4
            chunk = struct.unpack("<I", data[ls:ls + 4])[0]
            namelen = struct.unpack("<H", data[ls + 4:ls + 6])[0]
            ref["layer_name"] = data[ls + 6:ls + 6 + namelen]
            base = ls + 6 + namelen
            ref["layer_type"] = data[base]
            ref["layer_rect"] = struct.unpack("<4i", data[base + 1:base + 17])
            ref["layer_opacity"] = data[base + 33]
            ref["layer_flags"] = data[base + 35]
            chans = parse_blocks(data, ls + chunk + 8, le)
            ref["layer_chans"] = [ref_channel(data, cs, ce)
                                  for ct, cs, ce in chans if ct == 5]
    w, h = ref["w"], ref["h"]
    grey = ref["layer_chans"][0][1]
    mask = ref["layer_chans"][1][1]
    assert len(grey) == len(mask) == w * h
    ref["layer_bgra"] = b"".join(bytes([g, g, g, m])
                                 for g, m in zip(grey, mask))
    idx = ref["thumb_chan"][1]
    pal = ref["thumb_palette"]
    ref["thumb_bgra"] = b"".join(
        bytes([pal[i][2], pal[i][1], pal[i][0], 255]) for i in idx)
    return ref


def rebuild_top(data, keep_types, composite_sub_keep=None):
    """Reconstruit un PSP avec seulement certains blocs de tete."""
    out = bytearray(data[:36])
    for typ, s, e in parse_blocks(data, 36, len(data)):
        if typ not in keep_types:
            continue
        if typ == 16 and composite_sub_keep is not None:
            bank = bytearray(data[s:s + 8])
            for st, ss, se in parse_blocks(data, s + 8, e):
                if st in composite_sub_keep:
                    bank += data[ss - 10:se]
            out += struct.pack("<IHI", 0x004B427E, 16, len(bank)) + bank
        else:
            out += data[s - 10:e]
    return bytes(out)


# ------------------------------------------------------- encodeur synthetique
def blk(typ, data):
    return struct.pack("<IHI", 0x004B427E, typ, len(data)) + data


def image_attr(w, h, comp, bit, plane, colors, grey, layers):
    d = bytearray(46)
    struct.pack_into("<Iii", d, 0, 46, w, h)
    struct.pack_into("<d", d, 12, 150.0)
    d[20] = 1
    struct.pack_into("<HHH", d, 21, comp, bit, plane)
    struct.pack_into("<I", d, 27, colors)
    d[31] = grey
    struct.pack_into("<I", d, 32, w * h)
    struct.pack_into("<HHH", d, 40, layers, 1, 0x0500)
    return blk(0, bytes(d))


def palette_block(pal):
    data = struct.pack("<II", 8, len(pal)) + b"".join(
        bytes([r, g, b, 0]) for r, g, b in pal)
    return blk(2, data)


def rle_encode(raw, mode):
    out = bytearray()
    i = 0
    maxrun = 127 if mode == 1 else 128
    while i < len(raw):
        run = 1
        while i + run < len(raw) and raw[i + run] == raw[i] and run < maxrun:
            run += 1
        if run >= 3 or (mode == 2 and run >= 2):
            if mode == 0:
                out += bytes([0x80 | (run - 1), raw[i]])
            elif mode == 1:
                out += bytes([0x80 | run, raw[i]])
            else:
                out += bytes([257 - run, raw[i]])
            i += run
        else:
            start = i
            i += 1
            while i < len(raw) and i - start < maxrun:
                r = 1
                while i + r < len(raw) and raw[i + r] == raw[i] and r < 3:
                    r += 1
                if r >= 3:
                    break
                i += 1
            lit = raw[start:i]
            if mode == 0 or mode == 2:
                out.append(len(lit) - 1)
            else:
                out.append(len(lit))
            out += lit
    if mode == 2:
        out.append(128)           # nop PackBits final
    return bytes(out)


def compress_raw(raw, comp, rle_mode=0, zlib_kw=None, raw_deflate=False,
                 corrupt_adler=False):
    if comp == 0:
        return raw
    if comp == 1:
        return rle_encode(raw, rle_mode)
    if comp == 2:
        if raw_deflate:
            co = zlib.compressobj(6, zlib.DEFLATED, -15)
            return co.compress(raw) + co.flush()
        kw = dict(zlib_kw or {})
        if "strategy" in kw:
            co = zlib.compressobj(kw.pop("level", 6), zlib.DEFLATED, 15,
                                  8, kw.pop("strategy"))
            data = co.compress(raw) + co.flush()
        else:
            data = zlib.compress(raw, **kw)
        if corrupt_adler:
            data = data[:-1] + bytes([data[-1] ^ 0xFF])
        return data
    raise ValueError(comp)


def channel_block(typ, raw, comp, **kw):
    payload = kw.pop("payload", None)
    if payload is None:
        payload = compress_raw(raw, comp, **kw)
    return blk(5, struct.pack("<IIII", 16, len(payload), 0, typ) + payload)


def layer_block(name, rect, channels, opacity=255, flags=1, typ=1, blend=0):
    name_b = name.encode()
    info = bytearray()
    info += struct.pack("<IH", 0, len(name_b)) + name_b
    info.append(typ)
    info += struct.pack("<4i", *rect)
    info += struct.pack("<4i", *rect)
    info += bytes([opacity, blend, flags, 0, 0])
    info += b"\0" * 32
    info += bytes([1, 0, 0]) + struct.pack("<H", 0)
    info += bytes([0, 255, 255, 0]) * 10
    struct.pack_into("<I", info, 0, len(info))
    # en-tete reel : chunkSize, compte bitmaps, compte canaux (1/3 sur
    # les PSP v4 RVB, 2/2 sur chat gris+masque) ; bitmaps ignore ici.
    header = struct.pack("<IHH", 8, 1, len(channels))
    return blk(4, bytes(info) + header + b"".join(channels))


def composite_block(w, h, attrs, thumb=None, jpeg=None):
    """attrs: [(bit,comp,plane,colors,grey)] ; thumb: (palette|None, [canaux])"""
    bank = bytearray(struct.pack("<II", 8, len(attrs)))
    for bit, comp, plane, colors, grey in attrs:
        d = bytearray(24)
        struct.pack_into("<Iii", d, 0, 24, w, h)
        struct.pack_into("<HHH", d, 12, bit, comp, plane)
        struct.pack_into("<I", d, 18, colors)
        struct.pack_into("<H", d, 22, grey)
        bank += blk(17, bytes(d))
    if thumb is not None:
        pal, chans = thumb
        body = struct.pack("<IHH", 8, 1, 1)
        if pal is not None:
            body += palette_block(pal)
        body += b"".join(chans)
        bank += blk(9, body)
    if jpeg is not None:
        bank += blk(18, struct.pack("<II", 14, len(jpeg)) +
                    struct.pack("<IH", 0, 8) + jpeg)
    return blk(16, bytes(bank))


def build_psp(w, h, comp=0, bit=8, plane=1, colors=256, grey=1,
              palette=None, layers=(), composite=None, major=5, minor=0,
              extra=(), order=("image", "extra", "composite", "palette",
                                 "layers")):
    parts = {
        "image": image_attr(w, h, comp, bit, plane, colors, grey,
                            len(layers)),
        "extra": b"".join(extra),
        "composite": composite or b"",
        "palette": palette_block(palette) if palette is not None else b"",
        "layers": blk(3, b"".join(layers)) if layers else b"",
    }
    head = b"Paint Shop Pro Image File\n\x1a" + b"\0" * 5
    head += struct.pack("<HH", major, minor)
    return head + b"".join(parts[k] for k in order)


def bgra(pixels):
    return b"".join(bytes(p) for p in pixels)


def expect_ok(name, data, expected, route=None, dims=None):
    r = run_asm(data)
    if r is None:
        check(name, False, "harnais en echec")
        return None
    hdr, pix = r
    ok = hdr["rc"] == 1 and pix == expected
    if route is not None:
        ok = ok and hdr["detail"] == 43 + (route << 8)
    if dims is not None:
        ok = ok and (hdr["srcW"], hdr["srcH"]) == dims and \
            (hdr["outW"], hdr["outH"]) == dims
    check(name, ok, "rc=%d detail=%d src=%dx%d out=%dx%d sha=%s" % (
        hdr["rc"], hdr["detail"], hdr["srcW"], hdr["srcH"],
        hdr["outW"], hdr["outH"], hashlib.sha256(pix).hexdigest()[:12]))
    return hdr


def expect_fail(name, data, detail_low=43):
    r = run_asm(data)
    if r is None:
        check(name, False, "harnais en echec")
        return
    hdr, _ = r
    check(name, hdr["rc"] == 0 and (hdr["detail"] & 0xFF) == detail_low,
          "rc=%d detail=%d" % (hdr["rc"], hdr["detail"]))


def corpus_tests():
    data = open(CORPUS, "rb").read()
    ref = ref_corpus(data)
    check("corpus en-tete", (ref["major"], ref["minor"]) == (5, 0) and
          (ref["w"], ref["h"], ref["comp"], ref["bit"], ref["plane"],
           ref["colors"], ref["grey"]) == (77, 106, 2, 8, 1, 256, 1),
          "v%d.%d %dx%d comp=%d bit=%d" % (ref["major"], ref["minor"],
                                            ref["w"], ref["h"], ref["comp"],
                                            ref["bit"]))
    check("corpus couche", ref["layer_name"] == b"Layer1" and
          ref["layer_rect"] == (0, 0, 77, 106) and
          ref["layer_opacity"] == 255 and ref["layer_flags"] & 1 and
          [c[0] for c in ref["layer_chans"]] == [0, 1] and
          ref["thumb_chan"][0] == 5,
          "canaux couche 0/1, miniature 5")
    hdr = expect_ok("corpus couche exacte (route 1)", data,
                    ref["layer_bgra"], route=1, dims=(77, 106))
    if hdr:
        check("corpus diag", hdr["diag0"] == 1 and hdr["diag1"] == 7 and
              hdr["fmt"] == ord('p') and hdr["scale"] == 1,
              "couches=%d routes=%d" % (hdr["diag0"], hdr["diag1"]))
    expect_ok("corpus sans composite (route 1)",
              rebuild_top(data, {0, 1, 2, 3, 10}), ref["layer_bgra"],
              route=1, dims=(77, 106))
    expect_ok("corpus sans couches, miniature (route 2)",
              rebuild_top(data, {0, 1, 2, 10, 16}), ref["thumb_bgra"],
              route=2, dims=(77, 106))
    # JPEG composite seul, contre-epreuve PIL a tolerance d'IDCT pres
    jpeg_only = rebuild_top(data, {0, 2, 16}, composite_sub_keep={17, 18})
    r = run_asm(jpeg_only)
    try:
        from PIL import Image
        im = Image.open(io.BytesIO(ref["jpeg"])).convert("RGBA")
        rgba = im.tobytes()
        exp = bytearray(len(rgba))
        exp[0::4] = rgba[2::4]
        exp[1::4] = rgba[1::4]
        exp[2::4] = rgba[0::4]
        exp[3::4] = rgba[3::4]
        if r is None:
            check("corpus JPEG composite (route 3)", False, "harnais")
        else:
            hdr, pix = r
            diff = max(abs(a - b) for a, b in zip(pix, exp)) \
                if len(pix) == len(exp) else 999
            check("corpus JPEG composite (route 3)",
                  hdr["rc"] == 1 and hdr["detail"] == 43 + (3 << 8) and
                  diff <= 3,
                  "rc=%d detail=%d ecart max PIL=%d" %
                  (hdr["rc"], hdr["detail"], diff))
    except ImportError:
        check("corpus JPEG composite (route 3)", r is not None and
              r[0]["rc"] == 1, "PIL absent, rc seulement")
    # corruption Adler du canal couche 0 -> repli miniature
    bad = bytearray(data)
    _, _, payload_off, comp_len = ref["layer_chans"][0]
    bad[payload_off + comp_len - 1] ^= 0xFF
    expect_ok("corpus couche corrompue -> miniature", bytes(bad),
              ref["thumb_bgra"], route=2, dims=(77, 106))
    # bornes outCap/workCap/budget
    need_out = 77 * 106 * 4
    r = run_asm(data, out_cap=need_out - 1)
    check("corpus outCap-1 -> rc2 detail16",
          r is not None and r[0]["rc"] == 2 and
          (r[0]["detail"] & 0xFF) == 16 and r[0]["srcW"] == 77,
          str(r[0]) if r else "harnais")
    r = run_asm(data, out_cap=need_out)
    check("corpus outCap exact -> rc1",
          r is not None and r[0]["rc"] == 1)
    r = run_asm(data, work=1)
    work_need = r[0]["workNeeded"] if r else 0
    check("corpus work=1 -> rc3 detail17 workNeeded",
          r is not None and r[0]["rc"] == 3 and
          (r[0]["detail"] & 0xFF) == 17 and
          work_need == 8192 + 4 * 77 * 106,
          "workNeeded=%d" % work_need)
    r = run_asm(data, work=work_need - 1)
    check("corpus workNeeded-1 -> rc3",
          r is not None and r[0]["rc"] == 3)
    r = run_asm(data, work=work_need)
    check("corpus workNeeded exact -> rc1",
          r is not None and r[0]["rc"] == 1 and r[1] == ref["layer_bgra"])
    r = run_asm(data, budget=1000)
    check("corpus budget 1000 -> rc0 detail33",
          r is not None and r[0]["rc"] == 0 and
          (r[0]["detail"] & 0xFF) == 33,
          "detail=%d" % (r[0]["detail"] if r else -1))
    # guard aux bornes exactes (sortie/work colles a PROT_NONE)
    p = run_guard(data, need_out, work_need)
    check("corpus guard bornes exactes", p.returncode == 0 and
          b"rc=1" in p.stdout, p.stdout.decode(errors="replace").strip())
    t0 = time.time()
    for _ in range(20):
        run_asm(data)
    print("INFO corpus 20 decodages harnais : %.3f s" % (time.time() - t0))
    return data, ref


def synthetic_tests():
    rnd = random.Random(41)
    # gris 8, aucune compression, masque transparence
    w, h = 13, 7
    grey = bytes(rnd.randrange(256) for _ in range(w * h))
    mask = bytes(rnd.choice([0, 64, 128, 200, 255]) for _ in range(w * h))
    exp = bgra([(g, g, g, m) for g, m in zip(grey, mask)])
    for comp, kw in [(0, {}), (1, {}), (1, {"rle_mode": 1}),
                     (1, {"rle_mode": 2}), (2, {}),
                     (2, {"raw_deflate": True}),
                     (2, {"zlib_kw": {"level": 0}}),
                     (2, {"zlib_kw": {"level": 9,
                                       "strategy": zlib.Z_FIXED}})]:
        chans = [channel_block(0, grey, comp, **kw),
                 channel_block(1, mask, comp, **kw)]
        data = build_psp(w, h, comp=comp,
                         layers=[layer_block("L", (0, 0, w, h), chans)])
        expect_ok("synth gris8+masque comp=%d %s" % (comp, kw), data, exp,
                  route=1, dims=(w, h))
    # palette 8 / 4 / 1, gris 4/1 sans palette
    pal = [(255, 0, 0), (0, 255, 0), (0, 0, 255), (10, 20, 30)] + \
        [(i, i, i) for i in range(252)]
    idx = bytes(rnd.randrange(4) for _ in range(w * h))
    exp = bgra([(pal[i][2], pal[i][1], pal[i][0], 255) for i in idx])
    data = build_psp(w, h, comp=2, grey=0, palette=pal,
                     layers=[layer_block("L", (0, 0, w, h),
                                         [channel_block(0, idx, 2)])])
    expect_ok("synth palette8 LZ77", data, exp, route=1)
    # 4 bits packe, ligne impaire
    w4, h4 = 11, 5
    vals = [rnd.randrange(16) for _ in range(w4 * h4)]
    row = (w4 + 1) // 2
    packed = bytearray()
    for y in range(h4):
        for x in range(0, w4, 2):
            hi = vals[y * w4 + x]
            lo = vals[y * w4 + x + 1] if x + 1 < w4 else 0
            packed.append(hi << 4 | lo)
    assert len(packed) == row * h4
    exp = bgra([(pal[v][2], pal[v][1], pal[v][0], 255) for v in vals])
    data = build_psp(w4, h4, comp=0, bit=4, colors=16, grey=0,
                     palette=pal[:16],
                     layers=[layer_block("L", (0, 0, w4, h4),
                                         [channel_block(0, bytes(packed),
                                                        0)])])
    expect_ok("synth palette4 packee", data, exp, route=1)
    exp = bgra([(v * 17, v * 17, v * 17, 255) for v in vals])
    data = build_psp(w4, h4, comp=0, bit=4, colors=16, grey=1,
                     layers=[layer_block("L", (0, 0, w4, h4),
                                         [channel_block(0, bytes(packed),
                                                        0)])])
    expect_ok("synth gris4 sans palette", data, exp, route=1)
    # 1 bit
    w1, h1 = 13, 3
    bits = [rnd.randrange(2) for _ in range(w1 * h1)]
    packed = bytearray()
    for y in range(h1):
        for x in range(0, w1, 8):
            byte = 0
            for k in range(8):
                if x + k < w1 and bits[y * w1 + x + k]:
                    byte |= 1 << (7 - k)
            packed.append(byte)
    exp = bgra([(b * 255, b * 255, b * 255, 255) for b in bits])
    data = build_psp(w1, h1, comp=1, bit=1, colors=2, grey=1,
                     layers=[layer_block("L", (0, 0, w1, h1),
                                         [channel_block(0, bytes(packed),
                                                        1)])])
    expect_ok("synth gris1 RLE", data, exp, route=1)
    # gris 16
    samples = [rnd.randrange(65536) for _ in range(w * h)]
    raw = b"".join(struct.pack("<H", s) for s in samples)
    exp = bgra([(s >> 8, s >> 8, s >> 8, 255) for s in samples])
    data = build_psp(w, h, comp=2, bit=16, colors=65536, grey=1,
                     layers=[layer_block("L", (0, 0, w, h),
                                         [channel_block(0, raw, 2)])])
    expect_ok("synth gris16", data, exp, route=1)
    # RVB entrelace BGR + masque
    rgb = [(rnd.randrange(256), rnd.randrange(256), rnd.randrange(256))
           for _ in range(w * h)]
    raw = b"".join(bytes([b, g, r]) for r, g, b in rgb)
    exp = bgra([(b, g, r, m) for (r, g, b), m in zip(rgb, mask)])
    chans = [channel_block(0, raw, 2), channel_block(1, mask, 2)]
    data = build_psp(w, h, comp=2, bit=24, plane=3, colors=1 << 24,
                     grey=0,
                     layers=[layer_block("L", (0, 0, w, h), chans)])
    expect_ok("synth RVB24 entrelace BGR+masque", data, exp, route=1)
    # RVB plans types 0,1,2 = R,V,B
    planes = [bytes(p[i] for p in rgb) for i in range(3)]
    chans = [channel_block(t, planes[t], 0) for t in range(3)]
    exp = bgra([(b, g, r, 255) for r, g, b in rgb])
    data = build_psp(w, h, comp=0, bit=24, plane=3, colors=1 << 24,
                     grey=0,
                     layers=[layer_block("L", (0, 0, w, h), chans)])
    expect_ok("synth RVB plans types R,V,B", data, exp, route=1)
    # RVB plans repetes type 0 = B,V,R
    chans = [channel_block(0, planes[2], 1), channel_block(0, planes[1], 1),
             channel_block(0, planes[0], 1)]
    data = build_psp(w, h, comp=1, bit=24, plane=3, colors=1 << 24,
                     grey=0,
                     layers=[layer_block("L", (0, 0, w, h), chans)])
    expect_ok("synth RVB plans DIB B,V,R RLE", data, exp, route=1)
    # RVBA32 entrelace, alpha reel puis alpha tout-zero = opaque
    rgba = [(rnd.randrange(256), rnd.randrange(256), rnd.randrange(256),
             rnd.randrange(256)) for _ in range(w * h)]
    raw = b"".join(bytes([b, g, r, a]) for r, g, b, a in rgba)
    exp = bgra([(b, g, r, a) for r, g, b, a in rgba])
    data = build_psp(w, h, comp=2, bit=32, plane=4, colors=1 << 24,
                     grey=0,
                     layers=[layer_block("L", (0, 0, w, h),
                                         [channel_block(0, raw, 2)])])
    expect_ok("synth RVBA32 entrelace", data, exp, route=1)
    raw0 = b"".join(bytes([b, g, r, 0]) for r, g, b, a in rgba)
    exp = bgra([(b, g, r, 255) for r, g, b, a in rgba])
    data = build_psp(w, h, comp=0, bit=32, plane=4, colors=1 << 24,
                     grey=0,
                     layers=[layer_block("L", (0, 0, w, h),
                                         [channel_block(0, raw0, 0)])])
    expect_ok("synth RVBA32 alpha zero=opaque", data, exp, route=1)
    # --- encodage reel v4 (2026-12-25) : planeCount=1, canal WORD haut
    # (0,1)=R (0,2)=V (0,3)=B, RLE compte exact (mode 1)
    chans = [channel_block((t + 1) << 16, planes[t], 1, rle_mode=1)
             for t in range(3)]
    exp = bgra([(b, g, r, 255) for r, g, b in rgb])
    data = build_psp(w, h, comp=1, bit=24, plane=1, colors=1 << 24,
                     grey=0, major=4,
                     layers=[layer_block("Arriere-plan", (0, 0, w, h),
                                         chans)])
    expect_ok("synth RVB reel v4 plans=1 canaux hauts RLE exact",
              data, exp, route=1, dims=(w, h))
    # + transparence bitmap1, utilisateur bitmap2, selection bitmap3,
    # doublon R (premier gagne)
    chans = [channel_block(1 << 16, planes[0], 0),
             channel_block(1 << 16, bytes(w * h), 0),
             channel_block(2 << 16, planes[1], 0),
             channel_block(3 << 16, planes[2], 0),
             channel_block(1, mask, 0),
             channel_block(2, bytes([9] * (w * h)), 0),
             channel_block(3, bytes([9] * (w * h)), 0)]
    # masque utilisateur (role 4) applique aussi a l'alpha, apres la
    # transparence, dans l'ordre des canaux (comportement v41 conserve)
    exp = bgra([(b, g, r, mul255(m, 9))
                for (r, g, b), m in zip(rgb, mask)])
    data = build_psp(w, h, comp=0, bit=24, plane=1, colors=1 << 24,
                     grey=0, major=4,
                     layers=[layer_block("L", (0, 0, w, h), chans)])
    expect_ok("synth RVB reel + masques bitmap 1/2/3 + doublon R",
              data, exp, route=1)
    # 32 bits plans=1, canaux hauts R,V,B,A
    planes32 = [bytes(px[i] for px in rgba) for i in range(4)]
    chans = [channel_block((t + 1) << 16, planes32[t], 2)
             for t in range(4)]
    exp = bgra([(b, g, r, a) for r, g, b, a in rgba])
    data = build_psp(w, h, comp=2, bit=32, plane=1, colors=1 << 24,
                     grey=0,
                     layers=[layer_block("L", (0, 0, w, h), chans)])
    expect_ok("synth RVBA32 plans=1 canaux hauts R,V,B,A", data, exp,
              route=1)
    # meme chose en RLE exact : 4 descripteurs + L_TMP0 mode RLE ne
    # doivent pas se marcher dessus (bug descripteurs v41-v50)
    chans = [channel_block((t + 1) << 16, planes32[t], 1, rle_mode=1)
             for t in range(4)]
    data = build_psp(w, h, comp=1, bit=32, plane=1, colors=1 << 24,
                     grey=0,
                     layers=[layer_block("L", (0, 0, w, h), chans)])
    expect_ok("synth RVBA32 plans=1 canaux hauts RLE exact", data, exp,
              route=1)
    # 48 et 64 bits plans=1, plans 16 bits canaux hauts
    for bit, nplan in ((48, 3), (64, 4)):
        samples = [[rnd.randrange(65536) for _ in range(w * h)]
                   for _ in range(nplan)]
        chans = [channel_block((t + 1) << 16,
                               b"".join(struct.pack("<H", v)
                                        for v in samples[t]), 0)
                 for t in range(nplan)]
        if nplan == 3:
            exp = bgra([(samples[2][i] >> 8, samples[1][i] >> 8,
                         samples[0][i] >> 8, 255)
                        for i in range(w * h)])
        else:
            exp = bgra([(samples[2][i] >> 8, samples[1][i] >> 8,
                         samples[0][i] >> 8, samples[3][i] >> 8)
                        for i in range(w * h)])
        data = build_psp(w, h, comp=0, bit=bit, plane=1,
                         colors=1 << 24, grey=0,
                         layers=[layer_block("L", (0, 0, w, h), chans)])
        expect_ok("synth %d bits plans=1 canaux hauts" % bit, data, exp,
                  route=1)
    # 24 plans=1 entrelace + transparence + utilisateur (0,1,2) :
    # ne doit PAS etre lu comme plans types DWORD v41
    raw = b"".join(bytes([b, g, r]) for r, g, b in rgb)
    chans = [channel_block(0, raw, 0), channel_block(1, mask, 0),
             channel_block(2, bytes([9] * (w * h)), 0)]
    exp = bgra([(b, g, r, mul255(m, 9))
                for (r, g, b), m in zip(rgb, mask)])
    data = build_psp(w, h, comp=0, bit=24, plane=1, colors=1 << 24,
                     grey=0,
                     layers=[layer_block("L", (0, 0, w, h), chans)])
    expect_ok("synth RVB24 plans=1 entrelace+masques (pas typed DWORD)",
              data, exp, route=1)
    # 24 plans=1 plans repetes type 0 = B,V,R, RLE exact
    chans = [channel_block(0, planes[2], 1, rle_mode=1),
             channel_block(0, planes[1], 1, rle_mode=1),
             channel_block(0, planes[0], 1, rle_mode=1)]
    exp = bgra([(b, g, r, 255) for r, g, b in rgb])
    data = build_psp(w, h, comp=1, bit=24, plane=1, colors=1 << 24,
                     grey=0,
                     layers=[layer_block("L", (0, 0, w, h), chans)])
    expect_ok("synth RVB plans=1 repetes B,V,R RLE exact", data, exp,
              route=1)
    # miniature JPEG dimensions differentes : dernier recours seulement
    try:
        from PIL import Image
        buf = io.BytesIO()
        Image.new("RGB", (6, 4), (200, 30, 40)).save(buf, "JPEG",
                                                      quality=92)
        jpeg = buf.getvalue()
        comp_blk = composite_block(w, h, [(24, 3, 1, 1 << 24, 1)],
                                   jpeg=jpeg)
        bad_layer = layer_block("L", (0, 0, w, h),
                                [channel_block(0, bytes(10), 0)])
        data = build_psp(w, h, comp=0, bit=24, plane=1,
                         colors=1 << 24, grey=0, composite=comp_blk,
                         layers=[bad_layer])
        r = run_asm(data)
        ok = (r is not None and r[0]["rc"] == 1 and
              r[0]["detail"] == 43 + (3 << 8) and
              (r[0]["srcW"], r[0]["srcH"]) == (w, h) and
              (r[0]["outW"], r[0]["outH"]) == (6, 4) and
              r[0]["diag0"] == 1 and r[0]["diag1"] == 5 and
              len(r[1]) == 6 * 4 * 4)
        check("synth couche cassee -> miniature JPEG 6x4 dernier recours",
              ok, str(r[0]) if r else "harnais")
        # JPEG tronque apres SOF (dimensions lisibles, decode impossible) :
        # le detail couche (contexte 7) doit etre restaure, pas masque en 9
        pos = 2
        cut = None
        while pos + 4 <= len(jpeg):
            ln = struct.unpack(">H", jpeg[pos + 2:pos + 4])[0]
            if jpeg[pos + 1] in (0xC0, 0xC1, 0xC2):
                cut = pos + 2 + ln
                break
            pos += 2 + ln
        assert cut
        comp_blk = composite_block(w, h, [(24, 3, 1, 1 << 24, 1)],
                                   jpeg=jpeg[:cut])
        data = build_psp(w, h, comp=0, bit=24, plane=1,
                         colors=1 << 24, grey=0, composite=comp_blk,
                         layers=[bad_layer])
        r = run_asm(data)
        check("synth miniature JPEG illisible -> detail couche restaure",
              r is not None and r[0]["rc"] == 0 and
              r[0]["detail"] == 43 + (7 << 8),
              "detail=%d" % (r[0]["detail"] if r else -1))
    except ImportError:
        check("synth miniature JPEG dernier recours", False, "PIL absent")
    # multi-couches : composite miniature prefere
    thumb_idx = bytes([1] * (w * h))
    comp_blk = composite_block(
        w, h, [(8, 0, 1, 256, 0)],
        thumb=(pal, [channel_block(5, thumb_idx, 0)]))
    layer_a = layer_block("A", (0, 0, w, h),
                          [channel_block(0, bytes([10] * (w * h)), 0)])
    layer_b = layer_block("B", (0, 0, w, h),
                          [channel_block(0, bytes([20] * (w * h)), 0)])
    exp = bgra([(pal[1][2], pal[1][1], pal[1][0], 255)] * (w * h))
    data = build_psp(w, h, comp=0, grey=0, palette=pal,
                     layers=[layer_a, layer_b], composite=comp_blk)
    expect_ok("synth 2 couches -> miniature composite", data, exp, route=2)
    # sans composite : premiere visible (A cachee, B visible)
    layer_a_hidden = layer_block(
        "A", (0, 0, w, h), [channel_block(0, bytes([10] * (w * h)), 0)],
        flags=0)
    exp = bgra([(20, 20, 20, 255)] * (w * h))
    data = build_psp(w, h, comp=0, layers=[layer_a_hidden, layer_b])
    expect_ok("synth 2 couches sans composite -> 1re visible", data, exp,
              route=1)
    # rect decale et rogne, opacite
    lw, lh = 6, 4
    lgrey = bytes(range(lw * lh))
    exp_px = [(0, 0, 0, 0)] * (w * h)
    for y in range(lh):
        for x in range(lw):
            dx, dy = x - 2, y + 2
            if 0 <= dx < w and 0 <= dy < h:
                g = lgrey[y * lw + x]
                exp_px[dy * w + dx] = (g, g, g, mul255(255, 128))
    data = build_psp(w, h, comp=0,
                     layers=[layer_block("L", (-2, 2, -2 + lw, 2 + lh),
                                         [channel_block(0, lgrey, 0)],
                                         opacity=128)])
    expect_ok("synth rect decale/rogne opacite128", data, bgra(exp_px),
              route=1)
    # blocs inconnus + ordre palette apres couches + versions
    extra = [blk(1, b"\x7eFL\0\x01\x00\x04\x00\x00\x00\x01\x02\x03\x04"),
             blk(10, b"extended-data"), blk(11, b"tube"),
             blk(6, b"selection"), blk(99, b"inconnu")]
    grey1 = bytes([77] * (w * h))
    exp = bgra([(77, 77, 77, 255)] * (w * h))
    for major in (3, 4, 6, 9):
        data = build_psp(w, h, comp=0, extra=extra, major=major,
                         layers=[layer_block("L", (0, 0, w, h),
                                             [channel_block(0, grey1, 0)])],
                         order=("image", "extra", "layers", "palette",
                                "composite"))
        expect_ok("synth blocs inconnus version %d" % major, data, exp,
                  route=1)
    # echecs propres
    good = build_psp(w, h, comp=0,
                     layers=[layer_block("L", (0, 0, w, h),
                                         [channel_block(0, grey1, 0)])])
    expect_fail("synth mauvaise signature", b"Paint Shop Pro Image File\n\x00" +
                good[27:])
    expect_fail("synth version 0", build_psp(w, h, major=0,
                layers=[layer_block("L", (0, 0, w, h),
                                    [channel_block(0, grey1, 0)])]))
    expect_fail("synth version 11", build_psp(w, h, major=11,
                layers=[layer_block("L", (0, 0, w, h),
                                    [channel_block(0, grey1, 0)])]))
    expect_fail("synth dimensions zero",
                build_psp(0, h, layers=[]))
    expect_fail("synth surface >64Mpx",
                build_psp(9000, 9000, layers=[]))
    expect_fail("synth profondeur 2 non supportee",
                build_psp(w, h, bit=2, layers=[
                    layer_block("L", (0, 0, w, h),
                                [channel_block(0, grey1, 0)])]))
    expect_fail("synth compression 9",
                build_psp(w, h, comp=9, layers=[
                    layer_block("L", (0, 0, w, h),
                                [channel_block(0, grey1, 0,
                                               payload=grey1)])]))
    expect_fail("synth Adler corrompu sans repli",
                build_psp(w, h, comp=2, layers=[
                    layer_block("L", (0, 0, w, h),
                                [channel_block(0, grey1, 2,
                                               corrupt_adler=True)])]))
    expect_fail("synth canal tronque",
                build_psp(w, h, comp=0, layers=[
                    layer_block("L", (0, 0, w, h),
                                [channel_block(0, grey1[:10], 0)])]))
    expect_fail("synth aucune couche ni composite",
                build_psp(w, h, layers=[]))
    # formule mul255 exacte (truc assembleur)
    ok = all(((a * m + 128) + ((a * m + 128) >> 8)) >> 8 == mul255(a, m)
             for a in range(256) for m in range(256))
    check("mul255 truc exact 256x256", ok)


def fuzz_tests(data):
    cases = []
    # troncatures : pas fin au debut, puis regulier
    offsets = list(range(0, 400, 7)) + list(range(400, len(data), 499)) + \
        [len(data) - 1, len(data)]
    for n in offsets:
        cases.append(("tronc%d" % n, data[:n]))
    rnd = random.Random(20261224)
    for i in range(220):
        bad = bytearray(data)
        for _ in range(rnd.randrange(1, 9)):
            bad[rnd.randrange(len(bad))] = rnd.randrange(256)
        cases.append(("mut%d" % i, bytes(bad)))
    # longueurs/types de blocs falsifies
    block_offs = [36, 92, 126, 192, 210, 244, 278, 296, 1338, 3404,
                  5975, 7017, 7027, 7172, 14196]
    for i in range(140):
        bad = bytearray(data)
        off = rnd.choice(block_offs) + rnd.choice([0, 4, 6])
        if off + 4 <= len(bad):
            struct.pack_into("<I", bad, off, rnd.choice(
                [0, 1, 10, 0xFFFFFFFF, rnd.randrange(1 << 32)]))
        cases.append(("len%d" % i, bytes(bad)))
    for i in range(50):
        garbage = bytearray(rnd.randbytes(rnd.randrange(0, 2000)))
        if len(garbage) >= 36:
            garbage[:27] = b"Paint Shop Pro Image File\n\x1a"
            struct.pack_into("<HH", garbage, 32, 5, 0)
        cases.append(("ordure%d" % i, bytes(garbage)))
    # fuzz synthetique encodage reel v4 (plans=1, canaux hauts, RLE exact)
    rnd2 = random.Random(20261225)
    w, h = 13, 7
    planes = [bytes(rnd2.randrange(256) for _ in range(w * h))
              for _ in range(3)]
    small = build_psp(
        w, h, comp=1, bit=24, plane=1, colors=1 << 24, grey=0, major=4,
        layers=[layer_block("L", (0, 0, w, h),
                            [channel_block((t + 1) << 16, planes[t], 1,
                                           rle_mode=1)
                             for t in range(3)] +
                            [channel_block(1, bytes([255] * (w * h)), 1,
                                           rle_mode=1)])])
    for n in range(0, len(small), 13):
        cases.append(("reeltronc%d" % n, small[:n]))
    for i in range(160):
        bad = bytearray(small)
        for _ in range(rnd2.randrange(1, 9)):
            bad[rnd2.randrange(len(bad))] = rnd2.randrange(256)
        cases.append(("reelmut%d" % i, bytes(bad)))
    bad_cases = []
    for name, blob in cases:
        try:
            p = run_guard(blob)
        except subprocess.TimeoutExpired:
            bad_cases.append(name + ":timeout")
            continue
        if p.returncode != 0:
            bad_cases.append("%s:rc=%d %s" % (
                name, p.returncode,
                p.stdout.decode(errors="replace").strip()))
    check("fuzz guard %d cas (troncatures/mutations/longueurs/ordures)"
          % len(cases), not bad_cases, "; ".join(bad_cases[:8]))


def main():
    build()
    data, _ref = corpus_tests()
    synthetic_tests()
    fuzz_tests(data)
    print("RESULTAT : %d controles, %d echecs" % (CHECKS[0], len(FAILS)))
    if FAILS:
        print("ECHECS :", ", ".join(FAILS))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
