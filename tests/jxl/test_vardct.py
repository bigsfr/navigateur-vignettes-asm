#!/usr/bin/env python3
# Tests chantier JXL VarDCT maison (jxl_vardct.inc).
#
# Perimetre prouve ici : reconstruction coefficients -> BGRA
# (dequantification, CfL, DC/LLF, IDCT adaptatives, Gaborish, EPF,
# XYB -> sRGB, alpha) contre une reference Python independante ecrite
# d'apres les formules de la spec, assemblage win64, refus propres,
# fuzz borne, et MAE du pipeline sur images reelles decodees par
# ffmpeg/libjxl (oracle) puis re-transformees en coefficients par le
# test. Ce n'est PAS une preuve de decodage du codestream JXL :
# l'entropie/le Modular sont les chantiers paralleles (voir
# RAPPORT-JXL-VARDCT.md).
import ctypes, math, os, random, struct, subprocess, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
TMP = tempfile.mkdtemp(prefix="jxl-vardct-")
CORPUS = os.path.join(ROOT, "tests", "jxl", "corpus_vardct")

# ---------------------------------------------------------------- build
def build():
    wrap = os.path.join(TMP, "wrap.asm")
    with open(wrap, "w") as f:
        f.write("BITS 64\ndefault rel\nsection .text\n"
                "global JxlVarDctDecode\nglobal JxlVWorkNeeded\n"
                "global JxlVBlockDims\nglobal JxlVDequantBlock\n"
                "global JxlVXybToBgraPixel\n"
                '%include "jxl_vardct.inc"\n')
    # assemblage win64 (cible reelle du navigateur)
    subprocess.run(["nasm", "-f", "win64", "-i", ROOT, wrap,
                    "-o", os.path.join(TMP, "wrap.obj")], check=True)
    # aucun symbole externe dans l'objet win64 (aucune librairie)
    nm = subprocess.run(["nm", os.path.join(TMP, "wrap.obj")],
                        capture_output=True, text=True)
    undef = [l for l in nm.stdout.splitlines() if " U " in l]
    assert not undef, f"symboles externes win64: {undef}"
    # objet elf64 + shim C (ABI Win64 -> SysV) pour executer ici
    subprocess.run(["nasm", "-f", "elf64", "-i", ROOT, wrap,
                    "-o", os.path.join(TMP, "wrap.o")], check=True)
    shim = os.path.join(TMP, "shim.c")
    with open(shim, "w") as f:
        f.write("""
#define MS __attribute__((ms_abi))
extern MS int JxlVarDctDecode(void*);
extern MS unsigned long JxlVWorkNeeded(unsigned long, unsigned long);
extern MS int JxlVBlockDims(unsigned long, void*);
extern MS int JxlVDequantBlock(void*);
extern MS int JxlVXybToBgraPixel(void*);
int sh_decode(void*p){return JxlVarDctDecode(p);}
unsigned long sh_work(unsigned long w,unsigned long h){return JxlVWorkNeeded(w,h);}
int sh_dims(unsigned long t,void*o){return JxlVBlockDims(t,o);}
int sh_dequant(void*p){return JxlVDequantBlock(p);}
int sh_pixel(void*p){return JxlVXybToBgraPixel(p);}
""")
    so = os.path.join(TMP, "libjxlv.so")
    subprocess.run(["gcc", "-shared", "-fPIC", shim,
                    os.path.join(TMP, "wrap.o"), "-o", so], check=True)
    lib = ctypes.CDLL(so)
    lib.sh_decode.restype = ctypes.c_int
    lib.sh_work.restype = ctypes.c_ulong
    lib.sh_dims.restype = ctypes.c_int
    lib.sh_dequant.restype = ctypes.c_int
    lib.sh_pixel.restype = ctypes.c_int
    return lib

LIB = build()

# ---------------------------------------------------------------- ABI
class Params(ctypes.Structure):
    _fields_ = [("magic", ctypes.c_uint32), ("version", ctypes.c_uint32),
                ("w", ctypes.c_uint32), ("h", ctypes.c_uint32),
                ("out", ctypes.c_void_p), ("outStride", ctypes.c_uint32),
                ("flags", ctypes.c_uint32), ("work", ctypes.c_void_p),
                ("workSize", ctypes.c_uint64), ("blocks", ctypes.c_void_p),
                ("blockCount", ctypes.c_uint32), ("pad0", ctypes.c_uint32),
                ("coeffs", ctypes.c_void_p), ("coeffCount", ctypes.c_uint64),
                ("dc", ctypes.c_void_p), ("cfl", ctypes.c_void_p),
                ("alpha", ctypes.c_void_p), ("sigma", ctypes.c_void_p),
                ("gabW", ctypes.c_void_p), ("epfP", ctypes.c_void_p),
                ("dcCflX", ctypes.c_float), ("dcCflB", ctypes.c_float),
                ("intensity", ctypes.c_float), ("workNeeded", ctypes.c_uint32),
                ("detail", ctypes.c_uint32), ("reserve", ctypes.c_ubyte * 12)]
