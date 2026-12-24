#!/usr/bin/env python3
"""Preuves v42 formats3 : TIFF LZW/predictor/JPEG, EPS texte, TGA/PSD/JPS,
signatures JP2/JXL (plan seulement, aucun decodeur).

Corpus Jerome ($NAV_CORPUS) compare pixel a pixel (BGRA) a
PIL : sample.tiff (LZW 320x200), sample-5.tiff (brut BE RGBA 640x960),
blue-tiff-jpeg-comp.tif (JPEG comp7 YCbCr 512x512, JPEGTables 347 :
compare au decodeur JPEG maison sur le flux tables+strip assemble,
meme echelle DCT thumb=160 -> 256x256), sample-1.eps (texte DSC
cairo sans apercu : refus rc0 detail 37|(2<<8)), sample.tga (code
DecodeTga extrait de main.asm, harnais genere), sample.psd
(harnais pcxpsd), sample_640_426.jps (voie JPEG, 640x426).
Synthetiques : LZW maison (encodeur Python valide par PIL/libtiff),
predictor 2 brut/PackBits/LZW bps8 et brut bps16, JPEG-dans-TIFF
3 variantes, refus comp6/predictor3/JPEG multi-strip/YCbCr brut/
LZW corrompu, EPS BeginPreview/BeginBinary/WMF seul, rc2/rc3.
Fuzz guard (pages PROT_NONE) : mutations/troncatures des 3 TIFF et
de l'EPS, aucun crash/timeout accepte.

Usage : python3 tests/test_formats3_v42.py
"""
import hashlib
import io
import os
import random
import struct
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FILES = os.environ.get("NAV_CORPUS", os.path.join(os.path.dirname(os.path.abspath(__file__)), "corpus-local"))
TMP = "/tmp/formats3-test"
FAILS = []


def check(name, cond, detail=""):
    print(("OK   " if cond else "ECHEC") + " " + name +
          (" " + detail if detail else ""))
    if not cond:
        FAILS.append(name)


def sha(b):
    return hashlib.sha256(b).hexdigest()[:12]


def bgra_of(im):
    rgba = im.convert("RGBA").tobytes()
    b = bytearray(len(rgba))
    b[0::4] = rgba[2::4]
    b[1::4] = rgba[1::4]
    b[2::4] = rgba[0::4]
    b[3::4] = rgba[3::4]
    return bytes(b)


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
    subprocess.run(["nasm", "-f", "elf64", "-i", ROOT + "/",
                    "tests/harness_pcxpsd.asm", "-o", TMP + "/hp.o"],
                   cwd=ROOT, check=True)
    subprocess.run(["ld", TMP + "/hp.o", "-o", TMP + "/harness_pcxpsd"],
                   check=True)
    build_tga_harness()


