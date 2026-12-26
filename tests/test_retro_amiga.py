#!/usr/bin/env python3
"""Preuves retro_amiga (retro_amiga.inc) : IFF ILBM/PBM(LBM)/ACBM,
CAMG HAM5/6/7/8 + EHB, masque/transparent, ByteRun1, RGB8/RGBN
TurboSilver, ANIM premiere frame (BODY, XOR op1, DLTA modes 2-8),
CDXL premiere frame (arrangements 0/1/2/4/6, RGB/HAM, palettes
12/24 bits), detail = 73 | contexte<<8.

Echantillons generes par encodeurs Python de reference independants
(ecrits depuis les specs IFF/ANIM/CDXL), attendus pixel-exact
calcules depuis les pixels connus. Fichier reel de Jerome
tests/retro_amiga/loadscreen.ilbm (FORM ILBM 320x200, 4 plans,
ByteRun1, CMAP 16, masking=2 transparent=15, DPPV/CRNG) decode par
une reference ILBM Python independante et compare pixel-exact a
l'ASM, hash BGRA en regression. Harnais ELF reel
(tests/retro_amiga/harness_retro_amiga.asm) + guard C
(tests/retro_amiga/guard_retro_amiga.c, pages PROT_NONE apres
fichier/pixels/work, sentinelles registres) : retours 2/3/4,
budget 33, fuzz mutations/troncatures sans crash.

Usage : python3 tests/test_retro_amiga.py
"""
import hashlib
import os
import random
import struct
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TMP = "/tmp/retro-amiga-test"
FAILS = []
NCHECK = [0]
NASM = os.environ.get("NASM", "nasm")
LOADSCREEN_SHA = "7d8fd717a6c32f14aa0ecf67c54835f8a9abcb3bd445bd76e57dc6dd4177edb5"


def check(name, cond, detail=""):
    NCHECK[0] += 1
    print(("OK   " if cond else "ECHEC") + " " + name +
          (" " + detail if detail else ""))
    if not cond:
        FAILS.append(name)


def build():
    os.makedirs(TMP, exist_ok=True)
    subprocess.run([NASM, "-f", "elf64", "-i", ROOT + "/",
                    "tests/retro_amiga/harness_retro_amiga.asm",
                    "-o", TMP + "/h.o"], cwd=ROOT, check=True)
    subprocess.run(["ld", TMP + "/h.o", "-o", TMP + "/harness"], check=True)
    subprocess.run([NASM, "-f", "elf64", "-DGUARD_LIB", "-i", ROOT + "/",
                    "tests/retro_amiga/harness_retro_amiga.asm",
                    "-o", TMP + "/hlib.o"], cwd=ROOT, check=True)
    subprocess.run(["gcc", "-O2", "tests/retro_amiga/guard_retro_amiga.c",
                    TMP + "/hlib.o", "-o", TMP + "/guard"],
                   cwd=ROOT, check=True, capture_output=True)


def run_asm(data, name="x.bin"):
    path = os.path.join(TMP, name)
    with open(path, "wb") as f:
        f.write(data)
    out = path + ".out"
    p = subprocess.run([TMP + "/harness", "a", path, out, "160"],
                       capture_output=True, timeout=20)
    if p.returncode != 0:
        return None
    d = open(out, "rb").read()
    return struct.unpack("<10q", d[:80]), d[80:]


def guard(data, *args):
    path = os.path.join(TMP, "g.bin")
    with open(path, "wb") as f:
        f.write(data)
    p = subprocess.run([TMP + "/guard", "a", path] + [str(a) for a in args],
                       capture_output=True, text=True, timeout=5)
    return p.returncode, p.stdout.strip()


def expect(name, data, w, h, bgra, ctx):
    r = run_asm(data)
    if r is None:
        check(name, False, "harnais crash")
        return
    hdr, pix = r
    ok = (hdr[0] == 1 and hdr[1] == w and hdr[2] == h and hdr[3] == w
          and hdr[4] == h and hdr[5] == (73 | ctx << 8) and pix == bgra)
    detail = f"rc={hdr[0]} {hdr[1]}x{hdr[2]} detail={hdr[5]}"
    if hdr[0] == 1 and pix != bgra:
        nd = sum(1 for i in range(0, min(len(pix), len(bgra)), 4)
                 if pix[i:i+4] != bgra[i:i+4])
        detail += f" pixels differents={nd}/{w*h}"
    check(name, ok, detail)


# ---------------------------------------------------------- reference
def bgra_px(r, g, b, a=255):
    return bytes([b, g, r, a])


