#!/usr/bin/env python3
"""Non-regression GRA/IAF : traduction fidele du PiDecode asm et du
redimensionnement bilineaire MakeThumb, comparees aux PNG de preuve."""
from PIL import Image
import os

# Corpus externe optionnel : NAV_CORPUS pointe le dossier des
# fichiers de reference (defaut relatif : tests/corpus-local).
ROOT = os.environ.get('NAV_WORKSPACE', os.path.join(os.path.dirname(os.path.abspath(__file__)), 'corpus-local'))

def decode_gra_asm(path):
    data = open(path, 'rb').read()
    scan = min(len(data), 0x170)
    i = data.index(0x1a, 0, scan)
    j = i + 1
    while data[j] != 0:
        j += 1
    hdr = j
    assert data[hdr + 4] in (4, 0xFF), data[hdr + 4]
    spec = int.from_bytes(data[hdr + 9:hdr + 11], 'big')
    off = hdr + 11 + spec
    w = int.from_bytes(data[off:off + 2], 'big')
    h = int.from_bytes(data[off + 2:off + 4], 'big')
    pal = data[off + 4:off + 52]
    stream = data[off + 52:]

    class Bits:
        def __init__(self, s):
            self.s = s; self.pos = 0; self.cur = 0; self.cnt = 0
        def bit(self):
            if self.cnt == 0:
                self.cur = self.s[self.pos] if self.pos < len(self.s) else 0
                self.pos += 1; self.cnt = 8
            v = (self.cur >> 7) & 1
            self.cur = (self.cur << 1) & 0xFF; self.cnt -= 1
            return v
        def bits(self, n):
            v = 0
            for _ in range(n):
                v = (v << 1) | self.bit()
            return v

    dt = [[(i + 16 - j) & 15 for j in range(16)] for i in range(16)]
    out = bytearray(); total = w * h
    state = {'prev': 0, 'lasttype': 255, 'mode': 1}
    b = Bits(stream)

    def delta():
        if len(out) >= total:
            return
        if b.bit():
            idx = b.bit()
        elif b.bit():
            idx = b.bits(3) + 8 if b.bit() else b.bits(2) + 4
        else:
            idx = b.bit() + 2
        row = dt[state['prev']]
        val = row[idx]
        for k in range(idx, 0, -1):
            row[k] = row[k - 1]
        row[0] = val
        out.append(val); state['prev'] = val

    def repetition(minus):
        t = (b.bit() << 1) | b.bit()
        if t == 3:
            t = b.bit() + 3
        if t == state['lasttype']:
            state['mode'] = 0
            if out:
                state['prev'] = out[-1]
            return
        state['lasttype'] = t
        gamma = 0
        while b.bit():
            gamma += 1
            if gamma >= 24:
                break
        length = ((1 << gamma) + b.bits(gamma) - minus) * 2
        length = min(length, total - len(out))
        if length <= 0:
            return
        if t == 0:
            ofs = 2
            if len(out) >= 4 and out[-1] != out[-2]:
                ofs = 4
            for _ in range(length):
                out.append(out[-ofs])
            return
        ofs = {1: w, 2: 2 * w, 3: w - 1, 4: w + 1}[t]
        if ofs > len(out):
            filln = min(ofs - len(out), length)
            a, c = out[0], out[1]
            if t >= 3:
                a, c = c, a
            for i in range(filln):
                out.append(a if i % 2 == 0 else c)
            length -= filln
            if length <= 0:
                return
        for _ in range(length):
            out.append(out[-ofs])

    delta(); delta(); repetition(1)
    guard = total * 4 + 10000
    while len(out) < total:
        guard -= 1
        assert guard > 0
        if state['mode']:
            repetition(0)
        else:
            delta(); delta()
            if b.bit() == 0:
                state['mode'] = 1; state['lasttype'] = 255

    def exp(v):
        return (v & 0xF0) | (v >> 4)
    img = Image.new('RGB', (w, h)); px = img.load()
    for y in range(h):
        for x in range(w):
            idx = out[y * w + x] & 15
            px[x, y] = (exp(pal[idx * 3]), exp(pal[idx * 3 + 1]),
                        exp(pal[idx * 3 + 2]))
    return img

def bilinear_asm(img, thumb=160, buggy=False):
    """Traduction MakeThumb v17 (buggy=True) / v18 corrigee."""
    sw, sh = img.size
    if sw >= sh:
        dw = thumb; dh = max(1, thumb * sh // sw)
    else:
        dh = thumb; dw = max(1, thumb * sw // sh)
    src = img.convert('RGBA').load()
    out = Image.new('RGBA', (dw, dh)); op = out.load()
    for y in range(dh):
        fy8 = ((2 * y + 1) * sh * 128) // dh - 128
        fy8 = max(0, min(fy8, (sh - 1) * 256))
        y0, fy = fy8 >> 8, fy8 & 255
        y1 = min(y0 + 1, sh - 1)
        for x in range(dw):
            fx8 = ((2 * x + 1) * sw * 128) // dw - 128
            fx8 = max(0, min(fx8, (sw - 1) * 256))
            x0, fx = fx8 >> 8, fx8 & 255
            x1 = min(x0 + 1, sw - 1)
            p = [src[x0, y0], src[x1, y0], src[x0, y1], src[x1, y1]]
            res = []
            for c in range(4):
                top = p[0][c] * (256 - fx) + p[1][c] * fx
                bot = p[2][c] * (256 - fx) + p[3][c] * fx
                wbot = (256 - fy) if buggy else fy
                v = (bot * wbot + top * (256 - fy) + 32768) >> 16
                res.append(max(0, min(255, v)))
            op[x, y] = tuple(res)
    return out

if __name__ == '__main__':
    img = decode_gra_asm(os.path.join(ROOT, 'user/files/SB_009.GRA'))
    ref = Image.open(os.path.join(
        ROOT, 'your_files/SB_009-gra-preuve.png')).convert('RGB')
    print('GRA decode asm:', img.size, 'preuve:', ref.size)
    if ref.size == img.size:
        diff = sum(abs(a - b) for a, b in zip(img.tobytes(), ref.tobytes()))
        print('diff totale pixels:', diff,
              'moyenne:', diff / (img.size[0] * img.size[1] * 3))
    for buggy in (True, False):
        th = bilinear_asm(ref, 160, buggy=buggy)
        # reference bilineaire correcte calculee par PIL (approx)
        print('bilineaire', 'v17 bug' if buggy else 'v18 corrige',
              th.size, 'pixel(80,40)=', th.load()[80, 40],
              'alpha min=', min(a for *_, a in th.getdata()))