def build_tga_harness():
    """Harnais genere : DecodeTga/TgaPixel extraits tels quels de
    main.asm (aucun harnais TGA n'existe, le decodeur vit dans main).
    BudgetChargeEntry stubbe a succes. Cadre appelant simule :
    -8 entry, -16 len, -24 buf, -32 curseur, -40 W, -48 H,
    -56 type, -64 bpp, -72 pixels (voir DecodeNative .tga)."""
    main = open(os.path.join(ROOT, "main.asm")).read()
    start = main.index("\nDecodeTga:")
    end = main.index("\n; ------------------------------------------------------------ v18")
    code = main[start:end]
    assert "TgaPixel:" in code
    asm = """
BITS 64
default rel
section .bss
alignb 64
inbuf resb 16777216
outbuf resb 67108864
entry resb 512
hdr resb 32
section .text
global _start
BudgetChargeEntry:
    mov eax,1
    ret
""" + code + """
_start:
    mov r13,[rsp+16]              ; fichier
    mov r14,[rsp+24]              ; sortie
    mov rax,2
    mov rdi,r13
    xor esi,esi
    xor edx,edx
    syscall
    test rax,rax
    js .fail
    mov rbx,rax
    xor ebp,ebp
.readloop:
    mov rax,0
    mov rdi,rbx
    lea rsi,[inbuf]
    add rsi,rbp
    mov rdx,1048576
    syscall
    test rax,rax
    jle .readdone
    add rbp,rax
    jmp .readloop
.readdone:
    mov rax,3
    mov rdi,rbx
    syscall
    push rbp
    mov rbp,rsp
    sub rsp,128
    lea rax,[entry]
    mov [rbp-8],rax
    mov [rbp-16],rbp
    mov rax,[rbp]                 ; len sauve par push rbp ci-dessus
    mov [rbp-16],rax
    lea rax,[inbuf]
    mov [rbp-24],rax
    movzx eax,byte [rax]
    add rax,18
    lea rcx,[inbuf]
    add rax,rcx
    mov [rbp-32],rax              ; curseur
    lea rax,[inbuf]
    movzx eax,word [rax+12]
    mov [rbp-40],rax              ; W
    lea rax,[inbuf]
    movzx eax,word [rax+14]
    mov [rbp-48],rax              ; H
    lea rax,[inbuf]
    movzx eax,byte [rax+2]
    mov [rbp-56],rax              ; type
    lea rax,[inbuf]
    movzx eax,byte [rax+16]
    mov [rbp-64],rax              ; bpp
    lea rax,[outbuf]
    mov [rbp-72],rax
    call DecodeTga
    mov [hdr],rax
    mov rax,[rbp-40]
    mov [hdr+8],rax
    mov rax,[rbp-48]
    mov [hdr+16],rax
    mov rax,[rbp-40]
    imul rax,[rbp-48]
    shl rax,2
    mov [hdr+24],rax
    mov rax,2
    mov rdi,r14
    mov esi,0x241
    mov edx,0x1A4
    syscall
    test rax,rax
    js .fail
    mov rbx,rax
    mov rax,1
    mov rdi,rbx
    lea rsi,[hdr]
    mov rdx,32
    syscall
    cmp qword [hdr],1
    jne .close
    mov rax,1
    mov rdi,rbx
    lea rsi,[outbuf]
    mov rdx,[hdr+24]
    syscall
.close:
    mov rax,3
    mov rdi,rbx
    syscall
    xor edi,edi
    mov rax,60
    syscall
.fail:
    mov edi,1
    mov rax,60
    syscall
"""
    open(TMP + "/harness_tga.asm", "w").write(asm)
    subprocess.run(["nasm", "-f", "elf64", TMP + "/harness_tga.asm",
                    "-o", TMP + "/ht.o"], check=True)
    subprocess.run(["ld", TMP + "/ht.o", "-o", TMP + "/harness_tga"],
                   check=True)


def run_asm(mode, data, name="x.bin", thumb=160):
    path = os.path.join(TMP, name)
    with open(path, "wb") as f:
        f.write(data)
    out = path + ".out"
    p = subprocess.run([TMP + "/harness", mode, path, out, str(thumb)],
                       capture_output=True, timeout=30)
    if p.returncode != 0:
        return None
    d = open(out, "rb").read()
    return struct.unpack("<8q", d[:64]), d[64:]


def guard(data, *args):
    path = os.path.join(TMP, "g.bin")
    open(path, "wb").write(data)
    p = subprocess.run([TMP + "/guard", "a", path] +
                       [str(a) for a in args],
                       capture_output=True, text=True, timeout=15)
    return p.returncode, p.stdout.strip()


