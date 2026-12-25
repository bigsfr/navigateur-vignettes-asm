#!/usr/bin/env python3
# Tests decodeurs SAI2 (thum/jssf -> JPEG) et GRP (SZDD -> BMP) maison
# (sai2grp.inc) + verification du decodeur TGA existant de main.asm
# (DecodeTga/TgaPixel extraits tels quels, cadre DecodeNative simule).
# References independantes : Pillow (JPEG/BMP/TGA), encodeurs synthetiques
# SAI2/SZDD ci-dessous, fichiers reels de Jerome si presents.
# Fuzz guard : pages PROT_NONE apres entree/pixels/work.
import hashlib, io, os, random, re, struct, subprocess, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TMP = tempfile.mkdtemp(prefix="sai2grp-test-")
HARNESS = os.path.join(TMP, "harness_sai2grp")
GUARD = os.path.join(TMP, "guard_sai2grp")
REAL = os.path.expanduser("~/workspace/user/files")

def sha(b):
    return hashlib.sha256(b).hexdigest()

# ------------------------------------------------------------ SAI2 synthetique
def jpeg_to_jssf(jpeg, w, h, channels):
    """JPEG baseline Huffman standard 4:4:4, RST a chaque rangee de MCU
    -> blob jssf (quant + rangees prefixees u16 LE)."""
    assert jpeg[:2] == b"\xff\xd8"
    quants = []
    pos = 2
    while True:
        assert jpeg[pos] == 0xFF
        marker = jpeg[pos + 1]
        ln = struct.unpack_from(">H", jpeg, pos + 2)[0]
        if marker == 0xDA:
            scan = jpeg[pos + 2 + ln:]
            break
        if marker == 0xDB:
            assert ln == 67
            quants.append(jpeg[pos + 5:pos + 69])
        pos += 2 + ln
    assert len(quants) == (1 if channels == 1 else 2), quants
    rows = []
    cur = bytearray()
    i = 0
    while i < len(scan):
        if scan[i] == 0xFF and i + 1 < len(scan) and scan[i + 1] != 0:
            assert 0xD0 <= scan[i + 1] <= 0xD9, hex(scan[i + 1])
            rows.append(bytes(cur)); cur = bytearray(); i += 2
            if scan[i - 1] == 0xD9:
                break
        else:
            cur.append(scan[i]); i += 1
    assert len(rows) == (h + 7) // 8, (len(rows), h)
    out = bytearray(b"jssf") + struct.pack("<HHH", w, h, channels)
    for q in quants:
        out += q
    for r in rows:
        out += struct.pack("<H", len(r)) + r
    return bytes(out)

def make_sai2(canvas_w, canvas_h, thumb_w, thumb_h, thumb_blob,
              extra_chunks=()):
    """extra_chunks : liste (tag, id, blob) apres thum."""
    chunks = [(b"thum", 0, struct.pack("<II", thumb_w, thumb_h) + thumb_blob)]
    chunks += list(extra_chunks)
    header = bytearray()
    header += b"SAI-CANVAS-TYPE0"
    header += struct.pack("<IIIII", 0x100, canvas_w, canvas_h, 0, len(chunks))
    header += struct.pack("<I", 2) + bytes(16)
    header += struct.pack("<I", 0xFF808080) + b"norm"
    assert len(header) == 64
    offset = 64 + 16 * len(chunks)
    table = bytearray(); body = bytearray()
    for tag, cid, blob in chunks:
        table += tag + struct.pack("<III", cid, offset, 0)
        body += blob
        offset += len(blob)
    return bytes(header) + bytes(table) + bytes(body)

