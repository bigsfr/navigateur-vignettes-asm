#!/usr/bin/env python3
"""Tests phase 2 AVIF (avif2.inc) contre references Python independantes
ecrites depuis la specification AV1 (sections citees), + classification
du corpus reel phase 1 + fuzz garde.

- Entropie spec 8.2 : tuiles aleatoires deterministes + sequences de CDF
  (N=2..16, adaptation, disable, bool, literal) : symboles, CDF finales
  et SymbolMaxBits identiques asm/Python.
- Prediction intra DC/V/H/PAETH, identite, WHT4, residu+clip,
  YUV420/mono -> BGRA : exacts (MAE=0) sur vecteurs aleatoires bornes.
- Couverture : masque Avif2Coverage recalcule en Python depuis la
  structure info phase 1, sur tout le corpus (reels + synthetiques).
- Fuzz : 500 tuiles entropie aleatoires (2000 symboles chacune) +
  300 mutations du corpus via coverage : aucun crash.
- MAE corpus reel : aucun pixel produit (placeholder honnete), donc
  MAE non definie / 0 fichier decode ; le rapport compte les blocages.
Usage : python3 test_avif2.py
"""
import os, random, struct, subprocess, sys, tempfile
HERE = os.path.dirname(os.path.abspath(__file__))
CORPUS = os.path.join(HERE, 'corpus')
HARNESS = os.path.join(HERE, 'harness_avif2')
RNG = random.Random(20261224)

def build():
    subprocess.run(['nasm', '-f', 'elf64', 'harness_avif2.asm',
                    '-o', 'harness_avif2.o'], cwd=HERE, check=True)
    subprocess.run(['ld', 'harness_avif2.o', '-o', 'harness_avif2'],
                   cwd=HERE, check=True)

def run(data):
    os.makedirs(os.path.join(HERE, '.tmp'), exist_ok=True)
    with tempfile.NamedTemporaryFile(delete=False,
                                     dir=os.path.join(HERE, '.tmp')) as fi:
        fi.write(data); inp = fi.name
    outp = inp + '.out'
    r = subprocess.run([HARNESS, inp, outp], capture_output=True,
                       timeout=30)
    assert r.returncode == 0, f'harness rc={r.returncode} {r.stderr[:200]}'
    out = open(outp, 'rb').read()
    os.unlink(inp); os.unlink(outp)
    return out

# ---------- reference entropie spec 8.2 (transcription litterale) ----------
class EcRef:
    def __init__(self, tile, disable):
        self.tile = tile; self.disable = disable
        self.bitpos = 0
        numbits = min(len(tile) * 8, 15)
        buf = self._bits(numbits)
        padded = buf << (15 - numbits)
        self.value = ((1 << 15) - 1) ^ padded
        self.range = 1 << 15
        self.maxbits = 8 * len(tile) - 15
    def _bits(self, n):
        x = 0
        for _ in range(n):
            x <<= 1
            byte = self.bitpos // 8
            if byte < len(self.tile):
                x |= (self.tile[byte] >> (7 - self.bitpos % 8)) & 1
            self.bitpos += 1
        return x
    def read_symbol(self, cdf):
        n = len(cdf) - 1
        cur = self.range; symbol = -1
        while True:
            symbol += 1; prev = cur
            f = (1 << 15) - cdf[symbol]
            cur = ((self.range >> 8) * (f >> 6)) >> 1
            cur += 4 * (n - symbol - 1)
            if not (self.value < cur):
                break
        self.range = prev - cur
        self.value -= cur
        bits = 15 - (self.range.bit_length() - 1)
        self.range <<= bits
        numbits = min(bits, max(0, self.maxbits))
        newdata = self._bits(numbits)
        padded = newdata << (bits - numbits)
        self.value = padded ^ (((self.value + 1) << bits) - 1)
        self.maxbits -= bits
        if not self.disable:
            rate = 3 + (cdf[n] > 15) + (cdf[n] > 31) + \
                min(n.bit_length() - 1, 2)
            tmp = 0
            for i in range(n - 1):
                if i == symbol:
                    tmp = 1 << 15
                if tmp < cdf[i]:
                    cdf[i] -= (cdf[i] - tmp) >> rate
                else:
                    cdf[i] += (tmp - cdf[i]) >> rate
            cdf[n] += 1 if cdf[n] < 32 else 0
        return symbol
    def read_bool(self):
        return self.read_symbol([1 << 14, 1 << 15, 0])
    def read_literal(self, n):
        x = 0
        for _ in range(n):
            x = 2 * x + self.read_bool()
        return x

