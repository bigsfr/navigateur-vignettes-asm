#!/usr/bin/env python3
# Tests decodeur XCF maison (xcf.inc) : generateur XCF synthetique +
# reference composite Python (meme arithmetique premultipliee entiere),
# fichier reel de Jerome si present, fuzz troncatures/mutations.
import hashlib, os, random, struct, subprocess, sys, tempfile, zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TMP = tempfile.mkdtemp(prefix="xcf-test-")
HARNESS = os.path.join(TMP, "harness_xcf")

def build():
    subprocess.run(["nasm", "-f", "elf64", "-i", ROOT,
                    os.path.join(ROOT, "tests", "harness_xcf.asm"),
                    "-o", os.path.join(TMP, "h.o")], check=True)
    subprocess.run(["ld", os.path.join(TMP, "h.o"), "-o", HARNESS], check=True)

def run(data):
    fin = os.path.join(TMP, "in.xcf"); fout = os.path.join(TMP, "out.bin")
    open(fin, "wb").write(data)
    subprocess.run([HARNESS, "c", fin, fout, "256"], check=True, timeout=10)
    d = open(fout, "rb").read()
    hdr = struct.unpack("<10Q", d[:80])
    return hdr, d[80:]

def rle_plane(data):
    out = bytearray(); i = 0
    while i < len(data):
        # run ?
        j = i
        while j < len(data) and data[j] == data[i] and j - i < 127:
            j += 1
        if j - i >= 3:
            out += bytes([j - i - 1, data[i]]); i = j
        else:
            k = min(i + 127, len(data))
            out += bytes([256 - (k - i)]) + data[i:k]; i = k
    return bytes(out)

def tile_data(pixels, bpp, compression):
    # pixels: liste de tuples d'octets longueur bpp (plans BE par canal)
    if compression == 0:
        return b"".join(bytes(p) for p in pixels)
    if compression == 2:
        return zlib.compress(b"".join(bytes(p) for p in pixels))
    out = bytearray()
    for plane in range(bpp):
        out += rle_plane(bytes(p[plane] for p in pixels))
    return bytes(out)