def pil_jpeg(mode, w, h):
    from PIL import Image
    im = Image.new(mode, (w, h))
    px = []
    for y in range(h):
        for x in range(w):
            if mode == "RGB":
                px.append(((x * 6) % 256, (y * 10) % 256, ((x + y) * 4) % 256))
            else:
                px.append((x * 6 + y * 3) % 256)
    im.putdata(px)
    buf = io.BytesIO()
    im.save(buf, "JPEG", quality=90, subsampling=0,
            restart_marker_blocks=(w + 7) // 8)
    return buf.getvalue()

def pil_bgra(jpeg):
    from PIL import Image
    im = Image.open(io.BytesIO(jpeg)); im.load()
    rgb = im.convert("RGB").tobytes()
    out = bytearray()
    for i in range(0, len(rgb), 3):
        out += bytes([rgb[i + 2], rgb[i + 1], rgb[i], 255])
    return bytes(out)

def mae(a, b):
    assert len(a) == len(b), (len(a), len(b))
    diffs = [abs(a[i] - b[i]) for i in range(len(a)) if i % 4 != 3]
    return sum(diffs) / len(diffs), max(diffs)

# ------------------------------------------------------------ GRP synthetique
def szdd_encode(data, greedy=False):
    """Encodeur SZDD : anneau espaces, curseur 4080, drapeaux LSB."""
    out = bytearray(b"SZDD\x88\xf0'3A\x00") + struct.pack("<I", len(data))
    pos = 0
    while pos < len(data):
        flag_at = len(out); out.append(0); flag = 0
        for bit in range(8):
            if pos >= len(data):
                break
            best_len, best_pos = 0, 0
            if greedy:
                # source = sortie precedente (s < pos) ou espaces (s < 0)
                for s in range(max(-4096, pos - 4096), pos):
                    ln = 0
                    while ln < 18 and pos + ln < len(data):
                        src = 0x20 if s + ln < 0 else data[s + ln]
                        if src != data[pos + ln]:
                            break
                        ln += 1
                    if ln > best_len:
                        best_len, best_pos = ln, (4080 + s) & 0xFFF
                        if ln == 18:
                            break
            if best_len >= 3:
                out.append(best_pos & 0xFF)
                out.append(((best_pos >> 4) & 0xF0) | (best_len - 3))
                pos += best_len
            else:
                flag |= 1 << bit
                out.append(data[pos]); pos += 1
        out[flag_at] = flag
    return bytes(out)

def make_bmp8(w, h):
    from PIL import Image
    im = Image.new("P", (w, h))
    im.putpalette([i % 256 for i in range(768)])
    im.putdata([(x // 8 + y // 8) % 4 for y in range(h) for x in range(w)])
    buf = io.BytesIO(); im.save(buf, "BMP")
    return buf.getvalue()

# ------------------------------------------------------------ harnais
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
extern __attribute__((ms_abi)) int DecodeSai2Native(
    const uint8_t*, uint64_t, uint32_t, Info*);
extern __attribute__((ms_abi)) int DecodeGrpNative(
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
    size_t pixCap = argc > 3 ? strtoull(argv[3], NULL, 10) : (8u << 20);
    size_t workCap = argc > 4 ? strtoull(argv[4], NULL, 10) : (8u << 20);
    uint8_t *pix = guard_alloc(pixCap ? pixCap : 1, pixCap);
    uint8_t *work = guard_alloc(workCap ? workCap : 1, workCap);
    Info info; memset(&info, 0, sizeof(info));
    info.outPtr = pix; info.outCap = pixCap;
    info.workPtr = work; info.workSize = workCap;
    if (argc > 5) info.budget = strtoll(argv[5], NULL, 10);
    int rc = (argc > 2 && argv[2][0] == 'd')
        ? DecodeGrpNative(buf, len, 256, &info)
        : DecodeSai2Native(buf, len, 256, &info);
    printf("rc=%d src=%ux%u out=%ux%u detail=%u fmt=%c workNeeded=%llu\n",
           rc, info.srcW, info.srcH, info.outW, info.outH, info.detail,
           info.fmt ? (char)info.fmt : '-',
           (unsigned long long)info.workNeeded);
    return (rc >= 0 && rc <= 4) ? 0 : 1;
}
"""

def build():
    subprocess.run(["nasm", "-f", "elf64", "-i", ROOT + "/",
                    os.path.join(ROOT, "tests", "harness_sai2grp.asm"),
                    "-o", os.path.join(TMP, "h.o")], check=True)
    subprocess.run(["ld", os.path.join(TMP, "h.o"), "-o", HARNESS],
                   check=True)
    # assemblage win64 (la cible main.asm) sans edition de liens
    subprocess.run(["nasm", "-f", "win64", "-i", ROOT + "/",
                    os.path.join(ROOT, "tests", "harness_sai2grp.asm"),
                    "-o", os.path.join(TMP, "h_win.obj")], check=True)
    subprocess.run(["nasm", "-f", "elf64", "-DGUARD_LIB", "-i", ROOT + "/",
                    os.path.join(ROOT, "tests", "harness_sai2grp.asm"),
                    "-o", os.path.join(TMP, "g.o")], check=True)
    open(os.path.join(TMP, "guard.c"), "w").write(GUARD_C)
    subprocess.run(["gcc", "-O2", os.path.join(TMP, "guard.c"),
                    os.path.join(TMP, "g.o"), "-o", GUARD], check=True)

def run(data, mode="c", thumb=1024):
    fin = os.path.join(TMP, "in.bin"); fout = os.path.join(TMP, "out.bin")
    open(fin, "wb").write(data)
    subprocess.run([HARNESS, mode, fin, fout, str(thumb)],
                   check=True, timeout=20)
    d = open(fout, "rb").read()
    return struct.unpack("<10Q", d[:80]), d[80:]

def run_guard(data, mode="c", *args):
    fin = os.path.join(TMP, "in.bin")
    open(fin, "wb").write(data)
    r = subprocess.run([GUARD, fin, mode] + [str(a) for a in args],
                       capture_output=True, text=True, timeout=20)
    assert r.returncode == 0, (r.returncode, r.stdout, r.stderr)
    m = re.search(r"rc=(\d+) src=(\d+)x(\d+) out=(\d+)x(\d+) "
                  r"detail=(\d+) fmt=(.) workNeeded=(\d+)", r.stdout)
    assert m, r.stdout
    return tuple(int(m.group(i)) for i in (1, 2, 3, 4, 5, 6, 8))

# ------------------------------------------------------------ TGA existant
TGA_WRAPPER = r"""
; Cadre DecodeNative simule (locaux -8 entree -16 len -24 buf
; -32 donnees -40 w -48 h -56 type -64 bpp -72 pixels), controles
; d'en-tete recopies de la branche .tga de main.asm, puis DecodeTga
; extrait tel quel de main.asm.
BITS 64
default rel
section .bss
alignb 64
inbuf resb 67108864
outbuf resb 268435456
entry resb 512
hdr resb 80
section .text
global _start
BudgetChargeEntry:
    mov eax,1
    ret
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
    xor r15,r15                   ; octets lus
.readloop:
    cmp r15,67108864
    jae .readdone
    mov rax,0
    mov rdi,rbx
    lea rsi,[inbuf]
    add rsi,r15
    mov rdx,1048576
    syscall
    test rax,rax
    jle .readdone
    add r15,rax
    jmp .readloop
.readdone:
    mov rax,3
    mov rdi,rbx
    syscall
    push rbp
    mov rbp,rsp
    sub rsp,256
    lea rax,[entry]
    mov [rbp-8],rax
    mov [rbp-16],r15
    lea rax,[inbuf]
    mov [rbp-24],rax
    mov qword [hdr],0
    cmp qword [rbp-16],18
    jb .result
    mov rax,[rbp-24]
    movzx eax,byte [rax+2]        ; type, comme main.asm
    cmp eax,2
    je .typeok
    cmp eax,3
    je .typeok
    cmp eax,10
    je .typeok
    jmp .result
.typeok:
    mov [rbp-56],rax
    mov rax,[rbp-24]
    movzx eax,word [rax+12]
    mov [rbp-40],rax
    mov rax,[rbp-24]
    movzx eax,word [rax+14]
    mov [rbp-48],rax
    mov rax,[rbp-24]
    movzx eax,byte [rax+16]
    mov [rbp-64],rax
    cmp eax,24
    je .bppok
    cmp eax,32
    je .bppok
    cmp eax,8
    je .bppok
    jmp .result
.bppok:
    cmp qword [rbp-40],1
    jb .result
    cmp qword [rbp-40],16384
    ja .result
    cmp qword [rbp-48],1
    jb .result
    cmp qword [rbp-48],16384
    ja .result
    mov rax,[rbp-40]
    imul rax,[rbp-48]
    cmp rax,67108864
    ja .result
    mov rax,[rbp-24]
    movzx eax,byte [rax]
    add rax,18
    add rax,[rbp-24]
    mov [rbp-32],rax              ; donnees (id saute, palette ignoree)
    lea rax,[outbuf]
    mov [rbp-72],rax
    call DecodeTga
    mov [hdr],rax
.result:
    mov rax,[rbp-40]
    mov [hdr+8],rax
    mov rax,[rbp-48]
    mov [hdr+16],rax
    mov rax,[rbp-40]
    mov [hdr+24],rax
    mov rax,[rbp-48]
    mov [hdr+32],rax
    lea rax,[entry]
    mov eax,[rax+368]
    mov [hdr+40],rax
    mov qword [hdr+48],'T'
    leave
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
    mov rdx,80
    syscall
    cmp qword [hdr],1
    jne .close
    mov rax,[hdr+24]
    imul rax,[hdr+32]
    shl rax,2
    mov rdx,rax
    mov rax,1
    mov rdi,rbx
    lea rsi,[outbuf]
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

def build_tga():
    main = open(os.path.join(ROOT, "main.asm")).read()
    start = main.index("; DecodeTga : cadre DecodeNative")
    end = main.index("; ------------------------------------------------------------ v18")
    extracted = main[start:end]
    assert "DecodeTga:" in extracted and "TgaPixel:" in extracted
    src = os.path.join(TMP, "harness_tga.asm")
    open(src, "w").write(TGA_WRAPPER + "\n" + extracted)
    subprocess.run(["nasm", "-f", "elf64", src,
                    "-o", os.path.join(TMP, "t.o")], check=True)
    exe = os.path.join(TMP, "harness_tga")
    subprocess.run(["ld", os.path.join(TMP, "t.o"), "-o", exe], check=True)
    return exe

def run_tga(exe, data):
    fin = os.path.join(TMP, "in.tga"); fout = os.path.join(TMP, "out.bin")
    open(fin, "wb").write(data)
    subprocess.run([exe, fin, fout], check=True, timeout=20)
    d = open(fout, "rb").read()
    return struct.unpack("<10Q", d[:80]), d[80:]

def tga_header(img_type, w, h, bpp, desc=0x20, idlen=0):
    return bytes([idlen, 0, img_type]) + bytes(9) + \
        struct.pack("<HHBB", w, h, bpp, desc)

# ------------------------------------------------------------
def main():
    build()

    # 1. SAI2 synthetique couleur 37x23, canvas 1000x700, chunks en plus
    jpeg = pil_jpeg("RGB", 37, 23)
    jssf = jpeg_to_jssf(jpeg, 37, 23, 3)
    sai2 = make_sai2(1000, 700, 37, 23, jssf,
                     extra_chunks=[(b"hist", 0, b"2018.01.01.2\0" + bytes(32)),
                                   (b"intg", 0, b"dpcm" + bytes(64))])
    hdr, px = run(sai2, "c")
    assert hdr[0] == 1 and hdr[1:5] == (1000, 700, 37, 23), hdr
    assert hdr[5] == 78 and hdr[6] == ord('2') and hdr[8] == 1, hdr
    m, mx = mae(px, pil_bgra(jpeg))
    assert m < 1.0 and mx <= 8, (m, mx)
    print("OK sai2 synthetique couleur 37x23 MAE %.3f max %d" % (m, mx))

    # 2. SAI2 synthetique gris 1 canal
    jpeg_g = pil_jpeg("L", 37, 23)
    sai2_g = make_sai2(37, 23, 37, 23, jpeg_to_jssf(jpeg_g, 37, 23, 1))
    hdr, px = run(sai2_g, "c")
    assert hdr[0] == 1 and hdr[3:5] == (37, 23), hdr
    m, mx = mae(px, pil_bgra(jpeg_g))
    assert m < 1.0 and mx <= 8, (m, mx)
    print("OK sai2 synthetique gris MAE %.3f max %d" % (m, mx))

    # 3. SAI2 refus propres
    dpcm = make_sai2(100, 100, 10, 10, b"dpcm" + bytes(100))
    hdr, _ = run(dpcm, "c")
    assert hdr[0] == 4 and hdr[5] == 78 + (3 << 8), hdr
    nothum = make_sai2(100, 100, 10, 10, b"jssf" + bytes(100))
    nothum = nothum.replace(b"thum", b"hist", 1)
    hdr, _ = run(nothum, "c")
    assert hdr[0] == 4 and hdr[5] == 78 + (2 << 8), hdr
    badchan = bytearray(sai2)
    # canaux jssf : thum a 64+16*3=112, +12 en-tete thum/tag, +4 = 128.. wait
    thum_off = struct.unpack_from("<I", sai2, 64 + 8)[0]
    struct.pack_into("<H", badchan, thum_off + 16, 2)
    hdr, _ = run(bytes(badchan), "c")
    assert hdr[0] == 4 and hdr[5] == 78 + (4 << 8), hdr
    hdr, _ = run(b"SAI-CANVAS-TYPE1" + bytes(100), "c")
    assert hdr[0] == 0 and hdr[5] == 78 + (1 << 8), hdr
    hdr, _ = run(sai2[:thum_off + 40], "c")  # rangees tronquees
    assert hdr[0] == 0 and hdr[5] >> 8 == 4, hdr
    print("OK sai2 refus dpcm/sans thum/canaux/signature/tronque")

    # 4. GRP synthetique litteral (BMP 24bpp) et matchs (BMP 8bpp motifs)
    from PIL import Image
    im = Image.new("RGB", (53, 31))
    im.putdata([((x * 4) % 256, (y * 7) % 256, 99)
                for y in range(31) for x in range(53)])
    buf = io.BytesIO(); im.save(buf, "BMP"); bmp24 = buf.getvalue()
    hdr, px = run(szdd_encode(bmp24), "d")
    assert hdr[0] == 1 and hdr[1:5] == (53, 31, 53, 31), hdr
    assert hdr[5] == 79 and hdr[6] == ord('Z'), hdr
    exp = bytearray()
    for r, g, b in im.getdata():
        exp += bytes([b, g, r, 255])
    assert px == bytes(exp)
    bmp8 = make_bmp8(128, 64)
    grp8 = szdd_encode(bmp8, greedy=True)
    assert len(grp8) < len(bmp8) // 2, (len(grp8), len(bmp8))
    hdr, px = run(grp8, "d")
    assert hdr[0] == 1 and hdr[1:5] == (128, 64, 128, 64), hdr
    im8 = Image.open(io.BytesIO(bmp8)); im8.load()
    rgb = im8.convert("RGB").tobytes()
    exp = bytearray()
    for i in range(0, len(rgb), 3):
        exp += bytes([rgb[i + 2], rgb[i + 1], rgb[i], 255])
    assert px == bytes(exp)
    print("OK grp synthetique litteral + matchs (%d -> %d o)"
          % (len(bmp8), len(grp8)))

    # 5. GRP refus propres
    hdr, _ = run(szdd_encode(b"pas un bmp, juste du texte....."), "d")
    assert hdr[0] == 4 and hdr[5] == 79 + (4 << 8), hdr
    hdr, _ = run(szdd_encode(bmp24)[:40], "d")
    assert hdr[0] == 0 and hdr[5] == 79 + (3 << 8), hdr
    hdr, _ = run(b"SZDD" + bytes(30), "d")
    assert hdr[0] == 0 and hdr[5] == 79 + (1 << 8), hdr
    print("OK grp refus non-BMP/tronque/signature")

    # 6. capacites : modes harnais + bornes exactes guard + budget
    for mode, rc, low in [("co", 2, 16), ("cw", 3, 17),
                          ("do", 2, 16), ("dw", 3, 17)]:
        data = sai2 if mode[0] == "c" else szdd_encode(bmp24)
        hdr, _ = run(data, mode)
        assert hdr[0] == rc and (hdr[5] & 0xFF) == low, (mode, hdr)
    for data, mode, pixbytes in [(sai2, "c", 37 * 23 * 4),
                                 (grp8, "d", 128 * 64 * 4)]:
        hdr, _ = run(data, mode)
        need = hdr[7]
        assert run_guard(data, mode, pixbytes, need)[0] == 1
        assert run_guard(data, mode, pixbytes - 1, need)[0] == 2
        assert run_guard(data, mode, pixbytes, need - 1)[0] == 3
        rc, _, _, _, _, detail, _ = run_guard(data, mode, pixbytes, need, 1)
        assert rc == 0 and (detail & 0xFF) == 33, (mode, rc, detail)
    print("OK capacites out/work bornes exactes + budget 33")

    # 7. fichiers reels de Jerome
    real_sai2 = os.path.join(REAL, "NewCanvas1_0_vdb0.sai2")
    if os.path.exists(real_sai2):
        data = open(real_sai2, "rb").read()
        hdr, px = run(data, "c", thumb=1024)
        assert hdr[0] == 1 and hdr[1:5] == (2480, 3508, 310, 439), hdr
        assert sha(px) == ("e369b6be6044ec34adba42e3971d1c1b4b3257edd916"
                           "c5e33f8564395e7b377b"), sha(px)
        hdr, px = run(data, "c", thumb=128)
        assert hdr[0] == 1 and hdr[3:5] == (155, 220) and hdr[8] == 2, hdr
        assert sha(px) == ("eb9536a27810e1f742eb5522fec0d181be2439d9359"
                           "df1a6004487561ba820f8"), sha(px)
        print("OK reel NewCanvas1_0_vdb0.sai2 canvas 2480x3508 "
              "vignette 310x439 shaBGRA e369b6be... (thumb128: 155x220)")
    for name, dims, expect in [
            ("CARD04.GRP", (400, 40),
             "2eb7806ea49ac8367d0a9c75ccaca94d7dd4b4e6b0856a7db995f87c5c9c2d99"),
            ("S_YAN.GRP", (1728, 400),
             "f242cf8c779c329f600811a5360edd8366461eecc3b757ddfcf0397abc348524"),
            ("YAN1.GRP", (64, 176),
             "2f78b427a33ec16529b29e16b3a7d26ccf0b57dd836df274f78823634f8e4acd")]:
        path = os.path.join(REAL, name)
        if os.path.exists(path):
            hdr, px = run(open(path, "rb").read(), "d")
            assert hdr[0] == 1 and hdr[1:5] == dims + dims, (name, hdr)
            assert sha(px) == expect, (name, sha(px))
            print("OK reel %s %dx%d shaBGRA %s (identique Pillow)"
                  % (name, dims[0], dims[1], expect[:8]))

    # 8. TGA existant (main.asm) : fresnelBasic + synthetiques
    tga = build_tga()
    fresnel = os.path.join(REAL, "fresnelBasic.tga")
    if os.path.exists(fresnel):
        hdr, px = run_tga(tga, open(fresnel, "rb").read())
        assert hdr[0] == 1 and hdr[1:5] == (512, 1, 512, 1), hdr
        assert sha(px) == ("67fb8153d4c11f6f066d51f50f168aedeca53a22629"
                           "c2a0728a8576688e0eed7"), sha(px)
        print("OK tga reel fresnelBasic.tga 512x1 type2 24bpp "
              "shaBGRA 67fb8153... (identique Pillow)")
    # type 10 RLE, origine haut (desc 0x20) : run de 4 rouges, 4 bruts
    data = tga_header(10, 4, 2, 24) + bytes([0x83, 0, 0, 255,
                                              0x03, 255, 0, 0, 0, 255, 0,
                                              0, 0, 255, 10, 20, 30])
    hdr, px = run_tga(tga, data)
    assert hdr[0] == 1 and px == (bytes([0, 0, 255, 255]) * 4 +
                                  bytes([255, 0, 0, 255, 0, 255, 0, 255,
                                         0, 0, 255, 255, 10, 20, 30, 255])), px.hex()
    # type 3 gris, origine bas (desc 0) : retournement vertical
    data = tga_header(3, 2, 2, 8, desc=0) + bytes([10, 20, 30, 40])
    hdr, px = run_tga(tga, data)
    assert hdr[0] == 1 and px == b"".join(
        bytes([v, v, v, 255]) for v in (30, 40, 10, 20)), px.hex()
    # type 2 32bpp alpha conserve
    data = tga_header(2, 2, 1, 32) + bytes([1, 2, 3, 4, 5, 6, 7, 8])
    hdr, px = run_tga(tga, data)
    assert hdr[0] == 1 and px == bytes([1, 2, 3, 4, 5, 6, 7, 8]), px.hex()
    # tronque et type palette (1) refuse par la branche main.asm
    hdr, _ = run_tga(tga, tga_header(2, 4, 4, 24) + bytes(10))
    assert hdr[0] == 0, hdr
    hdr, _ = run_tga(tga, tga_header(1, 2, 2, 8) + bytes(64))
    assert hdr[0] == 0, hdr
    print("OK tga synthetiques RLE/gris+flip/32bpp, tronque et type1 refuses")

    # 9. fuzz guard : troncatures + mutations, aucun crash ni lecture
    # hors bornes (pages PROT_NONE apres entree/pixels/work)
    bases = [(sai2, "c"), (grp8, "d")]
    card = os.path.join(REAL, "CARD04.GRP")
    if os.path.exists(card):
        bases.append((open(card, "rb").read(), "d"))
    if os.path.exists(real_sai2):
        # en-tete + liste + chunk thum du fichier reel (25708 o)
        bases.append((open(real_sai2, "rb").read()[:30000], "c"))
    rnd = random.Random(20261225)
    for i in range(120):
        data, mode = bases[i % len(bases)]
        if i % 2 == 0:
            d = data[:rnd.randrange(len(data) + 1)]
        else:
            d = bytearray(data)
            for _ in range(rnd.randrange(1, 40)):
                if d:
                    d[rnd.randrange(len(d))] = rnd.randrange(256)
            d = bytes(d)
        rc = run_guard(d, mode)[0]
        assert rc in (0, 1, 2, 3, 4), (i, mode, rc)
    print("OK fuzz guard 120 sans crash")
    print("TOUS OK")

if __name__ == "__main__":
    main()