assert ctypes.sizeof(Params) == 160

class Block(ctypes.Structure):
    _fields_ = [("type", ctypes.c_ubyte), ("sharp", ctypes.c_ubyte),
                ("bx", ctypes.c_ushort), ("by", ctypes.c_ushort),
                ("pad0", ctypes.c_ushort), ("coeffOff", ctypes.c_uint32),
                ("pad1", ctypes.c_uint32), ("weights", ctypes.c_void_p),
                ("scaleX", ctypes.c_float), ("scaleY", ctypes.c_float),
                ("scaleB", ctypes.c_float), ("pad2", ctypes.c_uint32),
                ("pad3", ctypes.c_uint64)]
assert ctypes.sizeof(Block) == 48

TYPES = {  # type -> (W,H,cellX,cellY,subW,subH,subCX,subCY,cpc,kind)
 0:(8,8,1,1,8,8,1,1,64,0), 1:(8,8,1,1,8,8,1,1,64,2),
 2:(8,8,1,1,2,2,4,4,64,1), 3:(8,8,1,1,4,4,2,2,64,1),
 4:(16,16,2,2,16,16,1,1,256,0), 5:(32,32,4,4,32,32,1,1,1024,0),
 6:(8,16,1,2,8,16,1,1,128,0), 7:(16,8,2,1,16,8,1,1,128,0),
 8:(8,32,1,4,8,32,1,1,256,0), 9:(32,8,4,1,32,8,1,1,256,0),
 10:(16,32,2,4,16,32,1,1,512,0), 11:(32,16,4,2,32,16,1,1,512,0),
 12:(8,4,1,1,8,4,1,2,64,1), 13:(4,8,1,1,4,8,2,1,64,1),
 14:(8,8,1,1,8,8,1,1,64,4), 15:(8,8,1,1,8,8,1,1,64,4),
 16:(8,8,1,1,8,8,1,1,64,4), 17:(8,8,1,1,8,8,1,1,64,4),
 18:(64,64,8,8,64,64,1,1,4096,4), 19:(32,64,4,8,32,64,1,1,2048,4),
 20:(64,32,8,4,64,32,1,1,2048,4), 21:(128,128,16,16,128,128,1,1,16384,4),
 22:(64,128,8,16,64,128,1,1,8192,4), 23:(128,64,16,8,128,64,1,1,8192,4),
 24:(256,256,32,32,256,256,1,1,65536,4), 25:(128,256,16,32,128,256,1,1,32768,4),
 26:(256,128,32,16,256,128,1,1,32768,4)}

def f32arr(vals):
    return (ctypes.c_float * len(vals))(*vals) if vals else None

def run_decode(w, h, blocks, coeffs, dc, flags=0, cfl=None, alpha=None,
               alpha_u8=False, sigma=None, gabW=None, epfP=None,
               dcCfl=(0.0, 0.0), intensity=0.0, outStride=None,
               workSize=None, magic=0x4456584A, version=1):
    """blocks: liste de dicts {type,bx,by,coeffOff,weights,scales}."""
    bw, bh = (w + 7) // 8, (h + 7) // 8
    stride = outStride if outStride is not None else w * 4
    out = (ctypes.c_ubyte * max(stride * h, 4))()
    need = LIB.sh_work(w, h)
    wsz = workSize if workSize is not None else need
    work = (ctypes.c_ubyte * max(wsz, 1))()
    blk = (Block * len(blocks))()
    keep = []
    for i, b in enumerate(blocks):
        blk[i].type = b["type"]; blk[i].bx = b["bx"]; blk[i].by = b["by"]
        blk[i].coeffOff = b.get("coeffOff", 0)
        blk[i].scaleX, blk[i].scaleY, blk[i].scaleB = b.get("scales", (1, 1, 1))
        if b.get("weights") is not None:
            wa = f32arr(b["weights"]); keep.append(wa)
            blk[i].weights = ctypes.cast(wa, ctypes.c_void_p)
    coeff_arr = (ctypes.c_int32 * max(len(coeffs), 1))(*coeffs)
    dc_arr = f32arr(dc)
    p = Params()
    p.magic, p.version, p.w, p.h = magic, version, w, h
    p.out = ctypes.cast(out, ctypes.c_void_p)
    p.outStride = stride
    p.flags = flags | (4 if alpha_u8 else 0)
    p.work = ctypes.cast(work, ctypes.c_void_p)
    p.workSize = wsz
    p.blocks = ctypes.cast(blk, ctypes.c_void_p)
    p.blockCount = len(blocks)
    p.coeffs = ctypes.cast(coeff_arr, ctypes.c_void_p)
    p.coeffCount = len(coeffs)
    p.dc = ctypes.cast(dc_arr, ctypes.c_void_p)
    if cfl is not None:
        ca = (ctypes.c_byte * len(cfl))(*cfl); keep.append(ca)
        p.cfl = ctypes.cast(ca, ctypes.c_void_p)
    if alpha is not None:
        if alpha_u8:
            aa = (ctypes.c_ubyte * len(alpha))(*alpha)
        else:
            aa = f32arr(alpha)
        keep.append(aa)
        p.alpha = ctypes.cast(aa, ctypes.c_void_p)
    if sigma is not None:
        sa = f32arr(sigma); keep.append(sa)
        p.sigma = ctypes.cast(sa, ctypes.c_void_p)
    if gabW is not None:
        ga = f32arr(gabW); keep.append(ga)
        p.gabW = ctypes.cast(ga, ctypes.c_void_p)
    if epfP is not None:
        ea = f32arr(epfP); keep.append(ea)
        p.epfP = ctypes.cast(ea, ctypes.c_void_p)
    p.dcCflX, p.dcCflB = dcCfl
    p.intensity = intensity
    rc = LIB.sh_decode(ctypes.byref(p))
    return rc, p.detail, p.workNeeded, bytes(out)