class XcfBuilder:
    def __init__(self, w, h, img_type=0, precision=150, version=11,
                 compression=1, palette=None):
        self.w, self.h, self.img_type = w, h, img_type
        self.precision, self.version = precision, version
        self.compression, self.palette = compression, palette
        self.layers = []  # haut -> bas, dicts
    def add_layer(self, w, h, ltype, pixels, opacity=255, visible=1,
                  offset=(0, 0), mask=None, apply_mask=1, float_opacity=None):
        self.layers.append(dict(w=w, h=h, type=ltype, pixels=pixels,
                                opacity=opacity, visible=visible,
                                offset=offset, mask=mask,
                                apply_mask=apply_mask,
                                float_opacity=float_opacity))
    def _ptr(self, v):
        return struct.pack(">Q", v) if self.version >= 11 else struct.pack(">I", v)
    def _props(self, props):
        out = bytearray()
        for t, v in props:
            out += struct.pack(">II", t, len(v)) + v
        out += struct.pack(">II", 0, 0)
        return bytes(out)
    def _hierarchy(self, w, h, bpp, pixels):
        # retourne blob avec pointeurs relatifs a son debut (a relocaliser)
        tiles_x = (w + 63) // 64; tiles_y = (h + 63) // 64
        ptr_size = 8 if self.version >= 11 else 4
        level_off = 12 + ptr_size * 2
        tiles_off = level_off + 8 + ptr_size * (tiles_x * tiles_y + 1)
        blobs = []; offs = []
        pos = tiles_off
        for ty in range(tiles_y):
            for tx in range(tiles_x):
                tw = min(64, w - tx * 64); th = min(64, h - ty * 64)
                tp = []
                for y in range(th):
                    for x in range(tw):
                        tp.append(pixels[(ty * 64 + y) * w + tx * 64 + x])
                blob = tile_data(tp, bpp, self.compression)
                offs.append(pos); blobs.append(blob); pos += len(blob)
        out = bytearray()
        out += struct.pack(">III", w, h, bpp)
        out += self._ptr(level_off) + self._ptr(0)
        out += struct.pack(">II", w, h)
        for o in offs:
            out += self._ptr(o)
        out += self._ptr(0)
        for b in blobs:
            out += b
        return bytes(out)
    def build(self):
        ptr_size = 8 if self.version >= 11 else 4
        if self.version == 0:
            head = b"gimp xcf file\0"
        else:
            head = b"gimp xcf v%03d\0" % self.version
        head += struct.pack(">III", self.w, self.h, self.img_type)
        if self.version >= 4:
            head += struct.pack(">I", self.precision)
        props = [(17, bytes([self.compression]))]
        if self.palette:
            props.append((1, struct.pack(">I", len(self.palette)) +
                          b"".join(bytes(c) for c in self.palette)))
        head += self._props(props)
        layer_ptrs_off = len(head)
        head += b"\0" * ptr_size * (len(self.layers) + 2)
        body = bytearray(head)
        layer_offs = []
        bytes_chan = {100:1,150:1,200:2,250:2,300:4,350:4,500:2,550:2,
                      600:4,650:4,700:8,750:8}[self.precision] \
            if self.version >= 4 else 1
        chans = {0:3,1:4,2:1,3:2,4:1,5:2}
        for lay in self.layers:
            layer_offs.append(len(body))
            name = b"calque\0"
            lp = [(6, struct.pack(">I", lay["opacity"])),
                  (8, struct.pack(">I", lay["visible"])),
                  (15, struct.pack(">ii", *lay["offset"])),
                  (11, struct.pack(">I", lay["apply_mask"]))]
            if lay["float_opacity"] is not None:
                lp.append((33, struct.pack(">f", lay["float_opacity"])))
            blob = struct.pack(">III", lay["w"], lay["h"], lay["type"])
            blob += struct.pack(">I", len(name)) + name
            blob += self._props(lp)
            hier_rel = len(blob) + ptr_size * 2
            hier = self._hierarchy(lay["w"], lay["h"],
                                   chans[lay["type"]] * bytes_chan,
                                   lay["pixels"])
            # relocaliser pointeurs hierarchie
            hier = self._reloc_hier(hier, len(body) + hier_rel)
            mask_blob = b""
            mask_rel = 0
            if lay["mask"] is not None:
                mname = b"masque\0"
                mblob = struct.pack(">II", lay["w"], lay["h"])
                mblob += struct.pack(">I", len(mname)) + mname
                mblob += self._props([])
                mhier_rel = len(mblob) + ptr_size
                mhier = self._hierarchy(lay["w"], lay["h"], bytes_chan,
                                        lay["mask"])
                mhier = self._reloc_hier(
                    mhier, len(body) + hier_rel + len(hier) + mhier_rel)
                mblob += self._ptr(len(body) + hier_rel + len(hier) + mhier_rel)
                mask_blob = mblob + mhier
                mask_rel = len(body) + hier_rel + len(hier)
            blob += self._ptr(len(body) + hier_rel)
            blob += self._ptr(mask_rel)
            body += blob + hier + mask_blob
        for i, o in enumerate(layer_offs):
            body[layer_ptrs_off + i * ptr_size:
                 layer_ptrs_off + (i + 1) * ptr_size] = self._ptr(o)
        return bytes(body)
    def _reloc_hier(self, hier, base):
        ptr_size = 8 if self.version >= 11 else 4
        out = bytearray(hier)
        def rd(p):
            return struct.unpack(">Q", out[p:p+8])[0] if ptr_size == 8 \
                else struct.unpack(">I", out[p:p+4])[0]
        def wr(p, v):
            out[p:p+ptr_size] = self._ptr(v)
        level = rd(12)
        if level:
            wr(12, base + level)
            p = level + 8
            while True:
                v = rd(p)
                if v == 0:
                    break
                wr(p, base + v)
                p += ptr_size
        return bytes(out)

