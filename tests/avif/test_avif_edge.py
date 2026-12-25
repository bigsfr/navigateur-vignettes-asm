#!/usr/bin/env python3
"""Preuve v49 edge (integre principal, fusion filter-intra) : intra edge filter +
edge upsample AV1 (spec 7.11.2.4/7/8/9/10/11/12) dans avif3.inc.

- corpus contraint genere libaom : enable_intra_edge_filter=1,
  enable_filter_intra=0, CDEF/restoration desactives en sequence,
  loop filter 0, pas SCT/intrabc/palette, 1 tuile, superbloc 64.
  Flags verifies par le parseur Python independant (ref_avif.py),
  pixels YUV MAE=0 contre ffmpeg/libdav1d, couverture trace type 9
  (filterType 0/1, forces -1/0/1/2/3 des deux cotes, upsample
  above/left, plans Y/U/V, modes 1..8, filter corner, tx rect.).
- corpus sauvegarde corpus_edge/ (meme generation, --write-corpus) :
  MAE=0 + flags, si present.
- differentiel : meme image edge=1 / edge=0, references dav1d
  differentes, les deux MAE=0 en asm (le corpus depend de l'edge).
- combine filter-intra=1 (edge 0 ou 1) decode MAE=0 ; CDEF sequence
  decode exact v50 ; deblocking decode exact v50 ; refus :
  restoration, SCT ; jamais de faux pixel.
- non-regression : corpus_phase2 (edge off) MAE=0, corpus phase1
  (47 fichiers) decode exact ou refus propre.
- helpers asm vs reference Python spec : force/selection exhaustives
  sur les tailles tx, filtre/upsample aleatoires + gardes memoire.
- fuzz mutations/troncatures sans crash ; assemblage win64.

ffmpeg/libaom/Pillow/gcc cote test uniquement, rien dans le produit.
Lancer : python3 tests/avif/test_avif_edge.py [--quick]
         python3 tests/avif/test_avif_edge.py --write-corpus
"""
import collections, glob, math, os, random, shutil, struct, subprocess
import sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, '..', '..')
CORPUS1 = os.path.join(HERE, 'corpus')
CORPUS2 = os.path.join(HERE, 'corpus_phase2')
CORPUS_EDGE = os.path.join(HERE, 'corpus_edge')
NASM = os.environ.get('NASM') or shutil.which('nasm') or \
    os.path.expanduser('~/workspace/tools/nasm/nasm')
QUICK = '--quick' in sys.argv
sys.path.insert(0, HERE)
from ref_avif import parse_avif  # noqa: E402

EDGE_OPTS = ('enable-cdef=0:enable-restoration=0:enable-filter-intra=0:'
             'enable-intra-edge-filter=1:loopfilter-control=0')
NOEDGE_OPTS = EDGE_OPTS.replace('enable-intra-edge-filter=1',
                                'enable-intra-edge-filter=0')


def clip(v):
    return max(0, min(255, int(round(v))))