# ---------------------------------------------------------------- reference
BIAS = 0.0037930732552754493
BIAS_CBRT = 0.15595420054924862
MINV = [[11.031566901960783, -9.866943921568629, -0.16462299647058826],
        [-3.254147380392157, 4.418770392156863, -0.16462299647058826],
        [-3.6588512862745097, 2.7129230470588235, 1.9459282392156863]]
MFWD = [[0.30, 0.622, 0.078], [0.23, 0.692, 0.078],
        [0.24342268924547819, 0.20476744424496821, 0.55180986650955360]]

def srgb_byte(c):
    if c <= 0: return 0
    if c >= 1: return 255
    v = 12.92 * c if c <= 0.0031308 else 1.055 * c ** (1 / 2.4) - 0.055
    return max(0, min(255, int(v * 255 + 0.5)))

def xyb_to_bgra(x, y, b, a=1.0, intensity=1.0):
    l = (y + x + BIAS_CBRT) ** 3 - BIAS
    m = (y - x + BIAS_CBRT) ** 3 - BIAS
    s = (b + y - x + BIAS_CBRT) ** 3 - BIAS
    r, g, bb = [sum(MINV[i][j] * v for j, v in enumerate((l, m, s)))
                * intensity for i in range(3)]
    return (srgb_byte(bb), srgb_byte(g), srgb_byte(r),
            max(0, min(255, int(max(0.0, min(1.0, a)) * 255 + 0.5))))

def rgb_to_xyb(r, g, b):
    def lin(c):
        c /= 255.0
        return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4
    R, G, B = lin(r), lin(g), lin(b)
    l, m, s = [sum(MFWD[i][j] * v for j, v in enumerate((R, G, B)))
               for i in range(3)]
    lg = (l + BIAS) ** (1 / 3) - BIAS_CBRT
    mg = (m + BIAS) ** (1 / 3) - BIAS_CBRT
    sg = (s + BIAS) ** (1 / 3) - BIAS_CBRT
    return ((lg - mg) / 2, (lg + mg) / 2, sg - mg)

def cosb(k, n, N):
    return 1.0 if k == 0 else math.cos(math.pi * k * (2 * n + 1) / (2 * N))

def idct_block(coeff, W, H):
    return [[sum(coeff[v][u] * cosb(v, y, H) * cosb(u, x, W)
                 for v in range(H) for u in range(W))
             for x in range(W)] for y in range(H)]

def fdct_block(pix, W, H):
    out = []
    for v in range(H):
        row = []
        for u in range(W):
            s = sum(pix[y][x] * cosb(v, y, H) * cosb(u, x, W)
                    for y in range(H) for x in range(W))
            f = (2 / W) * (2 / H) * (0.5 if u == 0 else 1) * (0.5 if v == 0 else 1)
            row.append(s * f)
        out.append(row)
    return out

