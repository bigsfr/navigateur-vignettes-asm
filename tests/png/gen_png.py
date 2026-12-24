#!/usr/bin/env python3
"""Corpus PNG v27 : variants larges pour traquer le raison=3 des captures
Windows (fichiers de Jerome non disponibles). Genere corpus/*.png +
manifest.json. Pillow/zlib cote test uniquement, rien dans le binaire.
"""
import json, os, random, struct, zlib

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "corpus")
os.makedirs(OUT, exist_ok=True)
rng = random.Random(20261224)
manifest = []

def chunk(typ, data):
    c = struct.pack(">I", len(data)) + typ + data
    return c + struct.pack(">I", zlib.crc32(typ + data) & 0xFFFFFFFF)

def paeth(a, b, c):
    p = a + b - c
    pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
    return a if (pa <= pb and pa <= pc) else (b if pb <= pc else c)

def filter_row(ftype, row, prev, bpp):
    out = bytearray(len(row))
    for i, x in enumerate(row):
        a = row[i - bpp] if i >= bpp else 0
        b = prev[i] if prev else 0
        c = prev[i - bpp] if (prev and i >= bpp) else 0
        pred = [0, a, b, (a + b) // 2, paeth(a, b, c)][ftype]
        out[i] = (x - pred) & 0xFF
    return bytes([ftype]) + bytes(out)

def pack_samples(samples, depth):
    if depth == 8:
        return bytes(samples)
    if depth == 16:
        return b"".join(struct.pack(">H", s) for s in samples)
    out = bytearray()
    acc = nbits = 0
    for s in samples:
        acc = (acc << depth) | s
        nbits += depth
        if nbits == 8:
            out.append(acc); acc = nbits = 0
    if nbits:
        out.append(acc << (8 - nbits))
    return bytes(out)

ADAM7 = [(0,0,8,8),(4,0,8,8),(0,4,4,8),(2,0,4,4),(0,2,2,4),(1,0,2,2),(0,1,1,2)]

def raw_rows_np(w, h, channels, interlace, filt, seed):
    """Chemin rapide numpy (depth 8) pour les grandes captures."""
    import numpy as np
    r = np.random.default_rng(seed)
    xs = (np.arange(w) * 255 // max(1, w - 1)).astype(np.int16)
    ys = (np.arange(h) * 128 // max(1, h - 1)).astype(np.int16)
    img = np.empty((h, w, channels), dtype=np.uint8)
    for ch in range(channels):
        base = (xs[None, :] + ys[:, None] + ch * 53) & 0xFF
        noise = r.integers(-24, 25, size=(h, w), dtype=np.int16)
        img[:, :, ch] = (base + noise) & 0xFF
    def encode(rows):
        # rows: (n, m, channels) uint8 -> scanlines filtrees
        n = rows.shape[0]
        flat = rows.reshape(n, -1).astype(np.int16)
        out = bytearray()
        prev = np.zeros(flat.shape[1], dtype=np.int16)
        bpp = channels
        for i in range(n):
            row = flat[i]
            f = filt(i) if callable(filt) else filt
            a = np.zeros_like(row); a[bpp:] = row[:-bpp]
            c = np.zeros_like(row); c[bpp:] = prev[:-bpp]
            if f == 0:
                pred = 0
            elif f == 1:
                pred = a
            elif f == 2:
                pred = prev
            elif f == 3:
                pred = (a + prev) // 2
            else:
                pp = a + prev - c
                pa, pb, pc = np.abs(pp - a), np.abs(pp - prev), np.abs(pp - c)
                pred = np.where((pa <= pb) & (pa <= pc), a,
                                np.where(pb <= pc, prev, c))
            out.append(f)
            out += ((row - pred) & 0xFF).astype(np.uint8).tobytes()
            prev = row
        return bytes(out)
    if not interlace:
        return encode(img)
    out = bytearray()
    for x0, y0, dx, dy in ADAM7:
        sub = img[y0::dy, x0::dx]
        if sub.shape[0] and sub.shape[1]:
            out += encode(sub)
    return bytes(out)

def raw_rows(w, h, channels, depth, interlace, filt, seed):
    """rows of samples -> filtered raw scanlines (Adam7 si interlace)."""
    if depth == 8 and w * h > 60000:
        return raw_rows_np(w, h, channels, interlace, filt, seed)
    r = random.Random(seed)
    maxv = (1 << depth) - 1
    # image: gradient + bruit deterministe (photo-ish, compressible par endroits)
    img = []
    for y in range(h):
        row = []
        for x in range(w):
            for ch in range(channels):
                base = (x * 255 // max(1, w - 1) + y * 128 // max(1, h - 1) + ch * 53) & 0xFF
                v = (base + r.randint(-24, 24)) & 0xFF
                row.append(v * maxv // 255)
        img.append(row)
    bpp = max(1, channels * depth // 8)
    def emit(pixels_rows):
        out = bytearray(); prev = None
        for i, prow in enumerate(pixels_rows):
            packed = pack_samples(prow, depth)
            f = filt(i) if callable(filt) else filt
            out += filter_row(f, packed, prev, bpp)
            prev = packed
        return bytes(out)
    if not interlace:
        return emit(img)
    out = bytearray()
    for x0, y0, dx, dy in ADAM7:
        rows = []
        for y in range(y0, h, dy):
            row = []
            for x in range(x0, w, dx):
                row += img[y][x * channels:(x + 1) * channels]
            if row:
                rows.append(row)
        if rows:
            out += emit(rows)
    return bytes(out)

def make(name, w, h, depth, ctype, interlace=0, filt=0, level=6, strategy=0,
         plte=None, trns=None, extra_before=(), extra_after_idat=(),
         idat_split=None, empty_idat=False, empty_idat_first=False,
         between_idat=None, flush_every=0, wbits=15, seed=1, note="",
         apng=False, raw=None):
    channels = {0:1, 2:3, 3:1, 4:2, 6:4}[ctype]
    if raw is None:
        raw = raw_rows(w, h, channels, depth, interlace, filt, seed)
    if flush_every:
        comp = zlib.compressobj(level, zlib.DEFLATED, 15, 8, strategy)
        parts_z = []
        for i in range(0, len(raw), flush_every):
            parts_z.append(comp.compress(raw[i:i+flush_every]))
            parts_z.append(comp.flush(zlib.Z_SYNC_FLUSH))
        parts_z.append(comp.flush())
        zdata = b"".join(parts_z)
    elif wbits == 15:
        comp = zlib.compressobj(level, zlib.DEFLATED, 15, 8, strategy)
        zdata = comp.compress(raw) + comp.flush()
    else:  # en-tete zlib manuel, fenetre reduite (CINFO<7)
        comp = zlib.compressobj(level, zlib.DEFLATED, -wbits, 8, strategy)
        body = comp.compress(raw) + comp.flush()
        cmf = ((wbits - 8) << 4) | 8
        flg = 0
        while (cmf * 256 + flg) % 31:
            flg += 1
        zdata = bytes([cmf, flg]) + body + struct.pack(">I", zlib.adler32(raw) & 0xFFFFFFFF)
    parts = [b"\x89PNG\r\n\x1a\n",
             chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, depth, ctype, 0, 0, interlace))]
    for typ, data in extra_before:
        parts.append(chunk(typ, data))
    if plte:
        parts.append(chunk(b"PLTE", plte))
    if trns is not None:
        parts.append(chunk(b"tRNS", trns))
    if apng:
        parts.append(chunk(b"acTL", struct.pack(">II", 2, 0)))
        parts.append(chunk(b"fcTL", struct.pack(">IIIIIHHBB", 0, w, h, 0, 0, 1, 30, 0, 0)))
    if empty_idat_first:
        parts.append(chunk(b"IDAT", b""))
        parts.append(chunk(b"IDAT", b""))
    if idat_split:
        pos = 0
        while pos < len(zdata):
            n = idat_split(pos) if callable(idat_split) else idat_split
            parts.append(chunk(b"IDAT", zdata[pos:pos + n]))
            if empty_idat:
                parts.append(chunk(b"IDAT", b""))
            if between_idat:
                parts.append(chunk(between_idat[0], between_idat[1]))
            pos += n
    else:
        parts.append(chunk(b"IDAT", zdata))
        if empty_idat:
            parts.append(chunk(b"IDAT", b""))
    if apng:
        parts.append(chunk(b"fcTL", struct.pack(">IIIIIHHBB", 1, w, h, 0, 0, 1, 30, 0, 0)))
        parts.append(chunk(b"fdAT", struct.pack(">I", 2) + zdata))
    for typ, data in extra_after_idat:
        parts.append(chunk(typ, data))
    parts.append(chunk(b"IEND", b""))
    data = b"".join(parts)
    with open(os.path.join(OUT, name), "wb") as f:
        f.write(data)
    manifest.append({"file": name, "w": w, "h": h, "depth": depth, "ctype": ctype,
                     "interlace": interlace, "size": len(data), "note": note})

PAL256 = bytes(v for i in range(256) for v in (i, (i * 3) & 0xFF, 255 - i))
PAL16 = PAL256[:48]; PAL4 = PAL256[:12]; PAL2 = PAL256[:6]
TRNS_PAL = bytes([0, 64, 128, 255] + [255] * 252)
ICCP = b"ICC profile\x00\x00" + zlib.compress(b"\x00" * 512 + b"mntrRGB XYZ " + bytes(range(256)) * 4)
ANC = [(b"gAMA", struct.pack(">I", 45455)), (b"cHRM", struct.pack(">8I", *([31270,32900,64000,33000,30000,6000,15000,6000]))),
       (b"sRGB", b"\x00"), (b"iCCP", ICCP), (b"pHYs", struct.pack(">IIB", 3780, 3780, 1)),
       (b"tEXt", b"Software\x00capture-test"), (b"zTXt", b"Comment\x00\x00" + zlib.compress(b"x" * 400)),
       (b"iTXt", b"XML:com.adobe.xmp\x00\x00\x00\x00\x00<x:xmpmeta/>"),
       (b"tIME", struct.pack(">HBBBBB", 2026, 11, 26, 13, 4, 38)),
       (b"bKGD", struct.pack(">HHH", 255, 255, 255)), (b"sBIT", bytes([8, 8, 8, 8]))]

# --- types/profondeurs de base, tailles impaires
for depth in (1, 2, 4, 8, 16):
    make(f"gray{depth}.png", 37, 23, depth, 0, filt=lambda i: i % 5, seed=depth)
    make(f"gray{depth}_inter.png", 37, 23, depth, 0, interlace=1, filt=4, seed=depth + 50)
for depth, pal in ((1, PAL2), (2, PAL4), (4, PAL16), (8, PAL256)):
    make(f"pal{depth}.png", 53, 31, depth, 3, plte=pal, filt=lambda i: (i * 2) % 5, seed=depth + 9)
    make(f"pal{depth}_inter.png", 53, 31, depth, 3, interlace=1, plte=pal, filt=1, seed=depth + 60)
make("pal8_trns.png", 64, 48, 8, 3, plte=PAL256, trns=TRNS_PAL, filt=4, seed=3)
make("pal4_trns_inter.png", 41, 29, 4, 3, interlace=1, plte=PAL16, trns=bytes([0, 128, 255]), seed=4)
for depth in (8, 16):
    make(f"rgb{depth}.png", 61, 43, depth, 2, filt=lambda i: i % 5, seed=depth)
    make(f"rgb{depth}_inter.png", 61, 43, depth, 2, interlace=1, filt=4, seed=depth + 70)
    make(f"rgba{depth}.png", 61, 43, depth, 6, filt=lambda i: (i + 1) % 5, seed=depth + 2)
    make(f"rgba{depth}_inter.png", 61, 43, depth, 6, interlace=1, filt=2, seed=depth + 80)
    make(f"graya{depth}.png", 47, 35, depth, 4, filt=3, seed=depth + 5)
    make(f"graya{depth}_inter.png", 47, 35, depth, 4, interlace=1, filt=4, seed=depth + 90)
make("gray8_trns.png", 40, 30, 8, 0, trns=struct.pack(">H", 128), filt=2, seed=11)
make("gray16_trns.png", 40, 30, 16, 0, trns=struct.pack(">H", 32768), filt=2, seed=12)
make("rgb8_trns.png", 40, 30, 8, 2, trns=struct.pack(">HHH", 10, 20, 30), filt=2, seed=13)
make("rgb16_trns.png", 40, 30, 16, 2, trns=struct.pack(">HHH", 1000, 2000, 3000), filt=2, seed=14)
# --- filtres individuels + ancillary + APNG
for f in range(5):
    make(f"rgba8_filter{f}.png", 128, 96, 8, 6, filt=f, seed=20 + f)
make("rgba8_ancillary.png", 128, 96, 8, 6, filt=4, extra_before=ANC,
     extra_after_idat=[(b"tEXt", b"Fin\x00apres IDAT")], seed=30)
make("rgb8_ancillary.png", 128, 96, 8, 2, filt=4, extra_before=ANC, seed=31)
make("apng_rgba8.png", 64, 48, 8, 6, filt=4, apng=True, seed=32)
make("apng_pal8.png", 64, 48, 8, 3, plte=PAL256, trns=TRNS_PAL, apng=True, seed=33)
# --- zlib : niveaux, strategies, fenetres, blocs stockes
make("rgba8_stored.png", 200, 150, 8, 6, filt=0, level=0, seed=40)
make("rgba8_fixed.png", 200, 150, 8, 6, filt=4, level=6, strategy=zlib.Z_FIXED, seed=41)
make("rgba8_rle.png", 200, 150, 8, 6, filt=1, level=6, strategy=zlib.Z_RLE, seed=42)
make("rgba8_filtered_strat.png", 200, 150, 8, 6, filt=4, level=9, strategy=zlib.Z_FILTERED, seed=43)
make("rgba8_level1.png", 320, 240, 8, 6, filt=4, level=1, seed=44)
make("rgba8_level9.png", 320, 240, 8, 6, filt=4, level=9, seed=45)
for wb in (9, 10, 12):
    make(f"rgba8_wbits{wb}.png", 320, 240, 8, 6, filt=4, level=6, wbits=wb, seed=46 + wb)
# --- IDAT multiples / vides / minuscules
make("rgba8_idat1.png", 64, 48, 8, 6, filt=4, idat_split=1, seed=50)
make("rgba8_idat7_empty.png", 64, 48, 8, 6, filt=4, idat_split=7, empty_idat=True, seed=51)
make("rgba8_idat65536.png", 640, 480, 8, 6, filt=4, idat_split=65536, seed=52)
make("rgba8_idat_odd.png", 640, 480, 8, 6, filt=4,
     idat_split=lambda p: 1 + (p * 7919) % 5000, seed=53)
make("rgba8_idat_empty_first.png", 64, 48, 8, 6, filt=4, empty_idat_first=True, seed=54)
make("rgba8_idat_empty_last.png", 64, 48, 8, 6, filt=4, empty_idat=True, seed=55)
make("rgba8_text_between_idat.png", 128, 96, 8, 6, filt=4, idat_split=100,
     between_idat=(b"tEXt", b"Milieu\x00entre IDAT"), seed=56)
make("capture_rgba_flush_row.png", 640, 480, 8, 6, filt=4, flush_every=640*4+1, seed=57,
     note="Z_SYNC_FLUSH par ligne")
make("capture_rgba_flush_64k.png", 640, 480, 8, 6, filt=4, flush_every=65536,
     idat_split=8192, seed=58, note="sync flush + IDAT 8K")
make("capture_rgb_flush_1k.png", 640, 480, 8, 2, filt=4, flush_every=1024, seed=59)
# --- captures ecran plausibles (Windows Snipping Tool : RGB/RGBA 8 bits,
#     grandes dimensions, ancillary iCCP/pHYs possibles)
for (w, h) in ((1920, 1080), (2560, 1440), (3840, 2160), (3440, 1440), (1366, 768), (1080, 1920)):
    make(f"capture_rgb_{w}x{h}.png", w, h, 8, 2, filt=4, level=6, seed=w, note="capture plausible")
    make(f"capture_rgba_{w}x{h}.png", w, h, 8, 6, filt=4, level=6, seed=w + 1, note="capture plausible")
make("capture_rgba_iccp_2560x1440.png", 2560, 1440, 8, 6, filt=4, level=6,
     extra_before=ANC, idat_split=65536, seed=99, note="capture + ancillary + IDAT 64K")
make("capture_rgb_inter_1920x1080.png", 1920, 1080, 8, 2, interlace=1, filt=4, seed=100)
# --- bords : 1x1, 1xN, Nx1, tres large/haut
for (w, h) in ((1, 1), (1, 257), (257, 1), (3, 3), (8192, 16), (16, 8192)):
    make(f"edge_rgba_{w}x{h}.png", w, h, 8, 6, filt=lambda i: i % 5, seed=w + h)
    make(f"edge_gray1_{w}x{h}.png", w, h, 1, 0, filt=1, seed=w)
    make(f"edge_pal2_inter_{w}x{h}.png", w, h, 2, 3, interlace=1, plte=PAL4, seed=h)

with open(os.path.join(OUT, "manifest.json"), "w") as f:
    json.dump(manifest, f, indent=1)
print(f"{len(manifest)} fichiers PNG generes dans {OUT}")
for m in manifest:
    print(m["file"], m["size"])