def palette_from_cmap(cmap):
    """CMAP -> liste 256 (r,g,b) finale (regle expansion 4 bits)."""
    n = min(256, len(cmap) // 3)
    expand = all((cmap[i] & 0x0F) == 0 for i in range(n * 3))
    pal = [(0, 0, 0)] * 256
    for i in range(n):
        r, g, b = cmap[i*3:i*3+3]
        if expand:
            r, g, b = (r >> 4) * 17, (g >> 4) * 17, (b >> 4) * 17
        pal[i] = (r, g, b)
    return pal


def gray_palette(maxidx):
    pal = [(0, 0, 0)] * 256
    for i in range(maxidx + 1):
        v = i * 255 // maxidx
        pal[i] = (v, v, v)
    return pal


def expected(indices, w, h, pal, masking=0, trans=0, mask=None,
             ham_bits=0, ehb=False):
    out = bytearray()
    for y in range(h):
        hold = (0, 0, 0)
        for x in range(w):
            idx = indices[y][x]
            if ham_bits:
                data = idx & ((1 << ham_bits) - 1)
                ctrl = idx >> ham_bits
                if ctrl == 0:
                    hold = pal[data]
                else:
                    v = data * 17 if ham_bits == 4 else (data << 2) | (data >> 4)
                    r, g, b = hold
                    if ctrl == 1:
                        b = v
                    elif ctrl == 2:
                        r = v
                    else:
                        g = v
                    hold = (r, g, b)
                r, g, b = hold
            elif ehb and idx >= 32:
                r, g, b = pal[idx - 32]
                r, g, b = r >> 1, g >> 1, b >> 1
            else:
                r, g, b = pal[idx]
            a = 255
            if masking == 1:
                a = 255 if mask[y][x] else 0
            elif masking == 2 and idx == trans:
                a = 0
            out += bgra_px(r, g, b, a)
    return bytes(out)


def ref_decode_ilbm(data):
    """Reference ILBM independante (loadscreen) : chunks, ByteRun1,
    plans entrelaces, CMAP, masking 0/1/2, CAMG HAM/EHB."""
    assert data[:4] == b"FORM" and data[8:12] == b"ILBM"
    pos, bmhd, cmap, camg, body = 12, None, b"", 0, None
    while pos + 8 <= len(data):
        cid = data[pos:pos+4]
        sz = struct.unpack(">I", data[pos+4:pos+8])[0]
        payload = data[pos+8:pos+8+sz]
        if cid == b"BMHD":
            bmhd = struct.unpack(">HHhhBBBBHBBhh", payload[:20])
        elif cid == b"CMAP":
            cmap = payload
        elif cid == b"CAMG":
            camg = struct.unpack(">I", payload[:4])[0]
        elif cid == b"BODY":
            body = payload
        pos += 8 + sz + (sz & 1)
    w, h, planes, masking, comp, trans = (bmhd[0], bmhd[1], bmhd[4],
                                          bmhd[5], bmhd[6], bmhd[8])
    rowbytes = ((w + 15) // 16) * 2
    nrows = planes + (1 if masking == 1 else 0)
    raw = bytearray()
    if comp == 1:
        i = 0
        need = h * nrows * rowbytes
        while len(raw) < need:
            ctrl = struct.unpack("b", body[i:i+1])[0]
            i += 1
            if ctrl == -128:
                continue
            if ctrl >= 0:
                raw += body[i:i+ctrl+1]
                i += ctrl + 1
            else:
                raw += body[i:i+1] * (1 - ctrl)
                i += 1
    else:
        raw = bytearray(body[:h * nrows * rowbytes])
    indices, mask = [], []
    for y in range(h):
        row, mrow = [], []
        for x in range(w):
            idx = 0
            for p in range(planes):
                byte = raw[(y * nrows + p) * rowbytes + x // 8]
                idx |= ((byte >> (7 - x % 8)) & 1) << p
            row.append(idx)
            if masking == 1:
                byte = raw[(y * nrows + planes) * rowbytes + x // 8]
                mrow.append((byte >> (7 - x % 8)) & 1)
        indices.append(row)
        mask.append(mrow)
    pal = palette_from_cmap(cmap) if cmap else gray_palette((1 << planes) - 1)
    ham = 0
    if camg & 0x800 and 5 <= planes <= 8:
        ham = 4 if planes <= 6 else 6
    ehb = bool(camg & 0x80) and planes == 6 and not ham
    return w, h, expected(indices, w, h, pal, masking, trans, mask, ham, ehb)


# ---------------------------------------------------------- encodeurs
def chunk(cid, payload):
    return cid + struct.pack(">I", len(payload)) + payload + \
        (b"\x00" if len(payload) & 1 else b"")


def form(ftype, chunks):
    body = ftype + b"".join(chunks)
    return b"FORM" + struct.pack(">I", len(body)) + body


def bmhd(w, h, planes, masking=0, comp=0, trans=0):
    return chunk(b"BMHD", struct.pack(">HHhhBBBBHBBhh", w, h, 0, 0,
                                      planes, masking, comp, 0, trans,
                                      10, 11, w, h))


def cmap_chunk(pal):
    return chunk(b"CMAP", b"".join(bytes(c) for c in pal))


def camg_chunk(v):
    return chunk(b"CAMG", struct.pack(">I", v))


def rowbytes(w):
    return ((w + 15) // 16) * 2


def plane_rows(indices, planes, mask=None):
    """-> liste par plan (masque en dernier si mask) de lignes bytes."""
    h, w = len(indices), len(indices[0])
    rb = rowbytes(w)
    out = []
    for p in range(planes):
        rows = []
        for y in range(h):
            row = bytearray(rb)
            for x in range(w):
                if (indices[y][x] >> p) & 1:
                    row[x // 8] |= 0x80 >> (x % 8)
            rows.append(bytes(row))
        out.append(rows)
    if mask is not None:
        rows = []
        for y in range(h):
            row = bytearray(rb)
            for x in range(w):
                if mask[y][x]:
                    row[x // 8] |= 0x80 >> (x % 8)
            rows.append(bytes(row))
        out.append(rows)
    return out


def byterun1(data):
    out = bytearray()
    i = 0
    while i < len(data):
        run = 1
        while i + run < len(data) and data[i + run] == data[i] and run < 128:
            run += 1
        if run >= 3:
            out += bytes([257 - run, data[i]])
            i += run
        else:
            start = i
            i += 1
            while i < len(data) and i - start < 128:
                r = 1
                while i + r < len(data) and data[i + r] == data[i] and r < 3:
                    r += 1
                if r >= 3:
                    break
                i += 1
            lit = data[start:i]
            out.append(len(lit) - 1)
            out += lit
    return bytes(out)


def ilbm_body(indices, planes, comp, mask=None):
    pr = plane_rows(indices, planes, mask)
    h = len(indices)
    scanlines = [b"".join(pr[p][y] for p in range(len(pr))) for y in range(h)]
    if comp == 1:
        return b"".join(byterun1(s) for s in scanlines)
    return b"".join(scanlines)


def ilbm_file(indices, planes, pal=None, masking=0, comp=0, trans=0,
              camg=None, mask=None, extra=()):
    h, w = len(indices), len(indices[0])
    chunks = [bmhd(w, h, planes, masking, comp, trans)]
    if pal is not None:
        chunks.append(cmap_chunk(pal))
    if camg is not None:
        chunks.append(camg_chunk(camg))
    chunks += list(extra)
    chunks.append(chunk(b"BODY", ilbm_body(indices, planes, comp, mask)))
    return form(b"ILBM", chunks)


def rand_indices(rng, w, h, maxidx):
    return [[rng.randrange(maxidx + 1) for _ in range(w)] for _ in range(h)]


def rand_pal(rng, n):
    # octet impair force : pas d'expansion 4 bits
    return [(rng.randrange(256) | 1, rng.randrange(256),
             rng.randrange(256)) for _ in range(n)]


# ------------------------------------------------ encodeurs ANIM DLTA
def planes_bytes(indices, planes):
    pr = plane_rows(indices, planes)
    return [b"".join(rows) for rows in pr]


def anhd(op, mask=0, w=0, h=0, x=0, y=0, bits=0, interleave=0):
    payload = struct.pack(">BBHHhhIIBBI", op, mask, w, h, x, y,
                          0, 1, interleave, 0, bits) + b"\x00" * 16
    return chunk(b"ANHD", payload)


def anim_file(indices, planes, pal, dlta_payload, op, bits=0,
              masking=0, trans=0, camg=None, nested=True):
    h, w = len(indices), len(indices[0])
    chunks = [bmhd(w, h, planes, masking, 0, trans)]
    if pal is not None:
        chunks.append(cmap_chunk(pal))
    if camg is not None:
        chunks.append(camg_chunk(camg))
    chunks.append(anhd(op, bits=bits))
    chunks.append(chunk(b"DLTA", dlta_payload))
    if nested:
        inner = form(b"ILBM", chunks)
        return form(b"ANIM", [inner])
    return form(b"ANIM", chunks)


def dlta_table(ptrs):
    return b"".join(struct.pack(">I", p) for p in ptrs)


def dlta_mode23(pbytes, unit, singles=False):
    n = len(pbytes)
    ptrs, datas = [], []
    off = 32
    for pb in pbytes:
        if not any(pb):
            ptrs.append(0)
            continue
        units = [pb[i:i+unit].ljust(unit, b'\x00') for i in range(0, len(pb), unit)]
        data = bytearray()
        if singles:
            for u in units:
                data += struct.pack(">h", 0) + u
        else:
            data += struct.pack(">hH", -2, len(units)) + b"".join(units)
        data += struct.pack(">H", 0xFFFF)
        ptrs.append(off)
        datas.append(bytes(data))
        off += len(data)
    ptrs += [0] * (8 - n)
    return dlta_table(ptrs) + b"".join(datas)


def dlta_mode4(pbytes, w, h, bits):
    unit = 4 if bits & 1 else 2
    rb = rowbytes(w)
    vertical = bool(bits & 16)
    rlc = bool(bits & 8)
    longoff = bool(bits & 32)
    n = len(pbytes)
    # listes data puis info par plan
    data_lists, info_lists = [], []
    for pb in pbytes:
        data, info = bytearray(), bytearray()
        if rlc:
            # un groupe repetition par colonne (vertical) : valeur unique
            # supposee constante par colonne dans le test dedie
            cols = rb // unit
            for c in range(cols):
                val = pb[c*unit:(c+1)*unit]
                data += val
                off = c
                if longoff:
                    info += struct.pack(">Ih", off, -h)
                else:
                    info += struct.pack(">Hh", off, -h)
        elif vertical:
            cols = rb // unit
            for c in range(cols):
                for y in range(h):
                    data += pb[y*rb + c*unit:y*rb + (c+1)*unit]
                if longoff:
                    info += struct.pack(">Ih", c, h)
                else:
                    info += struct.pack(">Hh", c, h)
        else:
            units = [pb[i:i+unit].ljust(unit, b'\x00') for i in range(0, len(pb), unit)]
            data += b"".join(units)
            if longoff:
                info += struct.pack(">Ih", 0, len(units))
            else:
                info += struct.pack(">Hh", 0, len(units))
        info += struct.pack(">I", 0xFFFFFFFF) if longoff else \
            struct.pack(">H", 0xFFFF)
        data_lists.append(bytes(data))
        info_lists.append(bytes(info))
    off = 64
    dptrs, iptrs = [], []
    for d in data_lists:
        dptrs.append(off)
        off += len(d)
    for inf in info_lists:
        iptrs.append(off)
        off += len(inf)
    dptrs += [0] * (8 - n)
    iptrs += [0] * (8 - n)
    return dlta_table(dptrs + iptrs) + b"".join(data_lists) + \
        b"".join(info_lists)


def dlta_mode56(pbytes, w, h, style="uniq"):
    rb = rowbytes(w)
    ptrs, datas = [], []
    off = 64
    for pb in pbytes:
        if not any(pb):
            ptrs.append(0)
            continue
        data = bytearray()
        for c in range(rb):
            col = [pb[y*rb + c] for y in range(h)]
            if style == "same" and len(set(col)) == 1:
                data += bytes([1, 0, h, col[0]])
            elif style == "skip" and h >= 4 and not any(col[:2]):
                data += bytes([2, 2, 0x80 | (h - 2)]) + bytes(col[2:])
            else:
                ops = bytearray()
                i = 0
                while i < h:
                    take = min(127, h - i)
                    ops.append(0x80 | take)
                    ops += bytes(col[i:i+take])
                    i += take
                data.append(len(ops) and (h + 126) // 127)
                data += ops
        ptrs.append(off)
        datas.append(bytes(data))
        off += len(data)
    ptrs += [0] * (8 - len(pbytes))
    ptrs += [0] * 8
    return dlta_table(ptrs) + b"".join(datas)


def dlta_mode7(pbytes, w, h, unit):
    rb = rowbytes(w)
    op_lists, data_lists = [], []
    for pb in pbytes:
        ops, data = bytearray(), bytearray()
        c = 0
        while c < rb:
            width = min(unit, rb - c)
            # un op uniq pour toute la colonne (h <= 127 dans les tests)
            ops += bytes([1, 0x80 | h])
            for y in range(h):
                data += pb[y*rb + c:y*rb + c + width]
            c += width
        op_lists.append(bytes(ops))
        data_lists.append(bytes(data))
    off = 64
    optrs, dptrs = [], []
    for o in op_lists:
        optrs.append(off)
        off += len(o)
    for d in data_lists:
        dptrs.append(off)
        off += len(d)
    optrs += [0] * (8 - len(pbytes))
    dptrs += [0] * (8 - len(pbytes))
    return dlta_table(optrs + dptrs) + b"".join(op_lists) + \
        b"".join(data_lists)


def dlta_mode8(pbytes, w, h, unit):
    rb = rowbytes(w)
    ptrs, datas = [], []
    off = 64
    for pb in pbytes:
        data = bytearray()
        c = 0
        while c < rb:
            width = min(unit, rb - c)
            fmt = ">H" if width == 2 else ">I"
            hib = 0x8000 if width == 2 else 0x80000000
            data += struct.pack(fmt, 1)              # op-count
            data += struct.pack(fmt, hib | h)        # uniq h
            for y in range(h):
                data += pb[y*rb + c:y*rb + c + width]
            c += width
        ptrs.append(off)
        datas.append(bytes(data))
        off += len(data)
    ptrs += [0] * (8 - len(pbytes))
    ptrs += [0] * 8
    return dlta_table(ptrs) + b"".join(datas)


# ------------------------------------------------ encodeurs RGB/CDXL
def rgb_file(kind, runs, w, h):
    """runs = [(r,g,b,count,genlock)] ; kind 8 ou 'N'."""
    body = bytearray()
    for r, g, b, count, lock in runs:
        if kind == 8:
            word = (r << 24) | (g << 16) | (b << 8) | (lock << 7)
            if count <= 127:
                body += struct.pack(">I", word | count)
            elif count <= 255:
                body += struct.pack(">IB", word, count)
            else:
                body += struct.pack(">IBH", word, 0, count)
        else:
            word = ((r >> 4) << 12) | ((g >> 4) << 8) | ((b >> 4) << 4) \
                | (lock << 3)
            if count <= 7:
                body += struct.pack(">H", word | count)
            elif count <= 255:
                body += struct.pack(">HB", word, count)
            else:
                body += struct.pack(">HBH", word, 0, count)
    planes = 25 if kind == 8 else 13
    ftype = b"RGB8" if kind == 8 else b"RGBN"
    return form(ftype, [bmhd(w, h, planes, 0, 4), camg_chunk(0x8000),
                        chunk(b"BODY", bytes(body))])


def runs_expected(runs, kind):
    out = bytearray()
    for r, g, b, count, lock in runs:
        if kind == 'N':
            r, g, b = (r >> 4) * 17, (g >> 4) * 17, (b >> 4) * 17
        out += bgra_px(r, g, b) * count
    return bytes(out)


def cdxl_file(indices, planes, pal, arr, enc=0, ftype=1, audio=b"",
              pal24=None, chunky_pad=False):
    h, w = len(indices), len(indices[0])
    if ftype == 1:
        palette = b"".join(struct.pack(
            ">H", ((r >> 4) << 8) | ((g >> 4) << 4) | (b >> 4))
            for r, g, b in pal)
    else:
        palette = b"".join(bytes(c) for c in (pal24 or pal))
    rb = rowbytes(w)
    pr = plane_rows(indices, planes)
    if arr == 0:
        video = b"".join(b"".join(rows) for rows in pr)
    elif arr == 4:
        video = b"".join(pr[p][y] for y in range(h) for p in range(planes))
    elif arr == 1:
        stride = (w + 1) & ~1 if chunky_pad else w
        video = b"".join(bytes(indices[y]) + b"\x00" * (stride - w)
                         for y in range(h))
    elif arr == 2:
        video = b"".join(bytes((indices[y][x] >> p) & 1
                               for y in range(h) for x in range(w))
                         for p in range(planes))
    elif arr == 6:
        video = b"".join(bytes((indices[y][x] >> p) & 1 for x in range(w))
                         for y in range(h) for p in range(planes))
    info = (arr << 5) | enc
    chunk_size = 32 + len(palette) + len(video) + len(audio)
    hdr = struct.pack(">BBIIHH", ftype, info, chunk_size, 0, 0, 1)
    hdr += struct.pack(">HHHHH", w, h, planes, len(palette), len(audio))
    hdr += b"\x00" * 8
    assert len(hdr) == 32
    return hdr + palette + video + audio


def main():
    build()
    rng = random.Random(20261225)

    # ---- fichier reel Jerome
    ls_path = os.path.join(ROOT, "tests/retro_amiga/loadscreen.ilbm")
    data = None
    if os.path.isfile(ls_path):
        data = open(ls_path, "rb").read()
        w, h, ref = ref_decode_ilbm(data)
        check("loadscreen reference 320x200", (w, h) == (320, 200))
        expect("loadscreen.ilbm pixel-exact vs reference Python",
               data, w, h, ref, 1)
        r = run_asm(data)
        check("loadscreen SHA256 BGRA regression",
              hashlib.sha256(r[1]).hexdigest() == LOADSCREEN_SHA,
              hashlib.sha256(r[1]).hexdigest())
        rc, out = guard(data)
        check("loadscreen guard rc1 registres", rc == 0 and "rc=1" in out, out)

    else:
        print("SKIP loadscreen.ilbm: private original not included; synthetic suite continues")

    # ---- ILBM plans 1..8 brut + ByteRun1, largeurs impaires
    for planes in range(1, 9):
        for comp in (0, 1):
            w, h = 13 + planes, 7
            idx = rand_indices(rng, w, h, (1 << planes) - 1)
            pal = rand_pal(rng, 1 << planes)
            f = ilbm_file(idx, planes, pal, comp=comp,
                          extra=[chunk(b"GRAB", struct.pack(">hh", 3, 4)),
                                 chunk(b"CRNG", b"\x00" * 8)])
            expect(f"ILBM {planes} plans comp{comp} {w}x{h}", f, w, h,
                   expected(idx, w, h, palette_from_cmap(
                       b"".join(bytes(c) for c in pal))), 1)
    # ByteRun1 no-op -128 en tete de BODY
    idx = rand_indices(rng, 32, 4, 15)
    pal = rand_pal(rng, 16)
    body = b"\x80\x80" + ilbm_body(idx, 4, 1)
    f = form(b"ILBM", [bmhd(32, 4, 4, 0, 1), cmap_chunk(pal),
                       chunk(b"BODY", body)])
    expect("ILBM ByteRun1 no-op -128", f, 32, 4,
           expected(idx, 32, 4, palette_from_cmap(
               b"".join(bytes(c) for c in pal))), 1)

    # ---- CMAP : expansion OCS, AGA, absent, court, extra
    idx = rand_indices(rng, 16, 4, 15)
    pal_ocs = [(rng.randrange(16) << 4, rng.randrange(16) << 4,
                rng.randrange(16) << 4) for _ in range(16)]
    expect("ILBM CMAP OCS expansion x17",
           ilbm_file(idx, 4, pal_ocs), 16, 4,
           expected(idx, 16, 4, palette_from_cmap(
               b"".join(bytes(c) for c in pal_ocs))), 1)
    pal_aga = [(0xF0, 0x10, 0x21)] + rand_pal(rng, 15)
    expect("ILBM CMAP AGA pas d'expansion",
           ilbm_file(idx, 4, pal_aga), 16, 4,
           expected(idx, 16, 4, palette_from_cmap(
               b"".join(bytes(c) for c in pal_aga))), 1)
    expect("ILBM sans CMAP rampe gris", ilbm_file(idx, 4, None), 16, 4,
           expected(idx, 16, 4, gray_palette(15)), 1)
    pal_short = rand_pal(rng, 5)
    expect("ILBM CMAP court noir manquant",
           ilbm_file(idx, 4, pal_short), 16, 4,
           expected(idx, 16, 4, palette_from_cmap(
               b"".join(bytes(c) for c in pal_short))), 1)

    # ---- masking 1/2/3
    w, h = 21, 6
    idx = rand_indices(rng, w, h, 31)
    mask = [[rng.randrange(2) for _ in range(w)] for _ in range(h)]
    pal = rand_pal(rng, 32)
    palf = palette_from_cmap(b"".join(bytes(c) for c in pal))
    for comp in (0, 1):
        expect(f"ILBM masque plan comp{comp}",
               ilbm_file(idx, 5, pal, masking=1, comp=comp, mask=mask),
               w, h, expected(idx, w, h, palf, 1, 0, mask), 1)
    expect("ILBM transparent masking2",
           ilbm_file(idx, 5, pal, masking=2, trans=7), w, h,
           expected(idx, w, h, palf, 2, 7), 1)
    expect("ILBM lasso masking3 opaque",
           ilbm_file(idx, 5, pal, masking=3, trans=7), w, h,
           expected(idx, w, h, palf, 0), 1)

    # ---- HAM / EHB
    for planes, databits, npal in ((5, 4, 16), (6, 4, 16),
                                   (7, 6, 64), (8, 6, 64)):
        w, h = 24, 5
        maxctrl = (1 << (planes - databits)) - 1
        idx = [[(rng.randrange(maxctrl + 1) << databits)
                | rng.randrange(1 << databits) for _ in range(w)]
               for _ in range(h)]
        idx[0][0] = (1 << databits) | 9   # modify des le 1er pixel
        pal = rand_pal(rng, npal)
        expect(f"ILBM HAM{planes} plans",
               ilbm_file(idx, planes, pal, camg=0x800), w, h,
               expected(idx, w, h, palette_from_cmap(
                   b"".join(bytes(c) for c in pal)), ham_bits=databits), 1)
    idx = rand_indices(rng, 32, 6, 63)
    pal = rand_pal(rng, 32)
    expect("ILBM EHB", ilbm_file(idx, 6, pal, camg=0x80), 32, 6,
           expected(idx, 32, 6, palette_from_cmap(
               b"".join(bytes(c) for c in pal)), ehb=True), 1)
    pal64 = rand_pal(rng, 64)
    expect("ILBM 6 plans sans CAMG normal",
           ilbm_file(idx, 6, pal64), 32, 6,
           expected(idx, 32, 6, palette_from_cmap(
               b"".join(bytes(c) for c in pal64))), 1)
    idx_ham = [[(rng.randrange(4) << 4) | rng.randrange(16)
                for _ in range(16)] for _ in range(3)]
    pal16 = rand_pal(rng, 16)
    expect("ILBM CAMG HAM+EHB HAM prime",
           ilbm_file(idx_ham, 6, pal16, camg=0x880), 16, 3,
           expected(idx_ham, 16, 3, palette_from_cmap(
               b"".join(bytes(c) for c in pal16)), ham_bits=4), 1)
    expect("ILBM HAM masque transparent",
           ilbm_file(idx_ham, 6, pal16, masking=2,
                     trans=idx_ham[0][1], camg=0x800), 16, 3,
           expected(idx_ham, 16, 3, palette_from_cmap(
               b"".join(bytes(c) for c in pal16)), 2, idx_ham[0][1],
                    ham_bits=4), 1)

    # ---- PBM chunky
    for comp in (0, 1):
        for masking in (0, 1, 2):
            w, h = 19, 6
            idx = rand_indices(rng, w, h, 255)
            mask = [[rng.randrange(2) for _ in range(w)] for _ in range(h)]
            pal = rand_pal(rng, 256)
            stride = (w + 1) & ~1
            rows = []
            for y in range(h):
                row = bytes(idx[y]) + b"\x00" * (stride - w)
                if masking == 1:
                    row += bytes(mask[y]) + b"\x00" * (stride - w)
                rows.append(row)
            body = b"".join(byterun1(r) if comp else r for r in rows)
            f = form(b"PBM ", [bmhd(w, h, 8, masking, comp, 42),
                               cmap_chunk(pal), chunk(b"BODY", body)])
            expect(f"PBM comp{comp} masking{masking}", f, w, h,
                   expected(idx, w, h, palette_from_cmap(
                       b"".join(bytes(c) for c in pal)), masking, 42,
                       mask), 2)

    # ---- ACBM
    for masking, compbyte in ((0, 0), (1, 1), (2, 0)):
        w, h = 29, 7
        idx = rand_indices(rng, w, h, 63)
        mask = [[rng.randrange(2) for _ in range(w)] for _ in range(h)]
        pal = rand_pal(rng, 64)
        pr = plane_rows(idx, 6, mask if masking == 1 else None)
        abit = b"".join(b"".join(rows) for rows in pr)
        f = form(b"ACBM", [bmhd(w, h, 6, masking, compbyte, 3),
                           cmap_chunk(pal), chunk(b"ABIT", abit)])
        expect(f"ACBM masking{masking} compbyte{compbyte}", f, w, h,
               expected(idx, w, h, palette_from_cmap(
                   b"".join(bytes(c) for c in pal)), masking, 3, mask), 3)
    idx_ham = [[(rng.randrange(4) << 4) | rng.randrange(16)
                for _ in range(32)] for _ in range(4)]
    pr = plane_rows(idx_ham, 6)
    f = form(b"ACBM", [bmhd(32, 4, 6), cmap_chunk(pal16), camg_chunk(0x800),
                       chunk(b"ABIT", b"".join(b"".join(r) for r in pr))])
    expect("ACBM HAM6", f, 32, 4,
           expected(idx_ham, 32, 4, palette_from_cmap(
               b"".join(bytes(c) for c in pal16)), ham_bits=4), 3)

    # ---- RGB8 / RGBN
    runs8 = [(255, 0, 0, 1, 0), (0, 255, 0, 127, 1), (0, 0, 255, 200, 0),
             (12, 34, 56, 300, 0), (200, 210, 220, 12, 1)]
    total = sum(r[3] for r in runs8)
    expect("RGB8 runs 1/127/200/300 genlock",
           rgb_file(8, runs8, 40, total // 40), 40, total // 40,
           runs_expected(runs8, 8), 4)
    runsn = [(0xF0, 0x00, 0x80, 7, 0), (0x00, 0xF0, 0x00, 255, 1),
             (0x10, 0x20, 0x30, 320, 0), (0xFF, 0xFF, 0xFF, 18, 0)]
    total = sum(r[3] for r in runsn)
    expect("RGBN runs 7/255/320 genlock",
           rgb_file('N', runsn, 30, total // 30), 30, total // 30,
           runs_expected(runsn, 'N'), 5)

    # ---- ANIM BODY / XOR
    w, h = 32, 8
    idx = rand_indices(rng, w, h, 15)
    pal = rand_pal(rng, 16)
    palf = palette_from_cmap(b"".join(bytes(c) for c in pal))
    inner = form(b"ILBM", [bmhd(w, h, 4, 0, 1), cmap_chunk(pal),
                           chunk(b"BODY", ilbm_body(idx, 4, 1))])
    expect("ANIM 1re frame BODY imbrique", form(b"ANIM", [inner]),
           w, h, expected(idx, w, h, palf), 6)
    inner = form(b"ILBM", [bmhd(w, h, 4), cmap_chunk(pal), anhd(0),
                           chunk(b"BODY", ilbm_body(idx, 4, 0))])
    expect("ANIM ANHD op0 BODY", form(b"ANIM", [inner]),
           w, h, expected(idx, w, h, palf), 6)
    direct = form(b"ANIM", [bmhd(w, h, 4), cmap_chunk(pal),
                            chunk(b"BODY", ilbm_body(idx, 4, 0))])
    expect("ANIM chunks directs", direct, w, h, expected(idx, w, h, palf), 6)
    # XOR op1 plein cadre, masque de plans complet
    inner = form(b"ILBM", [bmhd(w, h, 4, 0, 1), cmap_chunk(pal),
                           anhd(1, mask=0x0F, w=w, h=h),
                           chunk(b"BODY", ilbm_body(idx, 4, 1))])
    expect("ANIM XOR op1 plein cadre", form(b"ANIM", [inner]),
           w, h, expected(idx, w, h, palf), 6)
    # XOR sous-rectangle x impair, plans 0 et 2 seulement, masque alpha
    sub = rand_indices(rng, 13, 5, 15)
    sub = [[v & 0x05 for v in row] for row in sub]
    submask = [[rng.randrange(2) for _ in range(13)] for _ in range(5)]
    full = [[0] * 32 for _ in range(10)]
    fullmask = [[0] * 32 for _ in range(10)]
    for y in range(5):
        for x in range(13):
            full[3 + y][5 + x] = sub[y][x]
            fullmask[3 + y][5 + x] = submask[y][x]
    pr = plane_rows(sub, 4, submask)
    body = b"".join(pr[0][y] + pr[2][y] + pr[4][y] for y in range(5))
    inner = form(b"ILBM", [bmhd(32, 10, 4, 1, 0), cmap_chunk(pal),
                           anhd(1, mask=0x05, w=13, h=5, x=5, y=3),
                           chunk(b"BODY", body)])
    expect("ANIM XOR sous-rect x=5 plans 0,2 masque",
           form(b"ANIM", [inner]), 32, 10,
           expected(full, 32, 10, palf, 1, 0, fullmask), 6)

    # ---- ANIM DLTA modes 2-8 contre frame noire
    w, h, planes = 32, 16, 4
    idx = rand_indices(rng, w, h, 15)
    pb = planes_bytes(idx, planes)
    exp = expected(idx, w, h, palf)
    expect("ANIM DLTA mode3 short run",
           anim_file(idx, planes, pal, dlta_mode23(pb, 2), 3), w, h, exp, 6)
    expect("ANIM DLTA mode3 singles offset0",
           anim_file(idx, planes, pal, dlta_mode23(pb, 2, singles=True), 3),
           w, h, exp, 6)
    expect("ANIM DLTA mode2 long run",
           anim_file(idx, planes, pal, dlta_mode23(pb, 4), 2), w, h, exp, 6)
    # plan inchange (ptr 0) : indices sans bit1
    idx2 = [[v & ~2 for v in row] for row in idx]
    expect("ANIM DLTA mode5 plan ptr0",
           anim_file(idx2, planes, pal,
                     dlta_mode56(planes_bytes(idx2, planes), w, h), 5),
           w, h, expected(idx2, w, h, palf), 6)
    expect("ANIM DLTA mode5 uniq",
           anim_file(idx, planes, pal, dlta_mode56(pb, w, h), 5),
           w, h, exp, 6)
    expect("ANIM DLTA mode6 stereo =5",
           anim_file(idx, planes, pal, dlta_mode56(pb, w, h), 6),
           w, h, exp, 6)
    # mode5 same : lignes identiques
    idx_same = [idx[0][:] for _ in range(h)]
    expect("ANIM DLTA mode5 same",
           anim_file(idx_same, planes, pal,
                     dlta_mode56(planes_bytes(idx_same, planes), w, h,
                                 style="same"), 5),
           w, h, expected(idx_same, w, h, palf), 6)
    idx_skip = [[0] * w, [0] * w] + idx[2:]
    expect("ANIM DLTA mode5 skip",
           anim_file(idx_skip, planes, pal,
                     dlta_mode56(planes_bytes(idx_skip, planes), w, h,
                                 style="skip"), 5),
           w, h, expected(idx_skip, w, h, palf), 6)
    expect("ANIM DLTA mode5 bits XOR DPaint",
           anim_file(idx, planes, pal, dlta_mode56(pb, w, h), 5, bits=4),
           w, h, exp, 6)
    for bits, name in ((0, "short horiz"), (1, "long horiz"),
                       (16, "short vertical"), (17, "long vertical"),
                       (2, "short XOR"), (32, "long info offsets"),
                       (16 | 32, "vertical long info")):
        expect(f"ANIM DLTA mode4 {name} bits={bits}",
               anim_file(idx, planes, pal, dlta_mode4(pb, w, h, bits), 4,
                         bits=bits), w, h, exp, 6)
    expect("ANIM DLTA mode4 RLC vertical",
           anim_file(idx_same, planes, pal,
                     dlta_mode4(planes_bytes(idx_same, planes), w, h,
                                16 | 8), 4, bits=16 | 8),
           w, h, expected(idx_same, w, h, palf), 6)
    expect("ANIM DLTA mode7 short",
           anim_file(idx, planes, pal, dlta_mode7(pb, w, h, 2), 7),
           w, h, exp, 6)
    expect("ANIM DLTA mode7 long",
           anim_file(idx, planes, pal, dlta_mode7(pb, w, h, 4), 7, bits=1),
           w, h, exp, 6)
    expect("ANIM DLTA mode8 short",
           anim_file(idx, planes, pal, dlta_mode8(pb, w, h, 2), 8),
           w, h, exp, 6)
    expect("ANIM DLTA mode8 long",
           anim_file(idx, planes, pal, dlta_mode8(pb, w, h, 4), 8, bits=1),
           w, h, exp, 6)
    # ligne impaire en longs : w=40 rowBytes=6, derniere colonne mot
    w2, h2 = 40, 9
    idx3 = rand_indices(rng, w2, h2, 15)
    pb3 = planes_bytes(idx3, planes)
    exp3 = expected(idx3, w2, h2, palf)
    expect("ANIM DLTA mode8 long rowBytes6",
           anim_file(idx3, planes, pal, dlta_mode8(pb3, w2, h2, 4), 8,
                     bits=1), w2, h2, exp3, 6)
    expect("ANIM DLTA mode7 long rowBytes6",
           anim_file(idx3, planes, pal, dlta_mode7(pb3, w2, h2, 4), 7,
                     bits=1), w2, h2, exp3, 6)
    expect("ANIM DLTA mode2 long rowBytes6",
           anim_file(idx3, planes, pal, dlta_mode23(pb3, 4), 2),
           w2, h2, exp3, 6)
    # DLTA HAM6
    idx_ham = [[(rng.randrange(4) << 4) | rng.randrange(16)
                for _ in range(32)] for _ in range(8)]
    expect("ANIM DLTA mode5 HAM6",
           anim_file(idx_ham, 6, pal, dlta_mode56(
               planes_bytes(idx_ham, 6), 32, 8), 5, camg=0x800),
           32, 8, expected(idx_ham, 32, 8, palf, ham_bits=4), 6)

    # ---- CDXL
    w, h = 32, 10
    idx = rand_indices(rng, w, h, 15)
    pal12 = [(rng.randrange(16) << 4, rng.randrange(16) << 4,
              rng.randrange(16) << 4) for _ in range(16)]
    pal12f = [((r >> 4) * 17, (g >> 4) * 17, (b >> 4) * 17)
              for r, g, b in pal12] + [(0, 0, 0)] * 240
    for arr in (0, 1, 2, 4, 6):
        expect(f"CDXL RGB arrangement {arr} palette12",
               cdxl_file(idx, 4, pal12, arr, audio=b"\x01\x02\x03\x04"),
               w, h, expected(idx, w, h, pal12f), 7)
    pal24 = rand_pal(rng, 16)
    expect("CDXL RGB type0 palette24 bit-planar",
           cdxl_file(idx, 4, pal24, 0, ftype=0), w, h,
           expected(idx, w, h, palette_from_cmap(
               b"".join(bytes(c) for c in pal24))), 7)
    idx_odd = rand_indices(rng, 21, 6, 15)
    expect("CDXL chunky largeur impaire paddee",
           cdxl_file(idx_odd, 4, pal12, 1, chunky_pad=True), 21, 6,
           expected(idx_odd, 21, 6, pal12f), 7)
    expect("CDXL chunky largeur impaire non paddee",
           cdxl_file(idx_odd, 4, pal12, 1), 21, 6,
           expected(idx_odd, 21, 6, pal12f), 7)
    idx_ham = [[(rng.randrange(4) << 4) | rng.randrange(16)
                for _ in range(32)] for _ in range(8)]
    for arr in (0, 1, 4):
        expect(f"CDXL HAM6 arrangement {arr}",
               cdxl_file(idx_ham, 6, pal12, arr, enc=1), 32, 8,
               expected(idx_ham, 32, 8, pal12f, ham_bits=4), 7)
    idx_ham8 = [[(rng.randrange(4) << 6) | rng.randrange(64)
                 for _ in range(32)] for _ in range(8)]
    pal64_12 = [(rng.randrange(16) << 4, rng.randrange(16) << 4,
                 rng.randrange(16) << 4) for _ in range(64)]
    pal64f = [((r >> 4) * 17, (g >> 4) * 17, (b >> 4) * 17)
              for r, g, b in pal64_12] + [(0, 0, 0)] * 192
    expect("CDXL HAM8 bit-line",
           cdxl_file(idx_ham8, 8, pal64_12, 4, enc=1), 32, 8,
           expected(idx_ham8, 32, 8, pal64f, ham_bits=6), 7)
    two = cdxl_file(idx, 4, pal12, 0) + cdxl_file(idx_odd, 4, pal12, 0)
    expect("CDXL 2 frames premiere seule", two, w, h,
           expected(idx, w, h, pal12f), 7)
    expect("CDXL sans palette gris",
           cdxl_file(idx, 4, [], 0), w, h,
           expected(idx, w, h, gray_palette(15)), 7)

    # ---- retours 4 / 0
    def expect_rc(name, data, rc, ctx):
        r = run_asm(data)
        ok = r is not None and r[0][0] == rc and r[0][5] == (73 | ctx << 8)
        check(name, ok, f"rc={r[0][0] if r else '?'} "
                        f"detail={r[0][5] if r else '?'}")
    expect_rc("FORM 8SVX inconnu rc4", form(b"8SVX", [chunk(b"VHDR", b"\x00" * 20)]), 4, 0)
    expect_rc("garbage rc4", bytes(rng.randrange(256) for _ in range(200)), 4, 0)
    expect_rc("vide rc4", b"", 4, 0)
    expect_rc("ILBM 24 plans truncated body rc0",
              form(b"ILBM", [bmhd(16, 4, 24), chunk(b"BODY", b"\x00" * 100)]), 0, 1)
    expect_rc("ILBM compression 2 rc4",
              form(b"ILBM", [bmhd(16, 4, 4, 0, 2), chunk(b"BODY", b"\x00" * 100)]), 4, 1)
    expect_rc("ILBM 0 plan rc0",
              form(b"ILBM", [bmhd(16, 4, 0), cmap_chunk(pal)]), 0, 1)
    expect_rc("ILBM BODY tronque rc0",
              form(b"ILBM", [bmhd(32, 8, 4), cmap_chunk(pal),
                             chunk(b"BODY", b"\x00" * 10)]), 0, 1)
    expect_rc("ILBM chunk taille tronquee rc0",
              b"FORM" + struct.pack(">I", 100) + b"ILBM" + b"BMHD" +
              struct.pack(">I", 500) + b"\x00" * 20, 0, 1)
    expect_rc("ANIM op J rc4",
              anim_file(idx, 4, pal, b"\x00" * 64, 74), 4, 6)
    expect_rc("ANIM DLTA masque plan rc4",
              anim_file(idx, 4, pal, dlta_mode56(pb, 32, 16), 5,
                        masking=1), 4, 6)
    yuv = bytearray(cdxl_file(idx, 4, pal12, 0))
    yuv[1] = 2
    expect_rc("CDXL YUV rc4 ctx7", bytes(yuv), 4, 7)
    dctv = bytearray(cdxl_file(idx, 4, pal12, 0))
    dctv[1] = 3
    expect_rc("CDXL DCTV rc4 ctx7", bytes(dctv), 4, 7)
    expect_rc("RGB8 run depasse rc0",
              rgb_file(8, [(255, 0, 0, 500, 0)], 10, 10), 0, 4)
    expect_rc("RGBN tronque rc0",
              rgb_file('N', [(255, 0, 0, 10, 0)], 10, 10), 0, 5)

    # ---- guard : outCap / workCap / budget / registres
    sample = ilbm_file(idx, 4, pal, comp=1)
    rc, out = guard(sample, 100)
    check("guard outCap rc2 detail16", rc == 0 and "rc=2" in out
          and f"detail={16 | 1 << 8}" in out, out)
    rc, out = guard(sample, 8 << 20, 100)
    check("guard workCap rc3 detail17", rc == 0 and "rc=3" in out
          and f"detail={17 | 1 << 8}" in out, out)
    need = int(out.split("workNeeded=")[1].split()[0])
    rc, out = guard(sample, 8 << 20, need)
    check("guard workCap exact workNeeded rc1",
          rc == 0 and "rc=1" in out, out)
    rc, out = guard(sample, 8 << 20, 8 << 20, 100)
    check("guard budget rc0 detail33", rc == 0 and "rc=0" in out
          and f"detail={33 | 1 << 8}" in out, out)
    rc, out = guard(rgb_file(8, runs8, 40, 16), 8 << 20, 0)
    check("guard RGB8 work 0 rc1", rc == 0 and "rc=1" in out, out)

    # ---- fuzz guard mutations + troncatures
    samples = [sample,
               anim_file(idx, 4, pal, dlta_mode56(pb, 32, 16), 5),
               anim_file(idx, 4, pal, dlta_mode4(pb, 32, 16, 17), 4, bits=17),
               cdxl_file(idx, 4, pal12, 0),
               rgb_file(8, runs8, 40, 16),
               ilbm_file(idx_ham, 6, pal, camg=0x800)]
    if data is not None:
        samples.append(data)
    nfuzz = 0
    bad = 0
    for si, s in enumerate(samples):
        for cut in range(0, len(s), max(1, len(s) // 40)):
            rc, out = guard(s[:cut])
            nfuzz += 1
            if rc != 0:
                bad += 1
                print("FUZZ troncature crash", si, cut, rc, out)
        for trial in range(90):
            m = bytearray(s)
            for _ in range(rng.randrange(1, 9)):
                m[rng.randrange(len(m))] = rng.randrange(256)
            rc, out = guard(bytes(m))
            nfuzz += 1
            if rc != 0:
                bad += 1
                print("FUZZ mutation crash", si, trial, rc, out)
    for trial in range(60):
        rc, out = guard(bytes(rng.randrange(256)
                              for _ in range(rng.randrange(0, 300))))
        nfuzz += 1
        if rc != 0:
            bad += 1
            print("FUZZ garbage crash", trial, rc, out)
    check(f"fuzz guard {nfuzz} cas sans crash", bad == 0, f"bad={bad}")

    print(f"\n{NCHECK[0]} checks, {len(FAILS)} echecs")
    if FAILS:
        print("ECHECS:", FAILS)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