# ---------------------------------------------------------- TIFF synthetique
def make_tiff(w, h, spp, bps, photo, comp, strips, rps=None,
              predictor=None, jpegtables=None, bo="<"):
    entries = [(256, 4, [w]), (257, 4, [h]), (258, 3, [bps] * spp),
               (259, 3, [comp]), (262, 3, [photo]), (277, 3, [spp]),
               (278, 4, [rps or h]), (284, 3, [1])]
    if predictor is not None:
        entries.append((317, 3, [predictor]))
    n = len(entries) + 2 + (1 if jpegtables else 0)
    ifd_len = 2 + 12 * n + 4
    # zone externe (valeurs > 4 o) apres IFD, strips ensuite
    ext = bytearray()
    ext_base = 8 + ifd_len

    def ext_off(raw):
        off = ext_base + len(ext)
        ext.extend(raw)
        if len(ext) % 2:
            ext.append(0)
        return off

    # deux passes : offsets strips dependant de la taille externe,
    # qui depend des listes d'offsets (taille fixe) -> calcul direct
    ext_size = 0
    for tag, typ, vals in entries:
        sz = {3: 2, 4: 4}[typ] * len(vals)
        if sz > 4:
            ext_size += sz + (sz & 1)
    if len(strips) > 1:
        ext_size += 8 * len(strips)
    if jpegtables and len(jpegtables) > 4:
        ext_size += len(jpegtables) + (len(jpegtables) & 1)
    strip_base = ext_base + ext_size
    offs = []
    cur = strip_base
    for st in strips:
        offs.append(cur)
        cur += len(st)
    entries.append((273, 4, offs))
    entries.append((279, 4, [len(st) for st in strips]))
    entries.sort()
    out_entries = []
    for tag, typ, vals in entries:
        fmt = {3: "H", 4: "I"}[typ]
        raw = struct.pack(bo + str(len(vals)) + fmt, *vals)
        if len(raw) <= 4:
            out_entries.append(struct.pack(bo + "HHI", tag, typ,
                                           len(vals)) + raw.ljust(4, b"\0"))
        else:
            out_entries.append(struct.pack(bo + "HHII", tag, typ,
                                           len(vals), ext_off(raw)))
    if jpegtables:
        if len(jpegtables) <= 4:
            e = struct.pack(bo + "HHI", 347, 7, len(jpegtables)) + \
                jpegtables.ljust(4, b"\0")
        else:
            e = struct.pack(bo + "HHII", 347, 7, len(jpegtables),
                            ext_off(jpegtables))
        # insertion triee par tag
        pos = 0
        tags_sorted = [t for t, _, _ in entries]
        while pos < len(tags_sorted) and tags_sorted[pos] < 347:
            pos += 1
        out_entries.insert(pos, e)
    assert len(out_entries) == n
    ifd = struct.pack(bo + "H", n) + b"".join(out_entries) + \
        struct.pack(bo + "I", 0)
    hdr = (b"II" if bo == "<" else b"MM") + struct.pack(bo + "HI", 42, 8)
    return hdr + ifd + bytes(ext) + b"".join(strips)


def lzw_encode(data):
    """Encodeur LZW TIFF (MSB, early-change) miroir du decodeur ASM.
    Valide par PIL/libtiff dans le test."""
    out = bytearray()
    bitbuf = 0
    bitcnt = 0

    def write(code, width):
        nonlocal bitbuf, bitcnt
        bitbuf = (bitbuf << width) | code
        bitcnt += width
        while bitcnt >= 8:
            bitcnt -= 8
            out.append((bitbuf >> bitcnt) & 0xFF)
        bitbuf &= (1 << bitcnt) - 1

    table = {bytes([i]): i for i in range(256)}
    next_e = 258
    # etat decodeur simule
    next_d = 258
    width = 9
    prev = False

    def emit(code):
        nonlocal next_d, width, prev
        write(code, width)
        if code == 256:
            next_d, width, prev = 258, 9, False
            return
        if prev:
            next_d += 1
            if next_d >= (1 << width) - 1 and width < 12:
                width += 1
        prev = True

    emit(256)
    w = b""
    for byte in data:
        c = bytes([byte])
        if w + c in table:
            w += c
            continue
        emit(table[w])
        if next_e < 4096:
            table[w + c] = next_e
            next_e += 1
        if next_e >= 4096:
            emit(256)
            table = {bytes([i]): i for i in range(256)}
            next_e = 258
            w = c
        else:
            w = c
    if w:
        emit(table[w])
    write(257, width)
    if bitcnt:
        out.append((bitbuf << (8 - bitcnt)) & 0xFF)
    return bytes(out)