def make_png(path, w, h, kind, seed=7):
    from PIL import Image
    im = Image.new('RGB', (w, h))
    px = im.load()
    rng = random.Random(seed)
    noise = [[rng.randrange(-18, 19) for _ in range(w)] for _ in range(h)]
    for y in range(h):
        for x in range(w):
            n = noise[y][x]
            if kind == 'sine':
                r = 128 + 90 * math.sin(x * 0.11 + y * 0.23) + n
                g = 128 + 90 * math.sin(x * 0.31 - y * 0.07 + 1.3) + n // 2
                b = 128 + 100 * math.cos(x * 0.05 + y * 0.17 - 0.7)
            elif kind == 'gradnoise':
                r = x * 255 // max(w - 1, 1) + n
                g = y * 255 // max(h - 1, 1) - n
                b = (x * 7 + y * 11 + n) % 256
            elif kind == 'smooth':
                r = x * 255 // max(w - 1, 1)
                g = y * 255 // max(h - 1, 1)
                b = (x + y) * 255 // max(w + h - 2, 1)
            elif kind == 'rings':
                d = math.hypot(x - w / 2, y - h / 2)
                r = 128 + 110 * math.sin(d * 0.35)
                g = 128 + 110 * math.sin(d * 0.21 + 2)
                b = (x * 2 + y * 2) % 256
            elif kind == 'checker':  # declenche SCT chez libaom
                v = 230 if ((x // 4) + (y // 4)) % 2 else 20
                r, g, b = v, v // 2, 255 - v
            else:  # quad : smooth / sine / rampe / bruit, transitions douces
                if x < w // 2 and y < h // 2:
                    r = x * 255 // max(w // 2, 1)
                    g = y * 255 // max(h // 2, 1)
                    b = 110 + n // 3
                elif y < h // 2:
                    r = 128 + 100 * math.sin(x * 0.35 + y * 0.12)
                    g = 128 + 100 * math.cos(x * 0.09 - y * 0.28)
                    b = (x * 3 + y * 5) % 256
                elif x < w // 2:
                    r = (x * 11 + y * 3) % 256
                    g = 128 + 90 * math.sin(y * 0.4 - x * 0.05)
                    b = 200 - x * 100 // max(w // 2, 1)
                else:
                    r = 128 + n * 4
                    g = (x * 5 + y * 9) % 256
                    b = 128 + 80 * math.sin((x - y) * 0.2)
            px[x, y] = (clip(r), clip(g), clip(b))
    im.save(path)
    return path


def encode(png, avif, crf, cpu, opts, pix='yuv420p'):
    subprocess.run(['ffmpeg', '-y', '-v', 'error', '-i', png,
                    '-frames:v', '1', '-c:v', 'libaom-av1',
                    '-still-picture', '1', '-cpu-used', str(cpu),
                    '-pix_fmt', pix, '-crf', str(crf),
                    '-enable-palette', '0', '-enable-intrabc', '0',
                    '-aom-params', opts, avif], check=True)
    return avif


# nom, w, h, motif, crf, cpu, pix_fmt
CASES = [
    ('e_8x8_sine', 8, 8, 'sine', 30, 6, 'yuv420p'),
    ('e_16x16_quad', 16, 16, 'quad', 25, 4, 'yuv420p'),
    ('e_37x29_sine', 37, 29, 'sine', 35, 4, 'yuv420p'),
    ('e_63x65_grad', 63, 65, 'gradnoise', 40, 6, 'yuv420p'),
    ('e_64x64_sine', 64, 64, 'sine', 30, 4, 'yuv420p'),
    ('e_64x64_quad_crf10', 64, 64, 'quad', 10, 4, 'yuv420p'),
    ('e_96x80_rings', 96, 80, 'rings', 25, 4, 'yuv420p'),
    ('e_128x64_rings_crf15', 128, 64, 'rings', 15, 2, 'yuv420p'),
    ('e_124x100_quad', 124, 100, 'quad', 30, 6, 'yuv420p'),
    ('e_127x63_sine', 127, 63, 'sine', 30, 6, 'yuv420p'),
    ('e_128x128_smooth', 128, 128, 'smooth', 30, 4, 'yuv420p'),
    ('e_128x96_quad_cpu2', 128, 96, 'quad', 28, 2, 'yuv420p'),
    ('e_200x150_sine', 200, 150, 'sine', 30, 6, 'yuv420p'),
    ('e_256x192_quad', 256, 192, 'quad', 35, 6, 'yuv420p'),
    ('e_320x80_quad', 320, 80, 'quad', 28, 6, 'yuv420p'),
    ('e_80x320_quad', 80, 320, 'quad', 28, 6, 'yuv420p'),
    ('e_64x48_gray', 64, 48, 'sine', 30, 4, 'gray'),
    ('e_128x96_gray', 128, 96, 'quad', 25, 4, 'gray'),
    ('e_64x64_crf5', 64, 64, 'sine', 5, 4, 'yuv420p'),
    ('e_64x64_crf63', 64, 64, 'quad', 63, 6, 'yuv420p'),
    ('e_512x384_sine', 512, 384, 'sine', 30, 8, 'yuv420p'),
    ('e_1024x768_quad', 1024, 768, 'quad', 28, 6, 'yuv420p'),
]


def build_harness(tmp):
    obj = os.path.join(tmp, 'harness_avif3.o')
    exe = os.path.join(tmp, 'harness_avif3')
    subprocess.run([NASM, '-f', 'elf64', 'harness_avif3.asm', '-o', obj],
                   cwd=HERE, check=True)
    subprocess.run(['ld', obj, '-o', exe], check=True)
    return exe


def run_asm(exe, path, tmp):
    out = os.path.join(tmp, 'out.bin')
    r = subprocess.run([exe, path, out], capture_output=True, timeout=20)
    assert r.returncode == 0, (path, r.returncode, r.stderr[:200])
    d = open(out, 'rb').read()
    code, w, h, tl = struct.unpack('<IIII', d[:16])
    rest = len(d) - 16 - tl * 32
    yuv = d[16:16 + rest] if code == 0 else b''
    trace = [struct.unpack('<8i', d[16 + rest + i * 32:
                                     16 + rest + (i + 1) * 32])
             for i in range(tl)]
    return code, w, h, yuv, trace


def ffmpeg_yuv(path, pix='yuv420p'):
    return subprocess.run(
        ['ffmpeg', '-v', 'error', '-filmgrain', '1', '-i', path, '-frames:v', '1',
         '-f', 'rawvideo', '-pix_fmt', pix, '-'],
        capture_output=True, check=True).stdout

NATIVE_PIX = {(0, 8): 'gray', (0, 10): 'gray10le', (0, 12): 'gray12le',
              (1, 8): 'yuv420p', (1, 10): 'yuv420p10le',
              (1, 12): 'yuv420p12le', (2, 8): 'yuv422p',
              (2, 10): 'yuv422p10le', (2, 12): 'yuv422p12le',
              (3, 8): 'yuv444p', (3, 10): 'yuv444p10le',
              (3, 12): 'yuv444p12le'}


def ffmpeg_native_reduced(path):
    """Reference dav1d pix natif reduite en octets (harnais historique)."""
    pr = parse_avif(open(path, 'rb').read())[0]
    pix = NATIVE_PIX[(pr['chroma'], pr['depth'])]
    if pr['mc'] == 0 and not pr['mono']:  # v55 GBR natif
        pix = 'gbrp' if pr['depth'] == 8 else 'gbrp%dle' % pr['depth']
    ref = ffmpeg_yuv(path, pix)
    if pr['depth'] > 8:
        sh = pr['depth'] - 8
        ref = bytes((v + (1 << (sh - 1))) >> sh
                    for v in struct.unpack('<%dH' % (len(ref) // 2), ref))
    return ref


def check_mae0(exe, path, tmp, pix='yuv420p'):
    ref = ffmpeg_yuv(path, pix)
    code, w, h, yuv, trace = run_asm(exe, path, tmp)
    assert code == 0, (path, code)
    assert len(yuv) == len(ref), (path, len(yuv), len(ref))
    mae = sum(abs(a - b) for a, b in zip(yuv, ref)) / len(ref)
    assert mae == 0, (path, mae)
    return w, h, ref, trace


def check_edge_flags(path):
    """Corpus contraint, verifie par le parseur Python independant."""
    r = parse_avif(open(path, 'rb').read())[0]
    assert r['enable_intra_edge_filter'] == 1, (path, 'edge != 1')
    assert r['enable_filter_intra'] == 0, (path, 'filter-intra != 0')
    assert r['enable_cdef'] == 0, (path, 'cdef sequence')
    assert r['enable_restoration'] == 0, (path, 'restoration sequence')
    assert r['lf_levels'] == [0, 0, 0, 0], (path, r['lf_levels'])
    assert r['allow_sct'] == 0 and r['allow_intrabc'] == 0, path
    assert r['use128'] == 0 and r['tile_cols'] == 1 and \
        r['tile_rows'] == 1, path
    assert r['seg_enabled'] == 0 and r['delta_q_present'] == 0, path
    assert r['coded_lossless'] == 0 and r['primary_ref'] == 7, path
    return r


class Coverage:
    def __init__(self):
        self.n = 0
        self.ft = collections.Counter()
        self.sa = collections.Counter()
        self.sl = collections.Counter()
        self.upa = self.upl = 0
        self.planes = collections.Counter()
        self.modes = collections.Counter()
        self.angles = set()
        self.wh = collections.Counter()
        self.corner = 0
        self.noabove_upa = 0
        self.noleft_upl = 0

    def add(self, trace):
        for t in trace:
            if t[0] != 9:
                continue
            plane = t[1] & 255
            w = (t[1] >> 8) & 255
            h = (t[1] >> 16) & 255
            mode = (t[1] >> 24) & 255
            self.n += 1
            self.ft[t[3]] += 1
            self.sa[t[4]] += 1
            self.sl[t[5]] += 1
            self.upa += t[6]
            self.upl += t[7]
            self.planes[plane] += 1
            self.modes[mode] += 1
            self.angles.add(t[2])
            self.wh[(w, h)] += 1
            if 90 < t[2] < 180 and w + h >= 24:
                self.corner += 1
            if t[4] == -1 and t[6] == 1:
                self.noabove_upa += 1
            if t[5] == -1 and t[7] == 1:
                self.noleft_upl += 1

    def report(self):
        print(f'  couverture edge: {self.n} tx directionnels, '
              f'filterType={dict(self.ft)}, strengthAbove={dict(self.sa)}, '
              f'strengthLeft={dict(self.sl)}, upsampleAbove={self.upa}, '
              f'upsampleLeft={self.upl}, corner={self.corner}, '
              f'noAbove+upA={self.noabove_upa}, noLeft+upL={self.noleft_upl}')
        print(f'  plans={dict(self.planes)} modes={dict(sorted(self.modes.items()))} '
              f'angles={sorted(self.angles)}')
        print(f'  tx (w,h)={sorted(self.wh.items())}')

    def assert_full(self):
        assert self.n >= 400, self.n
        assert set(self.ft) == {0, 1}, self.ft
        assert set(self.sa) == {-1, 0, 1, 2, 3}, self.sa
        assert set(self.sl) == {-1, 0, 1, 2, 3}, self.sl
        assert self.upa >= 20 and self.upl >= 20, (self.upa, self.upl)
        assert set(self.planes) == {0, 1, 2}, self.planes
        assert set(range(1, 9)) <= set(self.modes), self.modes
        assert min(self.angles) < 90 and max(self.angles) > 180
        assert any(90 < a < 180 for a in self.angles)
        assert self.corner >= 20, self.corner
        assert self.noabove_upa >= 1 and self.noleft_upl >= 1, \
            (self.noabove_upa, self.noleft_upl)
        rect = [k for k in self.wh if k[0] != k[1]]
        assert len(rect) >= 4, self.wh
        assert (4, 4) in self.wh and (8, 8) in self.wh and \
            (16, 16) in self.wh, self.wh


# ---- reference Python spec pour les helpers ----
def ref_strength(w, h, ft, delta):
    d, blk, s = abs(delta), w + h, 0
    if ft == 0:
        if blk <= 8:
            if d >= 56: s = 1
        elif blk <= 12:
            if d >= 40: s = 1
        elif blk <= 16:
            if d >= 40: s = 1
        elif blk <= 24:
            if d >= 8: s = 1
            if d >= 16: s = 2
            if d >= 32: s = 3
        elif blk <= 32:
            s = 1
            if d >= 4: s = 2
            if d >= 32: s = 3
        else:
            s = 3
    else:
        if blk <= 8:
            if d >= 40: s = 1
            if d >= 64: s = 2
        elif blk <= 16:
            if d >= 20: s = 1
            if d >= 48: s = 2
        elif blk <= 24:
            if d >= 4: s = 3
        else:
            s = 3
    return s


def ref_upsample_sel(w, h, ft, delta):
    d, blk = abs(delta), w + h
    if d <= 0 or d >= 40:
        return 0
    return 1 if blk <= (16 if ft == 0 else 8) else 0


KERNEL = [[0, 4, 8, 4, 0], [0, 5, 6, 5, 0], [2, 4, 4, 4, 2]]


def ref_edge_filter(buf, sz, strength):
    """buf: liste index -1..sz-2 (sz valeurs), modifiee en place."""
    if strength == 0:
        return buf
    edge = list(buf)
    kern = KERNEL[strength - 1]
    for i in range(1, sz):
        s = sum(kern[j] * edge[min(max(0, i - 2 + j), sz - 1)]
                for j in range(5))
        buf[i] = (s + 8) >> 4   # buf[i-1] en index spec = buf[i] ici
    return buf


def ref_edge_upsample(buf, num_px):
    """buf: valeurs index -1..num_px-1. Retourne index -2..2*num_px-2."""
    dup = [buf[0]] + list(buf) + [buf[-1]]
    out = [dup[0]]
    for i in range(num_px):
        s = -dup[i] + 9 * dup[i + 1] + 9 * dup[i + 2] - dup[i + 3]
        out.append(max(0, min(255, (s + 8) >> 4)))
        out.append(dup[i + 2])
    return out


HELPER_C = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int A3EdgeStrength(int,int,int,int);
int A3EdgeUpsampleSel(int,int,int,int);
void A3EdgeFilter(unsigned short*,int,int);
void A3EdgeUpsampleTest(unsigned short*,int);
static unsigned short mem[512]; /* uint16 natif v51 */
/* ptr = mem+2 ; index spec k a ptr[k+1] ; gardes 0xA5 hors zone */
static int guard_ok(int lo, int hi) { /* indices spec autorises lo..hi */
    for (int i = 0; i < 512; i++) {
        int k = i - 3; /* mem[i] = ptr[i-2] = index spec i-3 */
        if ((k < lo || k > hi) && mem[i] != 0xA5A5) return 0;
    }
    return 1;
}
int main(void) {
    char op;
    while (scanf(" %c", &op) == 1) {
        if (op == 'S' || op == 'U') {
            int w,h,ft,delta;
            if (scanf("%d %d %d %d",&w,&h,&ft,&delta)!=4) return 2;
            printf("%d\n", op=='S' ? A3EdgeStrength(w,h,ft,delta)
                                   : A3EdgeUpsampleSel(w,h,ft,delta));
        } else if (op == 'F') {
            int sz,strength; if (scanf("%d %d",&sz,&strength)!=2) return 2;
            for (int i=0;i<512;i++) mem[i]=0xA5A5;
            unsigned short *ptr = mem+2;
            for (int i=0;i<sz;i++){int v;if(scanf("%d",&v)!=1)return 2;ptr[i]=v;}
            /* ptr[i] = index spec i-1 : entrees -1..sz-2 */
            A3EdgeFilter(ptr,sz,strength);
            for (int i=0;i<sz;i++) printf("%d ",ptr[i]);
            printf("%d\n", guard_ok(-1,sz-2));
        } else if (op == 'P') {
            int n; if (scanf("%d",&n)!=1) return 2;
            for (int i=0;i<512;i++) mem[i]=0xA5A5;
            unsigned short *ptr = mem+2;
            for (int i=0;i<n+1;i++){int v;if(scanf("%d",&v)!=1)return 2;ptr[i]=v;}
            /* entrees index -1..n-1 */
            A3EdgeUpsampleTest(ptr,n);
            for (int k=-2;k<=2*n-2;k++) printf("%d ",ptr[k+1]);
            printf("%d\n", guard_ok(-2,2*n-2));
        } else return 2;
    }
    return 0;
}
'''


def test_helpers(tmp):
    obj = os.path.join(tmp, 'harness_edge_helpers.o')
    subprocess.run([NASM, '-f', 'elf64', 'harness_edge_helpers.asm',
                    '-o', obj], cwd=HERE, check=True)
    csrc = os.path.join(tmp, 'helpers.c')
    open(csrc, 'w').write(HELPER_C)
    exe = os.path.join(tmp, 'helpers')
    subprocess.run(['gcc', '-O2', '-o', exe, csrc, obj], check=True)
    cmds, expected = [], []
    tx = [4, 8, 16, 32, 64]
    for w in tx:
        for h in tx:
            for ft in (0, 1):
                for delta in range(-95, 96):
                    cmds.append(f'S {w} {h} {ft} {delta}')
                    expected.append([ref_strength(w, h, ft, delta)])
                    cmds.append(f'U {w} {h} {ft} {delta}')
                    expected.append([ref_upsample_sel(w, h, ft, delta)])
    rng = random.Random(49)
    n_filt = 0
    for sz in list(range(1, 130)) + [129, 128, 65, 33]:
        for strength in range(4):
            buf = [rng.randrange(256) for _ in range(sz)]
            if sz % 17 == 0:
                buf = [0 if i % 2 else 255 for i in range(sz)]
            cmds.append(f"F {sz} {strength} " + ' '.join(map(str, buf)))
            expected.append(ref_edge_filter(list(buf), sz, strength) + [1])
            n_filt += 1
    n_up = 0
    for num_px in range(1, 17):
        for trial in range(30):
            buf = [rng.randrange(256) for _ in range(num_px + 1)]
            if trial == 0:
                buf = [0 if i % 2 else 255 for i in range(num_px + 1)]
            cmds.append(f"P {num_px} " + ' '.join(map(str, buf)))
            expected.append(ref_edge_upsample(buf, num_px) + [1])
            n_up += 1
    r = subprocess.run([exe], input='\n'.join(cmds) + '\n',
                       capture_output=True, text=True, timeout=60)
    assert r.returncode == 0, r.stderr[:300]
    lines = r.stdout.strip().split('\n')
    assert len(lines) == len(expected), (len(lines), len(expected))
    for i, (line, exp) in enumerate(zip(lines, expected)):
        got = [int(v) for v in line.split()]
        assert got == exp, (cmds[i][:80], got, exp)
    print(f'  helpers: force/selection {len(tx)**2*2*191*2} cas, '
          f'filtre {n_filt} cas (sz 1..129, forces 0..3), '
          f'upsample {n_up} cas (numPx 1..16), gardes memoire OK')


def write_corpus():
    os.makedirs(CORPUS_EDGE, exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        for name, w, h, kind, crf, cpu, pix in CASES:
            png = make_png(os.path.join(tmp, name + '.png'), w, h, kind)
            encode(png, os.path.join(CORPUS_EDGE, name + '.avif'),
                   crf, cpu, EDGE_OPTS, pix)
            print(name, 'ecrit')
    print(f'corpus_edge: {len(CASES)} fichiers dans {CORPUS_EDGE}')


def main():
    assert shutil.which('ffmpeg'), 'ffmpeg requis cote test'
    if '--write-corpus' in sys.argv:
        write_corpus()
        return
    with tempfile.TemporaryDirectory() as tmp:
        exe = build_harness(tmp)
        print('== helpers edge (asm vs reference spec) ==')
        test_helpers(tmp)

        print('== corpus contraint edge genere (libaom) ==')
        cov = Coverage()
        cases = CASES[:12] if QUICK else CASES
        for name, w, h, kind, crf, cpu, pix in cases:
            png = make_png(os.path.join(tmp, name + '.png'), w, h, kind)
            avif = encode(png, os.path.join(tmp, name + '.avif'),
                          crf, cpu, EDGE_OPTS, pix)
            check_edge_flags(avif)
            W, H, ref, trace = check_mae0(
                exe, avif, tmp, 'gray' if pix == 'gray' else 'yuv420p')
            assert (W, H) == (w, h)
            cov.add(trace)
            n_edge = sum(1 for t in trace if t[0] == 9)
            print(f'  {name}: MAE=0 ({w}x{h}) edge_tx={n_edge}')
        cov.report()
        if not QUICK:
            cov.assert_full()

        saved = sorted(glob.glob(os.path.join(CORPUS_EDGE, '*.avif')))
        if saved:
            print(f'== corpus_edge sauvegarde ({len(saved)} fichiers) ==')
            for p in saved:
                check_edge_flags(p)
                pix = 'gray' if '_gray' in os.path.basename(p) else 'yuv420p'
                check_mae0(exe, p, tmp, pix)
            print(f'  {len(saved)}/{len(saved)} MAE=0, flags edge OK')

        print('== differentiel edge on/off (meme image) ==')
        png = make_png(os.path.join(tmp, 'diff.png'), 128, 96, 'quad')
        a_on = encode(png, os.path.join(tmp, 'diff_on.avif'), 28, 2,
                      EDGE_OPTS)
        a_off = encode(png, os.path.join(tmp, 'diff_off.avif'), 28, 2,
                       NOEDGE_OPTS)
        r_off = parse_avif(open(a_off, 'rb').read())[0]
        assert r_off['enable_intra_edge_filter'] == 0
        _, _, ref_on, tr_on = check_mae0(exe, a_on, tmp)
        _, _, ref_off, tr_off = check_mae0(exe, a_off, tmp)
        assert ref_on != ref_off, 'references identiques: corpus insensible'
        assert any(t[0] == 9 for t in tr_on)
        assert not any(t[0] == 9 for t in tr_off)
        ndiff = sum(1 for a, b in zip(ref_on, ref_off) if a != b)
        print(f'  references dav1d differentes sur {ndiff} octets, '
              f'asm MAE=0 dans les deux cas')

        print('== combine filter-intra (decode exact) ==')
        for label, opts in [
                ('filter-intra=1 edge=1',
                 EDGE_OPTS.replace('enable-filter-intra=0',
                                   'enable-filter-intra=1')),
                ('filter-intra=1 edge=0',
                 NOEDGE_OPTS.replace('enable-filter-intra=0',
                                     'enable-filter-intra=1'))]:
            png = make_png(os.path.join(tmp, 'comb.png'), 128, 96, 'quad')
            avif = encode(png, os.path.join(tmp, 'comb.avif'), 28, 4, opts)
            check_mae0(exe, avif, tmp)
            print(f'  {label}: MAE=0')
        print('== refus propres (jamais de faux pixel) ==')
        # v50 : CDEF sequence=1 decode exact
        png = make_png(os.path.join(tmp, 'cdef.png'), 128, 96, 'quad')
        avif = encode(png, os.path.join(tmp, 'cdef.avif'), 28, 4,
                      EDGE_OPTS.replace('enable-cdef=0', 'enable-cdef=1'))
        check_mae0(exe, avif, tmp)
        print('  cdef sequence=1: MAE=0 (CDEF accepte v50)')
        # v51 : restoration sequence=1 decode exact (ex-refus)
        png = make_png(os.path.join(tmp, 'resto.png'), 128, 96, 'quad')
        avif = encode(png, os.path.join(tmp, 'resto.avif'), 28, 4,
                      EDGE_OPTS.replace('enable-restoration=0',
                                        'enable-restoration=1'))
        check_mae0(exe, avif, tmp)
        print('  restoration sequence=1: MAE=0 (accepte v51)')
        # v55 : SCT (checker palette) decode exact (ex-refus)
        png = make_png(os.path.join(tmp, 'ref.png'), 128, 96, 'checker')
        avif = encode(png, os.path.join(tmp, 'ref.avif'), 28, 4, EDGE_OPTS)
        check_mae0(exe, avif, tmp)
        print('  SCT (checker): MAE=0 (accepte v55)')
        # v50 fusion : deblocking decode exact (niveaux LF non nuls
        # ou non, MAE=0 exige dans les deux cas).
        png = make_png(os.path.join(tmp, 'lf.png'), 128, 96, 'quad')
        avif = encode(png, os.path.join(tmp, 'lf.avif'), 28, 4,
                      EDGE_OPTS.replace('loopfilter-control=0',
                                        'loopfilter-control=1'))
        r = parse_avif(open(avif, 'rb').read())[0]
        code, w, h, yuv, _ = run_asm(exe, avif, tmp)
        check_mae0(exe, avif, tmp)
        print(f"  deblock lf={r['lf_levels']}: MAE=0 (accepte v50)")

        print('== non-regression corpus_phase2 (edge off) ==')
        for p in sorted(glob.glob(os.path.join(CORPUS2, '*.avif'))):
            _, _, _, trace = check_mae0(exe, p, tmp)
            assert not any(t[0] == 9 for t in trace), p
            print(f'  {os.path.basename(p)}: MAE=0')

        print('== corpus phase1 : exact ou refus propre ==')
        decoded = refused = real_dec = real_ref = 0
        for p in sorted(glob.glob(os.path.join(CORPUS1, '*.avif'))):
            code, w, h, yuv, _ = run_asm(exe, p, tmp)
            real = os.path.basename(p).startswith('real_')
            if code != 0:
                assert code in (1, 2, 3) or code >= 100, (p, code)
                refused += 1
                real_ref += real
                continue
            try:
                ref = ffmpeg_native_reduced(p)  # v51 natif
            except subprocess.CalledProcessError:
                # v50 : syn_* conteneur (extents...) decode par notre
                # parseur mais inouvrable par ffmpeg : aucune reference
                # pixel possible, comptabilise a part (jamais un reel)
                assert os.path.basename(p).startswith('syn_'), \
                    f'{p}: asm decode, ffmpeg refuse'
                print(f'  {os.path.basename(p)}: decode asm, '
                      f'ffmpeg inouvrable (synthetique conteneur)')
                decoded += 1
                continue
            mae = sum(abs(a - b) for a, b in zip(yuv, ref)) / max(len(ref), 1)
            assert mae == 0 and len(yuv) == len(ref), (p, mae)
            decoded += 1
            real_dec += real
        print(f'  phase1: {decoded} decodes (exact vs dav1d sauf syn conteneur sans ref), {refused} refuses '
              f'(reels: {real_dec} decodes, {real_ref} refuses)')

        print('== fuzz mutations/troncatures (aucun crash) ==')
        rng = random.Random(49)
        fuzz = os.path.join(tmp, 'fuzz.avif')
        sources = []
        png = make_png(os.path.join(tmp, 'fz.png'), 128, 96, 'quad')
        sources.append(open(encode(png, os.path.join(tmp, 'fz.avif'),
                                   28, 2, EDGE_OPTS), 'rb').read())
        sources.append(open(os.path.join(CORPUS2, 'subset_64x48.avif'),
                            'rb').read())
        n = 150 if QUICK else 500
        for trial in range(n):
            data = bytearray(sources[trial % len(sources)])
            if trial % 3 == 0:
                data = data[:rng.randrange(len(data) + 1)]
            else:
                for _ in range(rng.randrange(1, 9)):
                    if data:
                        data[rng.randrange(len(data))] = rng.randrange(256)
            open(fuzz, 'wb').write(bytes(data))
            code, w, h, yuv, _ = run_asm(exe, fuzz, tmp)
            assert code in (0, 1, 2, 3) or code >= 100, (trial, code)
        print(f'  fuzz: {n} cas sans crash (edge + subset)')

        print('== assemblage win64 (avif+avif2+tables+avif3) ==')
        stub = os.path.join(tmp, 'stub.asm')
        with open(stub, 'w') as f:
            f.write('bits 64\ndefault rel\nglobal Av1TileDecode\n')
            for inc in ('avif.inc', 'avif2.inc', 'av1_tables.inc',
                        'avif3.inc'):
                f.write(f'%include "{ROOT}/{inc}"\n')
        subprocess.run([NASM, '-f', 'win64', stub, '-o',
                        os.path.join(tmp, 'stub.obj')], check=True)
        print('  win64: objet assemble OK')
    print('OK')


if __name__ == '__main__':
    main()