def rand_cdf(n):
    pts = sorted(RNG.randrange(1, 32768) for _ in range(n - 1))
    return pts + [32768, 0]

def test_ec():
    total_sym = 0
    for trial in range(60):
        tile = bytes(RNG.randrange(256)
                     for _ in range(RNG.choice([0, 1, 2, 3, 5, 16, 64, 300])))
        disable = trial % 3 == 0
        ncdf = RNG.randrange(1, 6)
        cdfs = {i: rand_cdf(RNG.randrange(2, 17)) for i in range(ncdf)}
        seq = []
        for _ in range(RNG.randrange(1, 400)):
            k = RNG.random()
            if k < 0.7:
                seq.append(('cdf', RNG.randrange(ncdf)))
            elif k < 0.85:
                seq.append(('bool', 0))
            else:
                seq.append(('lit', RNG.randrange(0, 17)))
        # entree harness
        data = struct.pack('<III', 1, disable, len(tile)) + tile
        data += struct.pack('<I', len(seq))
        seen = set()
        for kind, v in seq:
            if kind == 'cdf':
                n = len(cdfs[v]) - 1
                data += struct.pack('<II', v, n)
                if v not in seen:
                    seen.add(v)
                    data += struct.pack('<%dH' % (n + 1), *cdfs[v])
            elif kind == 'bool':
                data += struct.pack('<II', 0, 0)
            else:
                data += struct.pack('<II', 0, 100 + v)
        out = run(data)
        # reference
        ref = EcRef(tile, disable)
        ref_cdfs = {i: list(c) for i, c in cdfs.items()}
        expect = []
        for kind, v in seq:
            if kind == 'cdf':
                expect.append(ref.read_symbol(ref_cdfs[v]))
            elif kind == 'bool':
                expect.append(ref.read_bool())
            else:
                expect.append(ref.read_literal(v))
        got = list(struct.unpack('<%dI' % len(seq), out[:4 * len(seq)]))
        assert got == expect, f'ec trial {trial} symboles'
        maxbits, err = struct.unpack('<qI', out[4 * len(seq):4 * len(seq) + 12])
        assert maxbits == ref.maxbits and err == 0, \
            f'ec trial {trial} maxbits {maxbits} vs {ref.maxbits} err {err}'
        pos = 4 * len(seq) + 12
        while pos < len(out):
            cid, n = struct.unpack('<II', out[pos:pos + 8]); pos += 8
            cdf = list(struct.unpack('<%dH' % (n + 1),
                                     out[pos:pos + 2 * (n + 1)]))
            pos += 2 * (n + 1)
            assert cdf == ref_cdfs[cid], f'ec trial {trial} cdf {cid}'
        total_sym += len(seq)
    print(f'entropie CDF : 60 tuiles, {total_sym} symboles exacts')