def composite(w, h, layers_rgba):
    # layers_rgba bas->haut : (pixels RGBA, opacity, offset, mask|None)
    out = [[0, 0, 0, 0] for _ in range(w * h)]  # BGRA premultiplie
    for pixels, lw, lh, opacity, (ox, oy), mask in layers_rgba:
        for y in range(lh):
            for x in range(lw):
                cx, cy = x + ox, y + oy
                if not (0 <= cx < w and 0 <= cy < h):
                    continue
                r, g, b, a = pixels[y * lw + x]
                sa = (a * opacity + 127) // 255
                if mask is not None:
                    sa = (sa * mask[y * lw + x] + 127) // 255
                if sa == 0:
                    continue
                inv = 255 - sa
                d = out[cy * w + cx]
                for i, c in enumerate((b, g, r)):
                    d[i] = min(255, (c * sa + 127) // 255 +
                               (d[i] * inv + 127) // 255)
                d[3] = min(255, sa + (d[3] * inv + 127) // 255)
    res = bytearray()
    for b, g, r, a in out:
        if a == 0:
            res += b"\0\0\0\0"
        elif a == 255:
            res += bytes([b, g, r, a])
        else:
            res += bytes([min(255, (c * 255 + a // 2) // a)
                          for c in (b, g, r)] + [a])
    return bytes(res)

def check(name, data, expected):
    hdr, pixels = run(data)
    assert hdr[0] == 1, (name, hdr)
    assert pixels == expected, (name, len(pixels), len(expected),
                                hashlib.sha256(pixels).hexdigest(),
                                hashlib.sha256(expected).hexdigest())
    print("OK", name)

def main():
    build()
    # 1. deux calques RGBA u8 RLE, offset, opacite, semi-transparent
    W, H = 70, 40
    fond = [(200, 30, 60, 255)] * (W * H)
    haut = [(10, 220, 90, 128)] * (30 * 20)
    b = XcfBuilder(W, H)
    b.add_layer(30, 20, 1, haut, opacity=200, offset=(35, 15))
    b.add_layer(W, H, 1, fond)
    exp = composite(W, H, [(fond, W, H, 255, (0, 0), None),
                           (haut, 30, 20, 200, (35, 15), None)])
    check("2 calques RGBA RLE offset opacite", b.build(), exp)
    # 2. invisible + gris/alpha + indexe/alpha palette
    b = XcfBuilder(8, 4, img_type=2, palette=[(255,0,0),(0,255,0),(0,0,255)])
    b.add_layer(8, 4, 1, [(1,2,3,255)] * 32, visible=0)
    idx = [(i % 3, 200) for i in range(32)]
    b.add_layer(8, 4, 5, idx)
    gray = [(100, 255)] * 32
    b.add_layer(8, 4, 3, gray, opacity=128)
    pal = [(255,0,0),(0,255,0),(0,0,255)]
    idx_rgba = [pal[i % 3] + (200,) for i in range(32)]
    exp = composite(8, 4, [([(100,100,100,255)] * 32, 8, 4, 128, (0,0), None),
                           (idx_rgba, 8, 4, 255, (0,0), None)])
    check("invisible+indexe+gris", b.build(), exp)
    # 3. float precision 600, compression aucune
    px = []
    for i in range(16):
        px.append(struct.pack(">ffff", 1.0, 0.5, 0.0, 1.0))
    # pixels comme tuples d'octets bpp=16
    px = [tuple(p) for p in px]
    b = XcfBuilder(4, 4, precision=600, compression=0)
    b.add_layer(4, 4, 1, px)
    exp = composite(4, 4, [([(255, 128, 0, 255)] * 16, 4, 4, 255, (0,0), None)])
    check("float aucune compression", b.build(), exp)
    # 4. ancienne version v0, pointeurs 32 bits, RGB
    b = XcfBuilder(5, 3, version=0, compression=0)
    b.add_layer(5, 3, 0, [(9, 80, 240)] * 15)
    exp = composite(5, 3, [([(9, 80, 240, 255)] * 15, 5, 3, 255, (0,0), None)])
    check("v0 32 bits", b.build(), exp)
    # 5. masque de calque
    mask = [(128,)] * 32
    b = XcfBuilder(8, 4)
    b.add_layer(8, 4, 1, [(255, 255, 255, 255)] * 32, mask=mask)
    b.add_layer(8, 4, 1, [(0, 0, 0, 255)] * 32)
    exp = composite(8, 4, [([(0,0,0,255)] * 32, 8, 4, 255, (0,0), None),
                           ([(255,255,255,255)] * 32, 8, 4, 255, (0,0),
                            [128] * 32)])
    check("masque", b.build(), exp)
    # 6. u32 gamma (precision 350, comme le fichier reel)
    px = [tuple(struct.pack(">IIII", 0xFFFFFFFF, 0x80000000, 0, 0xFFFFFFFF))] * 4
    b = XcfBuilder(2, 2, precision=350)
    b.add_layer(2, 2, 1, px)
    exp = composite(2, 2, [([(255, 128, 0, 255)] * 4, 2, 2, 255, (0,0), None)])
    check("u32 gamma", b.build(), exp)
    # 7. compression fractal -> retour 4
    b = XcfBuilder(4, 4, compression=3)
    b.add_layer(4, 4, 1, [(1,2,3,255)] * 16)
    hdr, _ = run(b.build())
    assert hdr[0] == 4, hdr
    print("OK fractal refuse retour 4")
    # 8. fichier reel Jerome si present
    real = os.path.expanduser("~/workspace/user/files/Sans_titre.xcf")
    if os.path.exists(real):
        hdr, pixels = run(open(real, "rb").read())
        assert hdr[0] == 1 and hdr[1] == 856 and hdr[2] == 1374, hdr
        sha = hashlib.sha256(pixels).hexdigest()
        print("OK fichier reel 856x1374 sha256 BGRA", sha)
    # 9. fuzz troncatures + mutations : aucun crash
    data = open(real, "rb").read() if os.path.exists(real) else b.build()
    rnd = random.Random(42)
    for i in range(120):
        if i % 2 == 0:
            d = data[:rnd.randrange(len(data))]
        else:
            d = bytearray(data)
            for _ in range(rnd.randrange(1, 40)):
                d[rnd.randrange(len(d))] = rnd.randrange(256)
            d = bytes(d)
        hdr, _ = run(d)
        assert hdr[0] in (0, 1, 2, 3, 4), hdr
    print("OK fuzz 120 sans crash")
    print("TOUS OK")

if __name__ == "__main__":
    main()