def reference(w, h, blocks, coeffs, dc, flags=0, cfl=None, alpha=None,
              alpha_u8=False, sigma=None, gabW=None, epfP=None,
              dcCfl=(0.0, 0.0), intensity=0.0):
    bw, bh = (w + 7) // 8, (h + 7) // 8
    pw, ph = bw * 8, bh * 8
    planes = [[[0.0] * pw for _ in range(ph)] for _ in range(3)]
    tiles_x = (bw + 7) // 8
    for b in blocks:
        W, H, fx_, fy_, sW, sH, sCX, sCY, cpc, kind = TYPES[b["type"]]
        scales = b.get("scales", (1, 1, 1))
        weights = b.get("weights")
        coeff = []
        for c in range(3):
            cc = []
            for i in range(cpc):
                q = coeffs[b.get("coeffOff", 0) + c * cpc + i]
                wt = weights[c * cpc + i] if weights else 1.0
                cc.append(q * wt * scales[c])
            coeff.append(cc)
        if cfl is not None:
            t = (b["by"] // 8) * tiles_x + b["bx"] // 8
            fxx, fbb = cfl[2 * t] / 84.0, 1 + cfl[2 * t + 1] / 84.0
        else:
            fxx, fbb = 0.0, 1.0
        for i in range(cpc):
            if kind == 0:
                v, u = divmod(i, W)
                if v < fy_ and u < fx_:
                    continue
            elif kind == 1:
                if i % (sW * sH) == 0:
                    continue
            coeff[0][i] += fxx * coeff[1][i]
            coeff[2][i] += fbb * coeff[1][i]
        if kind == 0:
            for c in range(3):
                grid = []
                for cy in range(fy_):
                    row = []
                    for cx in range(fx_):
                        idx = (b["by"] + cy) * bw + b["bx"] + cx
                        val = dc[c * bw * bh + idx]
                        if c == 0:
                            val += dcCfl[0] * dc[bw * bh + idx]
                        if c == 2:
                            val += dcCfl[1] * dc[bw * bh + idx]
                        row.append(val)
                    grid.append(row)
                llf = fdct_block(grid, fx_, fy_)
                for v in range(fy_):
                    for u in range(fx_):
                        coeff[c][v * W + u] = llf[v][u]
        for c in range(3):
            if kind == 2:
                for yy in range(8):
                    for xx in range(8):
                        planes[c][b["by"] * 8 + yy][b["bx"] * 8 + xx] = \
                            coeff[c][yy * 8 + xx]
            else:
                for sy in range(sCY):
                    for sx in range(sCX):
                        off = (sy * sCX + sx) * sW * sH
                        sub = [coeff[c][off + v * sW: off + (v + 1) * sW]
                               for v in range(sH)]
                        pix = idct_block(sub, sW, sH)
                        for yy in range(sH):
                            for xx in range(sW):
                                planes[c][b["by"] * 8 + sy * sH + yy] \
                                         [b["bx"] * 8 + sx * sW + xx] = pix[yy][xx]
    def fetch(c, x, y):
        return planes[c][max(0, min(ph - 1, y))][max(0, min(pw - 1, x))]
    if flags & 1:  # Gaborish
        gw = gabW or [0.115169525, 0.061248592] * 3
        new = [[[0.0] * pw for _ in range(ph)] for _ in range(3)]
        for c in range(3):
            w1, w2 = gw[2 * c], gw[2 * c + 1]
            div = 1 + 4 * (w1 + w2)
            w0, w1n, w2n = 1 / div, w1 / div, w2 / div
            for y in range(ph):
                for x in range(pw):
                    orth = sum(fetch(c, x + dx, y + dy)
                               for dx, dy in ((-1,0),(1,0),(0,-1),(0,1)))
                    diag = sum(fetch(c, x + dx, y + dy)
                               for dx, dy in ((-1,-1),(1,-1),(-1,1),(1,1)))
                    new[c][y][x] = fetch(c, x, y) * w0 + orth * w1n + diag * w2n
        planes = new
    iters = (flags >> 8) & 3
    if flags & 2 and iters:
        ep = epfP or [40.0, 5.0, 3.5, 0.45, 0.6, 0.9, 6.5, 2 / 3]
        passes = ([0] if iters == 3 else []) + ([1] if iters >= 2 else []) + [2]
        for ps in passes:
            new = [[[0.0] * pw for _ in range(ph)] for _ in range(3)]
            neigh = ([(-1,0),(1,0),(0,-1),(0,1),(-2,0),(2,0),(0,-2),(0,2),
                      (-1,-1),(1,-1),(-1,1),(1,1)] if ps == 0
                     else [(-1,0),(1,0),(0,-1),(0,1)])
            pscale = ep[5] if ps == 0 else (ep[6] if ps == 2 else 1.0)
            zf = ep[4] if ps == 2 else ep[3]
            for y in range(ph):
                for x in range(pw):
                    sig = sigma[(y // 8) * bw + x // 8]
                    if sig < 0.3:
                        for c in range(3):
                            new[c][y][x] = planes[c][y][x]
                        continue
                    inv = -1.1715728752538099 * pscale / sig
                    sadmul = ep[7] if x % 8 in (0, 7) or y % 8 in (0, 7) else 1.0
                    acc = [planes[c][y][x] for c in range(3)]
                    wsum = 1.0
                    for dx, dy in neigh:
                        nx, ny = x + dx, y + dy
                        if ps == 2:
                            sad = sum(ep[c] * abs(fetch(c, nx, ny) - fetch(c, x, y))
                                      for c in range(3))
                        else:
                            sad = 0.0
                            for px, py in ((0,0),(-1,0),(1,0),(0,-1),(0,1)):
                                sad += sum(ep[c] * abs(fetch(c, nx + px, ny + py)
                                                       - fetch(c, x + px, y + py))
                                           for c in range(3))
                        v = 1 + sad * sadmul * inv
                        if v <= zf:
                            continue
                        wt = v * v
                        wsum += wt
                        for c in range(3):
                            acc[c] += wt * fetch(c, nx, ny)
                    for c in range(3):
                        new[c][y][x] = acc[c] / wsum
            planes = new
    out = bytearray()
    inten = intensity if intensity > 0 else 1.0
    for y in range(h):
        for x in range(w):
            a = 1.0
            if alpha is not None:
                a = alpha[y * w + x] / 255.0 if alpha_u8 else alpha[y * w + x]
            out += bytes(xyb_to_bgra(planes[0][y][x], planes[1][y][x],
                                     planes[2][y][x], a, inten))
    return bytes(out)

def mae_max(a, b):
    d = [abs(x - y) for x, y in zip(a, b)]
    return sum(d) / len(d), max(d)

def check(name, got, ref, mae_lim=1.0, max_lim=3):
    mae, mx = mae_max(got, ref)
    print(f"  {name}: MAE={mae:.4f} max={mx}")
    assert mae <= mae_lim and mx <= max_lim, (name, mae, mx)
    return mae, mx

# ---------------------------------------------------------------- tests
def test_dims_work():
    print("dims/work/dequant/pixel")
    for t in range(27):
        out = (ctypes.c_uint32 * 10)()
        rc = LIB.sh_dims(t, out)
        assert tuple(out) == TYPES[t], (t, tuple(out))
        assert rc == (4 if TYPES[t][9] == 4 else 1)
    out = (ctypes.c_uint32 * 10)()
    assert LIB.sh_dims(27, out) == 0
    assert LIB.sh_work(0, 8) == 0 and LIB.sh_work(8, 0) == 0
    assert LIB.sh_work(16385, 8) == 0
    assert LIB.sh_work(320, 200) > 0
    # dequant
    class DQ(ctypes.Structure):
        _fields_ = [("q", ctypes.c_void_p), ("w", ctypes.c_void_p),
                    ("out", ctypes.c_void_p), ("count", ctypes.c_uint32),
                    ("scale", ctypes.c_float)]
    q = (ctypes.c_int32 * 4)(10, -20, 0, 33)
    wts = f32arr([0.5, 0.25, 9.0, 0.1])
    o = (ctypes.c_float * 4)()
    dq = DQ(ctypes.cast(q, ctypes.c_void_p), ctypes.cast(wts, ctypes.c_void_p),
            ctypes.cast(o, ctypes.c_void_p), 4, 2.0)
    assert LIB.sh_dequant(ctypes.byref(dq)) == 1
    assert list(o) == [10.0, -10.0, 0.0, 6.600000381469727] or \
        all(abs(a - b) < 1e-6 for a, b in zip(o, [10, -10, 0, 6.6]))
    dq.scale = float("nan")
    assert LIB.sh_dequant(ctypes.byref(dq)) == 0
    # pixel XYB : aller-retour sRGB -> XYB (python) -> BGRA (asm)
    class PX(ctypes.Structure):
        _fields_ = [("x", ctypes.c_float), ("y", ctypes.c_float),
                    ("b", ctypes.c_float), ("a", ctypes.c_float),
                    ("out", ctypes.c_uint32), ("inten", ctypes.c_float)]
    worst = 0
    for r in range(0, 256, 17):
        for g in range(0, 256, 29):
            for b in range(0, 256, 41):
                x, y, bb = rgb_to_xyb(r, g, b)
                px = PX(x, y, bb, 1.0, 0, 0.0)
                assert LIB.sh_pixel(ctypes.byref(px)) == 1
                got = struct.pack("<I", px.out)
                ref = bytes(xyb_to_bgra(x, y, bb))
                worst = max(worst, max(abs(a - c) for a, c in zip(got, ref)))
                assert abs(got[2] - r) <= 1 and abs(got[1] - g) <= 1 \
                    and abs(got[0] - b) <= 1, (r, g, b, list(got))
    print(f"  pixel XYB aller-retour: ecart max vs reference {worst}")

def rand_block_case(rng, w, h, btype, flags=0, cfl=None, sigma=None,
                    gabW=None, epfP=None, alpha=None, alpha_u8=False,
                    dcCfl=(0.0, 0.0)):
    bw, bh = (w + 7) // 8, (h + 7) // 8
    W, H, fx_, fy_, sW, sH, sCX, sCY, cpc, kind = TYPES[btype]
    blocks, coeffs = [], []
    for by in range(0, bh, fy_):
        for bx in range(0, bw, fx_):
            off = len(coeffs)
            weights = [rng.uniform(0.002, 0.02) for _ in range(3 * cpc)]
            for c in range(3):
                for i in range(cpc):
                    coeffs.append(rng.randint(-60, 60))
            blocks.append({"type": btype, "bx": bx, "by": by,
                           "coeffOff": off, "weights": weights,
                           "scales": (rng.uniform(0.5, 1.5),
                                      rng.uniform(0.5, 1.5),
                                      rng.uniform(0.5, 1.5))})
    dc = []
    for c, base in enumerate((0.0, 0.45, 0.0)):
        dc += [base + rng.uniform(-0.15, 0.15) for _ in range(bw * bh)]
    kw = dict(flags=flags, cfl=cfl, sigma=sigma, gabW=gabW, epfP=epfP,
              alpha=alpha, alpha_u8=alpha_u8, dcCfl=dcCfl)
    rc, detail, need, got = run_decode(w, h, blocks, coeffs, dc, **kw)
    assert rc == 1, (btype, rc, detail)
    ref = reference(w, h, blocks, coeffs, dc, **kw)
    return got, ref

def test_transforms():
    print("transformees adaptatives vs reference")
    rng = random.Random(42)
    cases = [(0, 24, 16), (1, 16, 16), (2, 16, 8), (3, 16, 16),
             (4, 32, 32), (5, 32, 32), (6, 16, 32), (7, 32, 16),
             (8, 8, 32), (9, 32, 8), (10, 32, 32), (11, 32, 32),
             (12, 16, 16), (13, 16, 16)]
    for btype, w, h in cases:
        got, ref = rand_block_case(rng, w, h, btype)
        check(f"type {btype} {w}x{h}", got, ref)
    # CfL tuiles + CfL DC
    cfl = [10, -20, -30, 40, 0, 0, 84, -84]
    got, ref = rand_block_case(rng, 128, 64, 0, cfl=cfl, dcCfl=(0.1, 0.8))
    check("DCT8 CfL tuiles+DC 128x64", got, ref)
    # taille non multiple de 8
    got, ref = rand_block_case(rng, 37, 21, 0)
    check("DCT8 37x21", got, ref)

def test_filters_alpha():
    print("Gaborish / EPF / alpha vs reference")
    rng = random.Random(7)
    got, ref = rand_block_case(rng, 32, 24, 0, flags=1)
    check("Gaborish defaut", got, ref)
    got, ref = rand_block_case(rng, 32, 32, 4, flags=1,
                               gabW=[0.2, -0.05, 0.0, 0.1, 0.3, 0.02])
    check("Gaborish custom DCT16", got, ref)
    bw, bh = 4, 3
    sigma = [rng.choice([0.0, 0.2, 0.5, 1.0, 3.0]) for _ in range(bw * bh)]
    for iters in (1, 2, 3):
        got, ref = rand_block_case(rng, 32, 24, 0,
                                   flags=2 | (iters << 8), sigma=sigma)
        check(f"EPF iters={iters}", got, ref)
    got, ref = rand_block_case(rng, 32, 24, 0, flags=1 | 2 | (3 << 8),
                               sigma=sigma,
                               epfP=[20.0, 4.0, 2.0, 0.3, 0.5, 1.2, 4.0, 0.5])
    check("Gaborish+EPF custom", got, ref)
    alpha = [i / (32 * 24 - 1) for i in range(32 * 24)]
    got, ref = rand_block_case(rng, 32, 24, 0, alpha=alpha)
    check("alpha f32", got, ref)
    alphau = [i % 256 for i in range(32 * 24)]
    got, ref = rand_block_case(rng, 32, 24, 0, alpha=alphau, alpha_u8=True)
    check("alpha u8", got, ref)

def test_refusals():
    print("refus propres")
    rng = random.Random(3)
    base_blocks = [{"type": 0, "bx": 0, "by": 0, "coeffOff": 0}]
    coeffs = [0] * 192
    dc = [0.0, 0.45, 0.0]
    rc, *_ = run_decode(8, 8, base_blocks, coeffs, dc)
    assert rc == 1
    # AFV / DCT64 -> 4
    for t in (14, 15, 16, 17, 18, 21, 24):
        rc, detail, *_ = run_decode(8, 8, [dict(base_blocks[0], type=t)],
                                    [0] * (3 * TYPES[t][8]), dc)
        assert rc == 4 and detail == 100 + t, (t, rc, detail)
    # magic/version, stride, work
    assert run_decode(8, 8, base_blocks, coeffs, dc, magic=0)[0] == 0
    assert run_decode(8, 8, base_blocks, coeffs, dc, version=2)[0] == 0
    assert run_decode(8, 8, base_blocks, coeffs, dc, outStride=16)[0] == 2
    rc, detail, need, _ = run_decode(8, 8, base_blocks, coeffs, dc, workSize=16)
    assert rc == 3 and need > 16
    # recouvrement / non couvert / desalignement / hors grille
    two = [dict(base_blocks[0]), dict(base_blocks[0])]
    assert run_decode(8, 8, two, coeffs * 2, dc)[0] == 0
    assert run_decode(16, 8, base_blocks, coeffs, dc * 2)[0] == 0
    mis = [{"type": 4, "bx": 1, "by": 0, "coeffOff": 0}]
    assert run_decode(32, 16, mis, [0] * 768, [0.0] * 24)[0] == 0
    out = [{"type": 4, "bx": 2, "by": 0, "coeffOff": 0}]
    assert run_decode(24, 16, out, [0] * 768, [0.0] * 18)[0] == 0
    # coeff hors bornes / q enorme / poids NaN / echelle 0 / dc NaN / sigma<0
    assert run_decode(8, 8, [dict(base_blocks[0], coeffOff=10)],
                      coeffs, dc)[0] == 0
    bad = list(coeffs); bad[5] = 1 << 30
    assert run_decode(8, 8, base_blocks, bad, dc)[0] == 0
    wnan = [float("nan")] * 192
    assert run_decode(8, 8, [dict(base_blocks[0], weights=wnan)],
                      coeffs, dc)[0] == 0
    assert run_decode(8, 8, [dict(base_blocks[0], scales=(0, 1, 1))],
                      coeffs, dc)[0] == 0
    assert run_decode(8, 8, base_blocks, coeffs,
                      [float("inf"), 0.45, 0.0])[0] == 0
    assert run_decode(8, 8, base_blocks, coeffs, dc,
                      flags=2 | (2 << 8), sigma=[-1.0])[0] == 0
    assert run_decode(8, 8, base_blocks, coeffs, dc,
                      flags=2 | (2 << 8), sigma=None)[0] == 0
    print("  tous les refus attendus")

def pipeline_from_image(im, step_y=0.004, filters=False):
    """Image PIL RGBA -> coefficients DCT8 quantifies (encodeur de test)
    -> ASM. Retourne BGRA bytes. Prouve le pipeline sur pixels reels,
    pas le parsing du codestream."""
    w, h = im.size
    bw, bh = (w + 7) // 8, (h + 7) // 8
    pw, ph = bw * 8, bh * 8
    px = im.convert("RGBA").load()
    planes = [[[0.0] * pw for _ in range(ph)] for _ in range(3)]
    alpha = [0.0] * (w * h)
    for y in range(ph):
        for x in range(pw):
            r, g, b, a = px[min(x, w - 1), min(y, h - 1)]
            xyb = rgb_to_xyb(r, g, b)
            for c in range(3):
                planes[c][y][x] = xyb[c]
            if x < w and y < h:
                alpha[y * w + x] = a / 255.0
    fxx, fbb = 10 / 84.0, 1 - 20 / 84.0
    cfl = []
    for _ in range(((bw + 7) // 8) * ((bh + 7) // 8)):
        cfl += [10, -20]
    blocks, coeffs = [], []
    dc = [[0.0] * (bw * bh) for _ in range(3)]
    # X tres sensible (matrice inverse ~11) : pas fin, comme xqm_scale
    steps = [step_y * 0.08, step_y, step_y * 0.3]
    for by in range(bh):
        for bx in range(bw):
            fcoeff = []
            for c in range(3):
                pix = [[planes[c][by * 8 + yy][bx * 8 + xx]
                        for xx in range(8)] for yy in range(8)]
                fcoeff.append(fdct_block(pix, 8, 8))
            # DC : moyenne, CfL DC soustrait cote encodeur de test
            dcy = fcoeff[1][0][0]
            dc[1][by * bw + bx] = dcy
            dc[0][by * bw + bx] = fcoeff[0][0][0] - 0.0 * dcy
            dc[2][by * bw + bx] = fcoeff[2][0][0] - 0.8 * dcy
            off = len(coeffs)
            weights = []
            for c in range(3):
                for v in range(8):
                    for u in range(8):
                        step = steps[c] * (1 + (u + v) / 10.0)
                        weights.append(step)
                        val = fcoeff[c][v][u]
                        if c == 0 and (v or u):
                            val -= fxx * fcoeff[1][v][u]
                        if c == 2 and (v or u):
                            val -= fbb * fcoeff[1][v][u]
                        coeffs.append(int(round(val / step)))
            blocks.append({"type": 0, "bx": bx, "by": by, "coeffOff": off,
                           "weights": weights})
    dc_flat = dc[0] + dc[1] + dc[2]
    flags = 0
    sigma = None
    if filters:
        flags = 1 | 2 | (2 << 8)
        sigma = [0.6] * (bw * bh)  # encodeur de test sans pre-compensation Gaborish
    rc, detail, need, got = run_decode(w, h, blocks, coeffs, dc_flat,
                                       flags=flags, cfl=cfl, alpha=alpha,
                                       sigma=sigma, dcCfl=(0.0, 0.8))
    assert rc == 1, (rc, detail)
    ref = bytearray()
    for y in range(h):
        for x in range(w):
            r, g, b, a = px[x, y]
            ref += bytes((b, g, r, a))
    return got, bytes(ref)

def test_corpus():
    print("corpus ffmpeg distance 1 -> pipeline ASM (MAE vs reference ffmpeg)")
    try:
        from PIL import Image
    except ImportError:
        print("  PIL absent, corpus saute")
        return
    names = sorted(f[:-8] for f in os.listdir(CORPUS) if f.endswith(".ref.png"))
    assert names, "corpus vide"
    for name in names:
        im = Image.open(os.path.join(CORPUS, name + ".ref.png"))
        got, ref = pipeline_from_image(im)
        check(f"{name} {im.size} sans filtres", got, ref, mae_lim=6.0, max_lim=64)
        got, ref = pipeline_from_image(im, filters=True)
        # Gaborish sans pre-compensation encodeur floute les aretes franches
        check(f"{name} {im.size} Gaborish+EPF", got, ref, mae_lim=12.0, max_lim=128)
    sample = os.path.expanduser("~/workspace/user/files/sample.jxl")
    if os.path.exists(sample):
        refpng = os.path.join(TMP, "sample_ref.png")
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", sample, refpng],
                       check=True)
        im = Image.open(refpng)
        print(f"  sample.jxl: {os.path.getsize(sample)} o, decode ffmpeg "
              f"{im.size} {im.mode}")
        got, ref = pipeline_from_image(im)
        check("sample 320x200 pipeline", got, ref, mae_lim=6.0, max_lim=64)
    else:
        print("  sample.jxl absent, saute")

def test_fuzz():
    print("fuzz borne (sous-processus, mutations parametres/blocs/coeffs)")
    code = r'''
import ctypes, random, struct, sys
sys.path.insert(0, %r)
import importlib.util
spec = importlib.util.spec_from_file_location("tv", %r)
# ne pas re-executer les tests : on reutilise seulement l'ABI via exec partiel
src = open(%r).read().split("# ---------------------------------------------------------------- tests")[0]
g = {"__name__": "fuzzmod", "__file__": %r}
exec(src, g)
run_decode = g["run_decode"]
rng = random.Random(1234)
for trial in range(300):
    w = rng.choice([8, 16, 24, 37])
    h = rng.choice([8, 16, 21])
    bw, bh = (w + 7) // 8, (h + 7) // 8
    blocks = []
    coeffs = [rng.randint(-10**6, 10**6) for _ in range(4096)]
    for by in range(bh):
        for bx in range(bw):
            blocks.append({"type": rng.choice([0,1,2,3,12,13,14,18,99]),
                           "bx": bx, "by": by,
                           "coeffOff": rng.randint(0, 3000),
                           "scales": (rng.choice([1.0, 0.0, -1.0, 1e30,
                                                  float("nan")]), 1.0, 1.0)})
    dc = [rng.choice([0.0, 0.45, float("nan"), 1e30]) for _ in range(3*bw*bh)]
    flags = rng.choice([0, 1, 2 | (3 << 8), 1 | 2 | (2 << 8)])
    sigma = [rng.choice([0.0, 1.0, -2.0, float("inf")])] * (bw*bh)
    rc, detail, need, out = run_decode(w, h, blocks, coeffs, dc,
                                       flags=flags, sigma=sigma)
    assert rc in (0, 1, 2, 3, 4), rc
print("fuzz ok 300")
''' % (os.path.dirname(os.path.abspath(__file__)),
       os.path.abspath(__file__), os.path.abspath(__file__),
       os.path.abspath(__file__))
    r = subprocess.run([sys.executable, "-c", code],
                       capture_output=True, text=True, timeout=300)
    print(" ", r.stdout.strip())
    assert r.returncode == 0, r.stderr[-3000:]

def main():
    test_dims_work()
    test_transforms()
    test_filters_alpha()
    test_refusals()
    test_corpus()
    test_fuzz()
    print("TOUS LES TESTS VARDCT OK")

if __name__ == "__main__":
    main()