# ---------- references primitives ----------
def ref_intra(w, h, mode, au, al, corner, above, left):
    # construction spec 7.11.2.1 (v48) : bord manquant = premier
    # pixel de l'autre bord si disponible, sinon 127/129.
    def ea(x): return above[x] if au else (left[0] if al else 127)
    def el(y): return left[y] if al else (above[0] if au else 129)
    out = bytearray(w * h)
    if mode == 0:
        vals = ([above[x] for x in range(w)] if au else []) + \
               ([left[y] for y in range(h)] if al else [])
        dc = (sum(vals) + len(vals) // 2) // len(vals) if vals else 128
        return bytes([dc]) * (w * h)
    for y in range(h):
        for x in range(w):
            if mode == 1:
                out[y * w + x] = ea(x)
            elif mode == 2:
                out[y * w + x] = el(y)
            elif mode == 12:
                a, l = ea(x), el(y)
                c = corner if (au and al) else \
                    (above[0] if au else (left[0] if al else 128))
                base = a + l - c
                pa, pl, pc = abs(base - a), abs(base - l), abs(base - c)
                # ordre spec : left d'abord a egalite
                out[y * w + x] = l if (pl <= pa and pl <= pc) else \
                    (a if pa <= pc else c)
    return bytes(out)

def test_intra():
    n = 0
    for mode in (0, 1, 2, 12):
        for (w, h) in [(4, 4), (8, 8), (16, 8), (4, 32), (64, 64), (128, 4)]:
            for (au, al) in [(1, 1), (1, 0), (0, 1), (0, 0)]:
                above = bytes(RNG.randrange(256) for _ in range(w))
                left = bytes(RNG.randrange(256) for _ in range(h))
                corner = RNG.randrange(256)
                data = struct.pack('<7I', 2, w, h, mode, au, al, corner) \
                    + above + left
                out = run(data)
                code, = struct.unpack('<I', out[:4])
                assert code == 0
                assert out[4:4 + w * h] == ref_intra(
                    w, h, mode, au, al, corner, above, left), \
                    f'intra mode={mode} {w}x{h} au={au} al={al}'
                n += 1
    # modes non implementes : refus propre code 1
    for mode in (3, 4, 9, 10, 11, 13):
        data = struct.pack('<7I', 2, 8, 8, mode, 1, 1, 0) + bytes(16)
        code, = struct.unpack('<I', run(data)[:4])
        assert code == 1, f'mode {mode} code {code}'
    print(f'prediction intra DC/V/H/PAETH : {n} blocs exacts, '
          '6 modes refuses proprement')

def ref_wht4(c, shift):
    # spec 7.13.2.10 + 7.13.3 : lignes shift, clamp +-32768, colonnes 0
    def wht(v, s):
        x = [t >> s for t in v]
        a = x[0] + x[1]
        d = x[2] - x[3]
        e = (a - d) >> 1
        b = e - x[3]
        cc = e - x[1]
        return [a - b, b, cc, d + cc]
    m = [list(c[i * 4:(i + 1) * 4]) for i in range(4)]
    m = [wht(r, shift) for r in m]
    m = [[max(-32768, min(32767, x)) for x in r] for r in m]
    m = [list(r) for r in zip(*[wht(list(col), 0) for col in zip(*m)])]
    return [x for r in m for x in r]

def test_tx():
    for shift in (0, 1, 2, 4):
        for _ in range(20):
            c = [RNG.randrange(-2000, 2000) for _ in range(16)]
            data = struct.pack('<5I', 3, 1, 4, 4, shift) + \
                struct.pack('<16i', *c)
            out = run(data)
            code, = struct.unpack('<I', out[:4])
            got = list(struct.unpack('<16i', out[4:68]))
            assert code == 0 and got == ref_wht4(c, shift), 'wht4'
    for (w, h, shift) in [(4, 4, 2), (8, 8, 3), (16, 4, 0), (64, 64, 5)]:
        c = [RNG.randrange(-5000, 5000) for _ in range(w * h)]
        data = struct.pack('<5I', 3, 0, w, h, shift) + \
            struct.pack('<%di' % (w * h), *c)
        out = run(data)
        got = list(struct.unpack('<%di' % (w * h), out[4:4 + 4 * w * h]))
        exp = [(x + (1 << (shift - 1))) >> shift if shift else x
               for x in c]
        assert got == exp, 'identite'
    # residu + clip
    for (w, h) in [(4, 4), (32, 16)]:
        dst = bytes(RNG.randrange(256) for _ in range(w * h))
        res = [RNG.randrange(-300, 300) for _ in range(w * h)]
        data = struct.pack('<3I', 4, w, h) + dst + \
            struct.pack('<%di' % (w * h), *res)
        out = run(data)
        exp = bytes(max(0, min(255, d + r)) for d, r in zip(dst, res))
        assert out[4:4 + w * h] == exp, 'residu'
    print('transformees identite/WHT4 + residu clip : exacts')

COEFF = {  # (matrix, full) -> cy, cRv, cGu, cGv, cBu, yoff (x256)
    (6, 0): (298, 409, -100, -208, 517, 16),
    (1, 0): (298, 459, -55, -136, 541, 16),
    (6, 1): (256, 359, -88, -183, 454, 0),
    (1, 1): (256, 403, -48, -120, 475, 0),
}
def test_yuv():
    for (matrix, full) in COEFF:
        for mono in (0, 1):
            w, h = 13, 7  # impair : chroma ceil
            Y = bytes(RNG.randrange(256) for _ in range(w * h))
            cw, ch = (w + 1) // 2, (h + 1) // 2
            U = bytes(RNG.randrange(256) for _ in range(cw * ch))
            V = bytes(RNG.randrange(256) for _ in range(cw * ch))
            data = struct.pack('<6I', 5, w, h, matrix, full, mono) \
                + Y + U + V
            out = run(data)
            code, = struct.unpack('<I', out[:4])
            assert code == 0
            cy, crv, cgu, cgv, cbu, yoff = COEFF[(matrix, full)]
            exp = bytearray()
            for yy in range(h):
                for xx in range(w):
                    base = cy * (Y[yy * w + xx] - yoff)
                    u = 0 if mono else U[(yy // 2) * cw + xx // 2] - 128
                    v = 0 if mono else V[(yy // 2) * cw + xx // 2] - 128
                    clip = lambda z: max(0, min(255, (z + 128) >> 8))
                    exp += bytes([clip(base + cbu * u),
                                  clip(base + cgu * u + cgv * v),
                                  clip(base + crv * v), 255])
            assert out[4:4 + w * h * 4] == bytes(exp), \
                f'yuv matrix={matrix} full={full} mono={mono}'
    # matrice GBR (0) refusee code 1
    data = struct.pack('<6I', 5, 4, 4, 0, 1, 0) + bytes(16 + 4 + 4)
    code, = struct.unpack('<I', run(data)[:4])
    assert code == 1
    print('YUV420/mono -> BGRA 601/709 limite/plein : exact, GBR refuse')

# ---------- couverture corpus ----------
def expected_mask(info):
    d = lambda off: struct.unpack('<i', info[off:off + 4])[0]
    m = 0
    if d(16) not in (8, 10, 12): m |= 1
    # v51 fusion + v55 GBR : mono/420/422/444 selon profil, 440
    # bloque ; mc=0 non mono bloque sauf forme conforme cp=1/tc=13/
    # plein/444 (offsets : chroma 20, profil 24, subsx 152, subsy
    # 156, mono 160, cp 164, tc 168, mc 172, full 176)
    chroma, prof, mono, mc, depth = d(20), d(24), d(160), d(172), d(16)
    gbr_ok = (not mono and mc == 0 and d(164) == 1 and d(168) == 13
              and d(176) == 1 and d(152) == 0 and d(156) == 0
              and chroma == 3)
    if prof > 2 or (not mono and mc == 0 and not gbr_ok):
        m |= 2
    elif mono:
        if prof == 1: m |= 2
    elif chroma not in (1, 2, 3):
        m |= 2
    elif prof == 0 and (chroma != 1 or depth == 12):
        m |= 2
    elif prof == 1 and (chroma != 3 or depth == 12):
        m |= 2
    elif prof == 2 and chroma != 2 and depth != 12:
        m |= 2
    if d(140) != 0 or d(424) != 0 or d(216) != 0 or d(136) == 0: m |= 4
    # v51 : multi-tuiles <=32 accepte ; bit 8 si hors bornes/localisees
    if not (1 <= d(112) <= 64) or not (1 <= d(116) <= 64) or d(112) * d(116) > 32 or d(376) != d(112) * d(116): m |= 8
    if d(108) != 8: m |= 16
    # v55 : grain conforme accepte, bit 32 si apply sans grain_valid
    if d(280) != 0 and d(4168) == 0: m |= 32
    if d(284) != 0: m |= 64
    # v50 : CDEF accepte, bit 128 jamais pose
    # v51 : loop restoration acceptee, bit 256 jamais pose
    # v50 : deblock accepte, bit 512 jamais pose
    # v51 : delta_q/delta_lf acceptes, bit 131072 jamais pose
    # v55 : SCT palette accepte, bit 1024 jamais pose
    # v51 : alpha compose par wrapper, bit 2048 jamais pose
    # V84 : matrices de quantification gérées; bit 4096 obsolète.
    if d(96) != d(88) or d(100) != d(92): m |= 8192
    if not (1 <= d(88) <= 16384) or not (1 <= d(92) <= 16384): m |= 16384
    # v49: filter-intra+edge acceptes, bit 32768 jamais pose
    # v55 : intra block copy accepte, bit 65536 jamais pose
    return m

BLK = [(1, 'depth'), (2, 'chroma'), (4, 'non-key'), (8, 'tuiles hors bornes'),
       (16, 'superres'), (32, 'grain non conforme (v55 accepte si conforme)'), (64, 'seg'), (128, 'CDEF (v50 accepte)'),
       (256, 'restoration (v51 accepte)'), (512, 'deblock (v50 accepte)'), (1024, 'SCT (v55 accepte)'),
       (2048, 'alpha (v51 compose)'), (4096, 'qmatrix (V84 accepte)'), (8192, 'resize'),
       (16384, 'dims'), (32768, 'filter-intra/edge (v49 accepte)'), (65536, 'intrabc (v55 accepte)'),
       (131072, 'delta-lf (v51 accepte)')]

def test_coverage():
    files = sorted(os.listdir(CORPUS))
    files = [f for f in files if f.endswith('.avif')]
    real = [f for f in files if f.startswith('real_')]
    counts = {}
    in_subset = []
    for f in files:
        data = open(os.path.join(CORPUS, f), 'rb').read()
        out = run(struct.pack('<I', 6) + data)
        status, mask = struct.unpack('<II', out[:8])
        info = out[8:8 + 8192]
        assert mask == expected_mask(info), f'{f} masque {mask}'
        if f in real:
            names = [n for b, n in BLK if mask & b]
            for n in names:
                counts[n] = counts.get(n, 0) + 1
            if mask == 0:
                in_subset.append(f)
            print(f'  {f}: status={status} masque={mask} '
                  f'blocages={",".join(names) or "aucun"}')
    print(f'couverture : {len(files)} fichiers, reels {len(real)}, '
          f'dans le sous-ensemble vise {len(in_subset)} {in_subset}')
    print('blocages reels :', dict(sorted(counts.items(),
                                         key=lambda kv: -kv[1])))
    # corpus contraint phase 2 : masque 0 attendu (cibles decodeur tuile)
    p2 = os.path.join(HERE, 'corpus_phase2')
    if os.path.isdir(p2):
        for f in sorted(os.listdir(p2)):
            if f.endswith('.avif'):
                data = open(os.path.join(p2, f), 'rb').read()
                out = run(struct.pack('<I', 6) + data)
                status, mask = struct.unpack('<II', out[:8])
                assert status == 0 and mask == 0, f'{f} masque {mask}'
                print(f'  corpus_phase2/{f}: masque=0 (decode par avif3 : test_avif3.py)')
    return len(real), in_subset, counts

def test_fuzz():
    for i in range(500):
        tile = bytes(RNG.randrange(256)
                     for _ in range(RNG.randrange(0, 512)))
        out = run(struct.pack('<II', 7, len(tile)) + tile)
        assert len(out) == 16
    files = [f for f in sorted(os.listdir(CORPUS)) if f.endswith('.avif')]
    for i in range(300):
        data = bytearray(open(os.path.join(
            CORPUS, RNG.choice(files)), 'rb').read())
        for _ in range(RNG.randrange(1, 20)):
            if data:
                data[RNG.randrange(len(data))] = RNG.randrange(256)
        out = run(struct.pack('<I', 6) + bytes(data))
        assert len(out) == 8 + 8192
    print('fuzz : 500 tuiles entropie + 300 mutations corpus, aucun crash')

if __name__ == '__main__':
    build()
    test_ec()
    test_intra()
    test_tx()
    test_yuv()
    test_coverage()
    test_fuzz()
    print('TOUT OK phase2 (primitives exactes ; pixels v49 : test_avif3.py)')