def predictor2_encode(rows, spp, bps=8, bo="<"):
    out = []
    for row in rows:
        if bps == 8:
            b = bytearray(row)
            for i in range(len(b) - 1, spp - 1, -1):
                b[i] = (b[i] - b[i - spp]) & 0xFF
            out.append(bytes(b))
        else:
            vals = list(struct.unpack(bo + str(len(row) // 2) + "H", row))
            for i in range(len(vals) - 1, spp - 1, -1):
                vals[i] = (vals[i] - vals[i - spp]) & 0xFFFF
            out.append(struct.pack(bo + str(len(vals)) + "H", *vals))
    return out


def packbits_encode(data):
    out = bytearray()
    i = 0
    while i < len(data):
        run = 1
        while i + run < len(data) and data[i + run] == data[i] and run < 128:
            run += 1
        if run >= 3:
            out += struct.pack("bB", 1 - run, data[i])
            i += run
        else:
            j = i
            while j < len(data) and j - i < 128:
                r2 = 1
                while j + r2 < len(data) and data[j + r2] == data[j] \
                        and r2 < 3:
                    r2 += 1
                if r2 >= 3 and j > i:
                    break
                j += r2
            out.append(j - i - 1)
            out += data[i:j]
            i = j
    return bytes(out)


def rgb_bgra(rows):
    out = bytearray()
    for row in rows:
        for x in range(0, len(row), 3):
            out += bytes([row[x + 2], row[x + 1], row[x], 255])
    return bytes(out)


def main():
    build()
    from PIL import Image

    # --- corpus TIFF
    for name in ("sample.tiff", "sample-5.tiff"):
        data = open(os.path.join(FILES, name), "rb").read()
        im = Image.open(io.BytesIO(data))
        ref = bgra_of(im)
        got = run_asm("a", data, name)
        check(name + " pixel-exact PIL",
              got and got[0][0] == 1 and got[0][1:3] == im.size and
              got[0][3] == im.size[0] and got[0][5] == im.size[1] and
              got[1] == ref,
              "%s %s sha=%s" % (im.size, im.mode, sha(ref)))

    # blue : JPEG comp7 + JPEGTables, compare au JPEG assemble
    blue_data = open(os.path.join(FILES, "blue-tiff-jpeg-comp.tif"), "rb").read()
    data = blue_data
    ifd = struct.unpack("<I", data[4:8])[0]
    n = struct.unpack("<H", data[ifd:ifd + 2])[0]
    tags = {}
    for i in range(n):
        e = data[ifd + 2 + 12 * i:ifd + 14 + 12 * i]
        tag, typ, cnt = struct.unpack("<HHI", e[:8])
        sz = {1: 1, 2: 1, 3: 2, 4: 4, 5: 8, 7: 1}[typ]
        tags[tag] = e[8:12] if cnt * sz <= 4 else \
            data[struct.unpack("<I", e[8:12])[0]:][:cnt * sz]
    assert struct.unpack("<H", tags[259][:2])[0] == 7
    assert struct.unpack("<H", tags[262][:2])[0] == 6
    strip_off = struct.unpack("<I", tags[273])[0]
    strip_len = struct.unpack("<I", tags[279])[0]
    strip = data[strip_off:strip_off + strip_len]
    combined = tags[347][:-2] + strip[2:]
    got = run_asm("a", data, "blue.tif")
    refj = run_asm("j", combined, "blue.jpg")
    check("blue-tiff-jpeg-comp.tif == JPEG tables+strip (256x256)",
          got and refj and got[0][0] == 1 and got[0][1:3] == (512, 512)
          and got[0][3] == 256 and got[0][5] == 256 and
          got[1] == refj[1], "sha=%s" % sha(got[1] if got else b""))
    pil_blue = Image.open(io.BytesIO(data)).convert("RGBA")
    pil_comb = Image.open(io.BytesIO(combined)).convert("RGBA")
    check("PIL blue == PIL combined (pleine taille)",
          pil_blue.tobytes() == pil_comb.tobytes(),
          "sha=%s" % sha(pil_blue.tobytes()))
    rc, out = guard(data)
    check("blue detail 37|6<<8 fmt T",
          rc == 0 and "detail=1573" in out and "fmt=T" in out, out)

    # --- EPS texte corpus
    eps = open(os.path.join(FILES, "sample-1.eps"), "rb").read()
    assert eps.startswith(b"%!PS-Adobe-3.0 EPSF-3.0")
    assert b"%%BeginPreview" not in eps and b"%%BeginBinary" not in eps
    rc, out = guard(eps)
    check("sample-1.eps refus propre detail 37|2<<8",
          rc == 0 and "rc=0" in out and "detail=549" in out, out)

    # --- synthetiques LZW / predictor
    rnd = random.Random(7)
    w, h = 37, 23
    rows = [bytes([(x * 5 + y * 11 + c * 40 + (x * y) % 7) % 256
                   for x in range(w) for c in range(3)])
            for y in range(h)]
    ref = rgb_bgra(rows)
    raw = b"".join(rows)
    lzw = lzw_encode(raw)
    tiff = make_tiff(w, h, 3, 8, 2, 5, [lzw])
    pil = Image.open(io.BytesIO(tiff))
    check("encodeur LZW synthetique valide par PIL",
          bgra_of(pil) == ref, "%d->%d o" % (len(raw), len(lzw)))
    got = run_asm("a", tiff, "syn-lzw.tiff")
    check("TIFF LZW synthetique pixel-exact",
          got and got[0][0] == 1 and got[1] == ref)
    # LZW gros, table pleine + ClearCode (donnees peu compressibles)
    big_rows = [bytes(rnd.randrange(256) for _ in range(200 * 3))
                for _ in range(120)]
    big_ref = rgb_bgra(big_rows)
    big_lzw = lzw_encode(b"".join(big_rows))
    tiff = make_tiff(200, 120, 3, 8, 2, 5, [big_lzw])
    check("LZW table pleine PIL", bgra_of(Image.open(io.BytesIO(tiff)))
          == big_ref, "%d o compresses" % len(big_lzw))
    got = run_asm("a", tiff, "syn-lzw-big.tiff")
    check("TIFF LZW table pleine pixel-exact",
          got and got[0][0] == 1 and got[1] == big_ref)
    # LZW multi-strips
    strips = [lzw_encode(b"".join(rows[:12])),
              lzw_encode(b"".join(rows[12:]))]
    tiff = make_tiff(w, h, 3, 8, 2, 5, strips, rps=12)
    got = run_asm("a", tiff, "syn-lzw-ms.tiff")
    check("TIFF LZW multi-strips pixel-exact",
          got and got[0][0] == 1 and got[1] == ref)
    # predictor 2 : brut, PackBits, LZW
    prows = predictor2_encode(rows, 3)
    for label, comp, strip in [
            ("brut", 1, b"".join(prows)),
            ("PackBits", 32773, packbits_encode(b"".join(prows))),
            ("LZW", 5, lzw_encode(b"".join(prows)))]:
        tiff = make_tiff(w, h, 3, 8, 2, comp, [strip], predictor=2)
        got = run_asm("a", tiff, "syn-pred.tiff")
        check("TIFF predictor2 %s pixel-exact" % label,
              got and got[0][0] == 1 and got[1] == ref)
    # predictor 2 bps16 BE
    rows16 = []
    ref16 = bytearray()
    for y in range(4):
        vals = []
        for x in range(9):
            rgb = [(x * 7000 + y * 3000) % 65536,
                   (x * 1000 + 40000) % 65536, 0x8000]
            vals += rgb
            ref16 += bytes([rgb[2] >> 8, rgb[1] >> 8, rgb[0] >> 8, 255])
        rows16.append(struct.pack(">27H", *vals))
    prows16 = predictor2_encode(rows16, 3, bps=16, bo=">")
    tiff = make_tiff(9, 4, 3, 16, 2, 1, [b"".join(prows16)],
                     predictor=2, bo=">")
    got = run_asm("a", tiff, "syn-pred16.tiff")
    check("TIFF predictor2 16bits BE pixel-exact",
          got and got[0][0] == 1 and got[1] == bytes(ref16))
    # refus TIFF
    for label, tiff in [
            ("comp6 old-JPEG", make_tiff(w, h, 3, 8, 2, 6, [raw])),
            ("predictor3", make_tiff(w, h, 3, 8, 2, 1, [raw],
                                     predictor=3)),
            ("YCbCr brut", make_tiff(w, h, 3, 8, 6, 1, [raw])),
            ("deflate 32946", make_tiff(w, h, 3, 8, 2, 32946, [raw]))]:
        rc, out = guard(tiff)
        check("TIFF %s refuse" % label, rc == 0 and "rc=0" in out, out)
    # LZW corrompu : codes 9 bits [256, 65, 300] (300 > nextCode 258)
    bits = (256 << 18) | (65 << 9) | 300
    bad = bits.to_bytes(4, "big")
    tiff = make_tiff(10, 10, 3, 8, 2, 5, [bad])
    rc, out = guard(tiff)
    check("TIFF LZW code invalide refuse", rc == 0 and "rc=0" in out, out)
    tiff = make_tiff(w, h, 3, 8, 2, 5, [lzw[:len(lzw) // 2]])
    rc, out = guard(tiff)
    check("TIFF LZW tronque refuse", rc == 0 and "rc=0" in out, out)

    # --- JPEG-dans-TIFF synthetique, 3 variantes
    im = Image.new("RGB", (64, 48))
    im.putdata([((x * 4) % 256, (y * 5) % 256, ((x + y) * 3) % 256)
                for y in range(48) for x in range(64)])
    buf = io.BytesIO()
    im.save(buf, "JPEG", quality=90)
    jpg = buf.getvalue()
    # decoupe segments : tables = SOI+DQT/DHT+EOI, reste = strip
    segs = []
    i = 2
    while i + 1 < len(jpg):
        assert jpg[i] == 0xFF
        marker = jpg[i + 1]
        if marker == 0xDA:
            segs.append((marker, jpg[i:]))
            break
        ln = struct.unpack(">H", jpg[i + 2:i + 4])[0]
        segs.append((marker, jpg[i:i + 2 + ln]))
        i += 2 + ln
    tables = b"\xff\xd8" + b"".join(s for m, s in segs
                                    if m in (0xDB, 0xC4)) + b"\xff\xd9"
    rest = b"".join(s for m, s in segs if m not in (0xDB, 0xC4))
    refj = run_asm("j", jpg, "syn.jpg")
    for label, strip, tab in [
            ("tables+strip SOI", b"\xff\xd8" + rest, tables),
            ("tables+strip abrege", rest, tables),
            ("strip JPEG complet sans tables", jpg, None)]:
        tiff = make_tiff(64, 48, 3, 8, 6, 7, [strip], jpegtables=tab)
        got = run_asm("a", tiff, "syn-jpegtiff.tif")
        check("JPEG-TIFF %s == JPEG direct" % label,
              got and refj and got[0][0] == 1 and
              got[0][1:3] == (64, 48) and got[1] == refj[1])
    tiff = make_tiff(64, 48, 3, 8, 6, 7, [jpg, jpg], rps=24)
    rc, out = guard(tiff)
    check("JPEG-TIFF multi-strip refuse", rc == 0 and "rc=0" in out, out)
    tiff = make_tiff(64, 48, 3, 8, 6, 7, [b"\xff\xd8" + rest],
                     jpegtables=b"\xff\xd8\xff\xd9")
    rc, out = guard(tiff)
    check("JPEG-TIFF tables vides refuse detail 37|7<<8",
          rc == 0 and "rc=0" in out and "detail=1829" in out, out)

    # --- EPS synthetiques
    for label, data, detail in [
            ("BeginPreview", b"%!PS-Adobe-3.0 EPSF-3.0\n"
             b"%%BeginPreview: 4 4 8 1\n%% 00112233\n%%EndPreview\n"
             b"%%EOF\n", 37 + (4 << 8)),
            ("BeginBinary", b"%!PS-Adobe-3.0 EPSF-3.0\n"
             b"%%BeginBinary: 4\nabcd\n%%EndBinary\n%%EOF\n",
             37 + (5 << 8)),
            ("BeginData", b"%!PS-Adobe-3.0 EPSF-3.0\n"
             b"%%BeginData: 4 Binary Bytes\nabcd\n%%EndData\n",
             37 + (5 << 8))]:
        rc, out = guard(data)
        check("EPS texte %s detail %d" % (label, detail),
              rc == 0 and "rc=0" in out and
              ("detail=%d" % detail) in out, out)
    ps = b"%!PS-Adobe-3.0 EPSF-3.0\n%%BoundingBox: 0 0 9 5\n%%EOF\n"
    wmf = bytes([0xD7, 0xCD, 0xC6, 0x9A]) + b"\0" * 18
    eps_wmf = bytes([0xC5, 0xD0, 0xD3, 0xC6]) + struct.pack(
        "<6IH", 30, len(ps), 30 + len(ps), len(wmf), 0, 0, 0xFFFF) + \
        ps + wmf
    rc, out = guard(eps_wmf)
    check("EPS DOS WMF seul detail 37|3<<8",
          rc == 0 and "rc=0" in out and "detail=805" in out, out)
    eps_none = bytes([0xC5, 0xD0, 0xD3, 0xC6]) + struct.pack(
        "<6IH", 30, len(ps), 0, 0, 0, 0, 0xFFFF) + ps
    rc, out = guard(eps_none)
    check("EPS DOS sans apercu detail 37|1<<8",
          rc == 0 and "rc=0" in out and "detail=293" in out, out)

    # --- TGA / PSD / JPS corpus
    tga = open(os.path.join(FILES, "sample.tga"), "rb").read()
    path = os.path.join(TMP, "sample.tga")
    open(path, "wb").write(tga)
    subprocess.run([TMP + "/harness_tga", path, TMP + "/tga.out"],
                   check=True)
    d = open(TMP + "/tga.out", "rb").read()
    hdr = struct.unpack("<4q", d[:32])
    ref = bgra_of(Image.open(io.BytesIO(tga)))
    check("sample.tga DecodeTga (main.asm) pixel-exact PIL",
          hdr[0] == 1 and hdr[1:3] == (96, 60) and d[32:] == ref,
          "type=%d bpp=%d sha=%s" % (tga[2], tga[16], sha(ref)))
    psd = open(os.path.join(FILES, "sample.psd"), "rb").read()
    path = os.path.join(TMP, "sample.psd")
    open(path, "wb").write(psd)
    subprocess.run([TMP + "/harness_pcxpsd", "d", path,
                    TMP + "/psd.out", "160"], check=True)
    d = open(TMP + "/psd.out", "rb").read()
    hdr = struct.unpack("<10q", d[:80])
    ref = bgra_of(Image.open(io.BytesIO(psd)))
    check("sample.psd DecodePsdNative pixel-exact PIL",
          hdr[0] == 1 and hdr[1:5] == (96, 60, 96, 60) and
          d[80:] == ref, "detail=%d sha=%s" % (hdr[5], sha(ref)))
    jps = open(os.path.join(FILES, "sample_640_426.jps"), "rb").read()
    got = run_asm("j", jps, "sample.jps")
    pil_jps = Image.open(io.BytesIO(jps))
    check("sample_640_426.jps voie JPEG 640x426 -> 160x107",
          got and got[0][0] == 1 and got[0][1:3] == (640, 426) and
          got[0][3] == 160 and got[0][5] == 107 and
          pil_jps.size == (640, 426),
          "sha=%s" % sha(got[1] if got else b""))
    # ecart moyen vs PIL redimensionne BOX (echelle DCT != BOX, borne)
    small = pil_jps.convert("RGB").resize((160, 107), Image.BOX)
    refb = bgra_of(small)
    if got and len(got[1]) == len(refb):
        mad = sum(abs(a - b) for a, b in zip(got[1], refb)) / len(refb)
    else:
        mad = 999
    check("JPS ecart moyen vs PIL BOX < 12", mad < 12, "MAD=%.2f" % mad)

    # --- JP2 / JXL : signatures, aucun decodeur (voir PLAN-JP2-JXL.md)
    jp2_sig = bytes.fromhex("0000000c6a5020200d0a870a")
    for name in ("sample.jp2", "sample1.jp2"):
        data = open(os.path.join(FILES, name), "rb").read()
        check(name + " signature JP2 + ftyp jp2",
              data[:12] == jp2_sig and data[16:20] == b"ftyp" and
              data[20:24] == b"jp2 ",
              "%d o PIL %s" % (len(data),
                                Image.open(io.BytesIO(data)).size))
        rc, out = guard(data)
        check(name + " non route anieps rc0 (plan detail70 rc4)",
              rc == 0 and "rc=0" in out, out)
    jxl = open(os.path.join(FILES, "sample.jxl"), "rb").read()
    check("sample.jxl codestream FF0A", jxl[:2] == b"\xff\x0a",
          "%d o" % len(jxl))
    rc, out = guard(jxl)
    check("sample.jxl non route anieps rc0 (plan detail71 rc4)",
          rc == 0 and "rc=0" in out, out)
    plan = open(os.path.join(ROOT, "PLAN-JP2-JXL.md")).read()
    for token in ("00 00 00 0C 6A 50 20 20 0D 0A 87 0A", "FF 0A",
                  "detail 70", "detail 71", "retour 4"):
        check("PLAN-JP2-JXL.md contient %r" % token, token in plan)

    # --- rc2 / rc3
    lzw_data = open(os.path.join(FILES, "sample.tiff"), "rb").read()
    rc, out = guard(lzw_data, 1024, 1 << 20)
    check("LZW outCap petit rc2", rc == 0 and "rc=2" in out, out)
    rc, out = guard(lzw_data, 1 << 22, 1024)
    check("LZW workCap petit rc3 workNeeded",
          rc == 0 and "rc=3" in out and "workNeeded=0" not in out, out)
    rc, out = guard(blue_data, 1024, 1 << 20)
    check("JPEG-TIFF outCap petit rc2", rc == 0 and "rc=2" in out, out)
    rc, out = guard(blue_data, 1 << 22, 4096)
    check("JPEG-TIFF workCap petit rc3 workNeeded majore",
          rc == 0 and "rc=3" in out and "workNeeded=0" not in out, out)

    # --- fuzz guard TIFF/EPS
    seeds = [open(os.path.join(FILES, n), "rb").read() for n in
             ("sample.tiff", "sample-5.tiff",
              "blue-tiff-jpeg-comp.tif", "sample-1.eps")]
    rnd = random.Random(4242)
    crashes = 0
    total = 0
    for si, seed in enumerate(seeds):
        variants = []
        for cut in (0, 1, 4, 8, 12, 30, 64, 100, 500, 1000,
                    len(seed) // 3, len(seed) // 2, len(seed) - 1):
            if 0 <= cut < len(seed):
                variants.append(seed[:cut])
        nmut = 70 if si == 2 else 110
        for _ in range(nmut):
            d = bytearray(seed)
            for _ in range(rnd.randrange(1, 9)):
                d[rnd.randrange(len(d))] = rnd.randrange(256)
            variants.append(bytes(d))
        for _ in range(60):
            d = bytearray(seed)
            pos = rnd.randrange(min(4096, len(d) - 4))
            struct.pack_into("<I", d, pos, rnd.choice(
                [0, 1, 5, 7, 42, 317, 347, 0xFFFFFFFF, 0x7FFFFFFF,
                 len(d), len(d) + 1, rnd.randrange(1 << 31)]))
            variants.append(bytes(d))
        for v in variants:
            total += 1
            try:
                rc, out = guard(v)
                if rc != 0:
                    crashes += 1
                    print("  crash seed=%d rc=%s %s" % (si, rc, out))
            except subprocess.TimeoutExpired:
                crashes += 1
                print("  timeout seed=%d" % si)
    check("fuzz guard TIFF/EPS %d cas" % total, crashes == 0,
          "%d crash/timeout" % crashes)

    print()
    if FAILS:
        print("ECHECS:", FAILS)
        return 1
    print("TOUT OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
