#!/usr/bin/env python3
"""Preuve v50 CDEF AV1 (integre, fusion deblock+CDEF).

Corpus contraint libaom : enable-cdef=1, loopfilter-control=0
(deblocking OFF, niveaux LF verifies [0,0,0,0]), enable-restoration=0,
filter-intra/edge acceptes (v49), sb-size=64, palette/intrabc off.
Chaque fichier : flags + cdef_bits/damping/forces verifies par le
parseur Python independant ref_avif.py, MAE=0 contre ffmpeg/libdav1d,
traces type10 (cdef_idx lus par cellule 64x64, L(cdef_bits)) et
type11 (blocs 8x8 filtres : direction, var, forces) comptabilisees.

Differentiel CDEF on/off (memes motifs, references dav1d differentes,
MAE=0 des deux cotes). Deblock actif (seul et avec CDEF) decode exact
v50 fusion ; negatif : restoration active => refus propre code 1.
Helpers asm vs reference Python spec 7.15 : constrain exhaustif,
direction sur blocs aleatoires, processus complet sur plans
synthetiques (idx=-1, 4 MI skip, forces nulles, bords, mono/420).
Wrapper DecodeAvifNative BGRA exact, corpus reel 27 mesure,
fuzz mutations/troncatures sans crash.

ffmpeg/libaom/Pillow cote test uniquement, rien dans le produit.
Lancer : python3 tests/avif/test_avif_cdef.py [--quick] [--write-corpus]
"""
import glob, math, os, random, shutil, subprocess, sys, tempfile
from collections import Counter

HERE = os.path.dirname(os.path.abspath(__file__))
PROJ = os.path.join(HERE, '..', '..')
sys.path.insert(0, HERE)
from ref_avif import parse_avif  # noqa: E402
import test_filter_intra as fi_mod  # noqa: E402

QUICK = '--quick' in sys.argv
STORED = os.path.join(HERE, 'corpus_cdef')
CDEF_OPTS = ('enable-cdef=1:enable-restoration=0:enable-filter-intra=1:'
             'enable-intra-edge-filter=1:loopfilter-control=0:sb-size=64')


# ---------- motifs (quad/bands/half/flatnoise/edges + ceux de fi) ----------
def pattern(name, w, h, amp=0):
    if name in ('sinus', 'walk', 'rects', 'blobs', 'diag', 'hramp',
                'vramp'):
        return fi_mod.pattern(name, w, h, amp)
    from PIL import Image
    im = Image.new('RGB', (w, h)); px = im.load()
    rng = random.Random(3); nrng = random.Random(7)
    for y in range(h):
        for x in range(w):
            if name == 'quad':
                q = (x >= w // 2) + 2 * (y >= h // 2)
                if q == 0:
                    v = 128 + 110 * math.sin((x + 2 * y) / 7)
                    r, g, b = v, 255 - v, x * 255 // max(w - 1, 1)
                elif q == 1:
                    v = x * 255 // max(w - 1, 1); r, g, b = v, v, v
                elif q == 2:
                    v = ((x // 8) + (y // 8)) % 2 * 200 + 30
                    r, g, b = v, 255 - v, 128
                else:
                    r, g, b = (rng.randrange(256), rng.randrange(256),
                               rng.randrange(256))
            elif name == 'bands':
                q = min(7, x * 8 // max(w, 1)) + (8 if y >= h // 2 else 0)
                if q % 4 == 0:
                    v = 128 + 110 * math.sin((x + 2 * y) / (5 + q))
                    r, g, b = v, 255 - v, x * 255 // max(w - 1, 1)
                elif q % 4 == 1:
                    v = x * 255 // max(w - 1, 1); r, g, b = v, v, 255 - v
                elif q % 4 == 2:
                    v = ((x // (4 + q)) + (y // 8)) % 2 * 200 + 30
                    r, g, b = v, 255 - v, 128
                else:
                    r, g, b = (rng.randrange(256), rng.randrange(256),
                               rng.randrange(256))
            elif name == 'half':
                if x < w // 2:
                    r, g, b = 180, 90, 40
                else:
                    v = 128 + 110 * math.sin((x + 2 * y) / 7)
                    r, g, b = v, 255 - v, x * 255 // max(w - 1, 1)
            elif name == 'flatnoise':
                base = 200 if x < w // 2 else 40
                r = g = b = base
            elif name == 'edges':
                v = 255 if (x // 16 + y // 16) % 2 else 0
                r, g, b = v, 128, 255 - v
            else:
                raise ValueError(name)
            if amp:
                n = nrng.randint(-amp, amp)
                r, g, b = r + n, g + n, b + n
            px[x, y] = tuple(int(max(0, min(255, c))) for c in (r, g, b))
    return im


def encode(tmp, name, pat, w, h, crf, opts=CDEF_OPTS, pix='yuv420p',
           cpu=2, amp=10):
    png = os.path.join(tmp, name + '.png')
    pattern(pat, w, h, amp).save(png)
    avif = os.path.join(tmp, name + '.avif')
    subprocess.run(['ffmpeg', '-y', '-v', 'error', '-i', png,
                    '-frames:v', '1', '-c:v', 'libaom-av1',
                    '-still-picture', '1', '-cpu-used', str(cpu),
                    '-pix_fmt', pix, '-crf', str(crf),
                    '-enable-palette', '0', '-enable-intrabc', '0',
                    '-aom-params', opts, avif], check=True)
    return avif


def check_flags(path):
    r = parse_avif(open(path, 'rb').read())[0]
    assert r['enable_cdef'] == 1, (path, 'cdef sequence != 1')
    assert r['enable_restoration'] == 0, path
    assert r['lf_levels'] == [0, 0, 0, 0], (path, 'deblock', r['lf_levels'])
    assert r['allow_sct'] == 0 and r['allow_intrabc'] == 0, path
    assert r['use128'] == 0 and r['tile_cols'] == 1 and \
        r['tile_rows'] == 1, path
    assert 0 <= r['cdef_bits'] <= 3 and 3 <= r['cdef_damping'] <= 6, r
    return r


def strengths_of(r, idx):
    """(y_pri, y_sec, uv_pri, uv_sec) du jeu idx selon ref_avif."""
    s = r['cdef_strengths']
    if r['mono']:
        y = s[idx] if idx < len(s) else (0, 0)
        return y[0], y[1], 0, 0
    y, uv = s[2 * idx], s[2 * idx + 1]
    return y[0], y[1], uv[0], uv[1]


def check_cdef(exe, path, tmp, pix='yuv420p'):
    r = check_flags(path)
    ref = fi_mod.ffmpeg_yuv(path, pix)
    code, w, h, yuv, trace = fi_mod.run_asm(exe, path, tmp)
    assert code == 0, (path, code)
    assert len(yuv) == len(ref), (path, len(yuv), len(ref))
    mae = sum(abs(a - b) for a, b in zip(yuv, ref)) / len(ref)
    assert mae == 0, path
    t10 = [t for t in trace if t[0] == 10]
    t11 = [t for t in trace if t[0] == 11]
    cells = ((w + 63) // 64) * ((h + 63) // 64)
    assert 0 < len(t10) <= cells, (path, len(t10), cells)
    for t in t10:
        assert t[4] == r['cdef_bits'] and t[5] == r['cdef_damping'], t
        assert 0 <= t[3] < (1 << r['cdef_bits']), t
        packed = t[6] & 0xFFFFFFFF
        got = (packed & 255, (packed >> 8) & 255,
               (packed >> 16) & 255, (packed >> 24) & 255)
        assert got == strengths_of(r, t[3]), (path, t, got)
    if len(trace) < 1048576:  # trace non tronquee par le harnais
        expect11 = len(t10) * 64
        # cellules de bord : blocs 8x8 dans l'etendue MI, pas w/h
        mi_cols = 2 * ((w + 7) // 8); mi_rows = 2 * ((h + 7) // 8)
        expect11 = sum(1 for t in t10
                       for rr in range(t[1], min(t[1] + 16, mi_rows), 2)
                       for cc in range(t[2], min(t[2] + 16, mi_cols), 2))
        assert len(t11) == expect11, (path, len(t11), expect11)
    print(f"{os.path.basename(path)}: MAE=0 ({w}x{h}) "
          f"bits={r['cdef_bits']} damp={r['cdef_damping']} "
          f"forces={r['cdef_strengths']} idx_lus={len(t10)}/{cells} "
          f"blocs8x8={len(t11)}")
    return r, t10, t11


# ---------- reference Python spec 7.15 (helpers) ----------
DIV = [0, 840, 420, 280, 210, 168, 140, 120, 105]
DIRS = [((-1, 1), (-2, 2)), ((0, 1), (-1, 2)), ((0, 1), (0, 2)),
        ((0, 1), (1, 2)), ((1, 1), (2, 2)), ((1, 0), (2, 1)),
        ((1, 0), (2, 0)), ((1, 0), (2, -1))]
PRI_TAPS = [(4, 2), (3, 3)]
SEC_TAPS = [(2, 1), (2, 1)]


def ref_constrain(diff, thr, damp):
    if not thr:
        return 0
    adj = max(0, damp - (thr.bit_length() - 1))
    mag = max(0, min(abs(diff), thr - (abs(diff) >> adj)))
    return -mag if diff < 0 else mag


def ref_direction(blk):  # blk : 8 lignes de 8 echantillons
    partial = [[0] * 15 for _ in range(8)]
    for i in range(8):
        for j in range(8):
            x = blk[i][j] - 128
            partial[0][i + j] += x
            partial[1][i + j // 2] += x
            partial[2][i] += x
            partial[3][3 + i - j // 2] += x
            partial[4][7 + i - j] += x
            partial[5][3 - i // 2 + j] += x
            partial[6][j] += x
            partial[7][i // 2 + j] += x
    cost = [0] * 8
    for d in (2, 6):
        cost[d] = sum(partial[d][i] ** 2 for i in range(8)) * DIV[8]
    for d in (0, 4):
        cost[d] = sum((partial[d][i] ** 2 + partial[d][14 - i] ** 2)
                      * DIV[i + 1] for i in range(7)) \
            + partial[d][7] ** 2 * DIV[8]
    for d in (1, 3, 5, 7):
        cost[d] = sum(partial[d][3 + j] ** 2 for j in range(5)) * DIV[8] \
            + sum((partial[d][j] ** 2 + partial[d][10 - j] ** 2)
                  * DIV[2 * j + 2] for j in range(3))
    best, ydir = 0, 0
    for i in range(8):
        if cost[i] > best:
            best, ydir = cost[i], i
    return ydir, (best - cost[(ydir + 4) & 7]) >> 10


def ref_cdef_process(mi_cols, mi_rows, mono, damping, strengths, idxgrid,
                     skips, planes):
    """planes : [Y,U,V] listes de bytearray (stride, hauteur paddee).
    Retourne les plans filtres (copie). Spec 7.15, tuile unique."""
    # v51 : stride chroma (mi_cols*4>>1)+64
    strides = [mi_cols * 4 + 64, mi_cols * 2 + 64, mi_cols * 2 + 64]
    src = [bytes(p) for p in planes]
    dst = [bytearray(p) for p in planes]
    ncol = (mi_cols + 15) // 16

    def filt(plane, r, c, pri, sec, damp, direction):
        sub = 0 if plane == 0 else 1
        x0, y0 = (c * 4) >> sub, (r * 4) >> sub
        w = h = 8 >> sub
        stride = strides[plane]
        for i in range(h):
            for j in range(w):
                x = src[plane][(y0 + i) * stride + x0 + j]
                mn = mx = x; total = 0
                for k in range(2):
                    for sign in (-1, 1):
                        for d, thr, taps in (
                                (direction, pri, PRI_TAPS),
                                ((direction - 2) & 7, sec, SEC_TAPS),
                                ((direction + 2) & 7, sec, SEC_TAPS)):
                            dy, dx = DIRS[d][k]
                            y = y0 + i + sign * dy
                            xx = x0 + j + sign * dx
                            cr = (y << sub) >> 2
                            cc = (xx << sub) >> 2
                            if 0 <= cr < mi_rows and 0 <= cc < mi_cols:
                                p = src[plane][y * stride + xx]
                                total += taps[pri & 1][k] * \
                                    ref_constrain(p - x, thr, damp)
                                mn = min(mn, p); mx = max(mx, p)
                v = x + ((8 + total - (1 if total < 0 else 0)) >> 4)
                dst[plane][(y0 + i) * stride + x0 + j] = \
                    max(mn, min(mx, v))

    for r in range(0, mi_rows, 2):
        for c in range(0, mi_cols, 2):
            idx = idxgrid[(r // 16) * ncol + c // 16]
            if idx == -1:
                continue
            y_pri, y_sec, uv_pri, uv_sec = strengths[idx]
            if skips[r * mi_cols + c] and skips[(r + 1) * mi_cols + c] \
                    and skips[r * mi_cols + c + 1] \
                    and skips[(r + 1) * mi_cols + c + 1]:
                continue
            blk = [[src[0][(r * 4 + i) * strides[0] + c * 4 + j]
                    for j in range(8)] for i in range(8)]
            ydir, var = ref_direction(blk)
            if var:
                var_str = min((var >> 6).bit_length() - 1, 12) \
                    if var >> 6 else 0
                pri_adj = (y_pri * (4 + var_str) + 8) >> 4
            else:
                pri_adj = 0
            filt(0, r, c, pri_adj, y_sec, damping,
                 0 if y_pri == 0 else ydir)
            if not mono:
                d = 0 if uv_pri == 0 else ydir
                filt(1, r, c, uv_pri, uv_sec, damping - 1, d)
                filt(2, r, c, uv_pri, uv_sec, damping - 1, d)
    return dst


HELPER_C = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int CdefConstrainWrap(int,int,int);
int CdefDirectionWrap(void*,int,int,int*);
void CdefProcessWrap(void*);
/* offsets etat avif3.inc (ST_*) et info avif.inc */
static unsigned char state[1024];
static unsigned char info[4096];
/* v51 : plans uint16 natifs (valeurs 8 bits ici) */
static unsigned short plane0[300000], plane1[80000], plane2[80000];
static unsigned short src0[300000], src1[80000], src2[80000];
static unsigned char miarr[7*64*64];
static signed char idxgrid[64];
static void putq(int off, void *p){ memcpy(state+off,&p,8); }
static void putd(int off, int v){ memcpy(state+off,&v,4); }
int main(void){
    char op;
    while (scanf(" %c", &op) == 1) {
        if (op == 'C') {
            int diff, thr, damp;
            if (scanf("%d %d %d",&diff,&thr,&damp)!=3) return 2;
            printf("%d\n", CdefConstrainWrap(diff,thr,damp));
        } else if (op == 'D') {
            /* bloc 8x8 en (0,0) d'un plan stride 128 */
            memset(state,0,sizeof state); memset(plane0,0,sizeof plane0);
            for (int i=0;i<8;i++) for (int j=0;j<8;j++){
                int v; if (scanf("%d",&v)!=1) return 2;
                plane0[i*128+j]=(unsigned short)v;
            }
            putq(480, plane0);        /* ST_CDEF_SRC0 */
            putd(288, 128);           /* ST_STRIDE0 */
            putd(632, 8);             /* ST_DEPTH v51 */
            putd(648, 0);             /* ST_COEFFSHIFT */
            int var=-1;
            int dir=CdefDirectionWrap(state,0,0,&var);
            printf("%d %d\n", dir, var);
        } else if (op == 'P') {
            int micols, mirows, mono, damp;
            if (scanf("%d %d %d %d",&micols,&mirows,&mono,&damp)!=4)
                return 2;
            memset(state,0,sizeof state); memset(info,0,sizeof info);
            memset(miarr,0,sizeof miarr);
            int stride0=micols*4+64, h0=mirows*4+64;
            int stride1=micols*2+64, h1=mirows*2+64; /* v51 */
            for (int i=0;i<8;i++) for (int j=0;j<4;j++){
                int v; if (scanf("%d",&v)!=1) return 2;
                memcpy(info+580+(i*4+j)*4,&v,4);   /* AV_CDEF_STRENGTHS */
            }
            int ncol=(micols+15)/16, nrow=(mirows+15)/16;
            for (int i=0;i<ncol*nrow;i++){
                int v; if (scanf("%d",&v)!=1) return 2;
                idxgrid[i]=(signed char)v;
            }
            int min_=micols*mirows;
            for (int i=0;i<min_;i++){
                int v; if (scanf("%d",&v)!=1) return 2;
                miarr[3*min_+i]=(unsigned char)v;  /* table Skips */
            }
            unsigned short *planes[3]={plane0,plane1,plane2};
            int sizes[3]={stride0*h0,stride1*h1,stride1*h1};
            for (int pl=0;pl<3;pl++)
                for (int i=0;i<sizes[pl];i++){
                    int v; if (scanf("%d",&v)!=1) return 2;
                    planes[pl][i]=(unsigned short)v;
                }
            putq(64, info);           /* ST_INFO */
            putd(132, micols);        /* ST_MI_COLS */
            putd(136, mirows);        /* ST_MI_ROWS */
            putd(140, mono);          /* ST_MONO */
            putq(264, plane0); putq(272, plane1); putq(280, plane2);
            putd(288, stride0); putd(292, stride1);
            putq(296, miarr);         /* ST_MIARR */
            putd(452, 1);             /* ST_CDEF_EN */
            putd(460, damp);          /* ST_CDEF_DAMP */
            putq(464, idxgrid);       /* ST_CDEF_IDX */
            putd(472, ncol); putd(476, nrow);
            putq(480, src0); putq(488, src1); putq(496, src2);
            putd(632, 8);             /* ST_DEPTH v51 */
            putd(636, mono?0:1);      /* ST_SUBX */
            putd(640, mono?0:1);      /* ST_SUBY */
            putd(644, 255);           /* ST_CLIPMAX */
            putd(648, 0);             /* ST_COEFFSHIFT */
            putd(652, 128);           /* ST_MID */
            putd(656, h1);            /* ST_PHEIGHT1 */
            CdefProcessWrap(state);
            for (int pl=0;pl<3;pl++){
                for (int i=0;i<sizes[pl];i++) printf("%d ", planes[pl][i]);
                printf("\n");
            }
        } else return 2;
    }
    return 0;
}
'''


def test_helpers(tmp):
    obj = os.path.join(tmp, 'harness_cdef_helpers.o')
    subprocess.run([fi_mod.NASM, '-f', 'elf64',
                    'harness_cdef_helpers.asm', '-o', obj],
                   cwd=HERE, check=True)
    csrc = os.path.join(tmp, 'cdef_helpers.c')
    open(csrc, 'w').write(HELPER_C)
    exe = os.path.join(tmp, 'cdef_helpers')
    subprocess.run(['gcc', '-O2', '-o', exe, csrc, obj], check=True)
    cmds, expected = [], []
    # constrain exhaustif (damping chroma 2..5 et luma 3..6 inclus)
    for thr in list(range(0, 21)):
        for damp in range(0, 9):
            for diff in range(-255, 256, 7):
                cmds.append(f'C {diff} {thr} {damp}')
                expected.append([ref_constrain(diff, thr, damp)])
    n_constr = len(cmds)
    rng = random.Random(50)
    # direction : blocs aleatoires, constants, gradients, damier
    blocks = []
    for t in range(300):
        if t % 5 == 0:
            v = rng.randrange(256); blk = [[v] * 8 for _ in range(8)]
        elif t % 5 == 1:
            blk = [[(i * 37 + j * 17) % 256 for j in range(8)]
                   for i in range(8)]
        elif t % 5 == 2:
            blk = [[255 if (i + j) % 2 else 0 for j in range(8)]
                   for i in range(8)]
        else:
            blk = [[rng.randrange(256) for _ in range(8)]
                   for _ in range(8)]
        blocks.append(blk)
        cmds.append('D ' + ' '.join(str(blk[i][j])
                                     for i in range(8) for j in range(8)))
        expected.append(list(ref_direction(blk)))
    # processus complet synthetique
    n_proc = 0
    for trial in range(60):
        mi_cols = rng.choice([2, 4, 6, 16, 18, 32, 34])
        mi_rows = rng.choice([2, 4, 14, 16, 20, 32])
        mono = trial % 4 == 3
        damp = rng.randint(3, 6)
        strengths = [(rng.choice([0, 1, 2, 5, 10, 15]),
                      rng.choice([0, 1, 2, 4]),
                      rng.choice([0, 1, 3, 7, 13]),
                      rng.choice([0, 1, 2, 4])) for _ in range(8)]
        if trial % 7 == 0:
            strengths[0] = (0, 0, 0, 0)
        ncol = (mi_cols + 15) // 16; nrow = (mi_rows + 15) // 16
        idxgrid = [rng.choice([-1, 0, 0, 1, 2, 7])
                   for _ in range(ncol * nrow)]
        skips = [1 if rng.random() < 0.35 else 0
                 for _ in range(mi_cols * mi_rows)]
        strides = [mi_cols * 4 + 64, mi_cols * 2 + 64, mi_cols * 2 + 64]
        heights = [mi_rows * 4 + 64, mi_rows * 2 + 64, mi_rows * 2 + 64]
        planes = [bytearray(rng.randrange(256)
                             for _ in range(strides[p] * heights[p]))
                  for p in range(3)]
        exp = ref_cdef_process(mi_cols, mi_rows, mono, damp, strengths,
                               idxgrid, skips, planes)
        parts = [f'P {mi_cols} {mi_rows} {int(mono)} {damp}']
        parts += [str(v) for s in strengths for v in s]
        parts += [str(v) for v in idxgrid]
        parts += [str(v) for v in skips]
        for p in range(3):
            parts += [str(v) for v in planes[p]]
        cmds.append(' '.join(parts))
        for p in range(3):
            expected.append(list(exp[p]))
        n_proc += 1
    out = subprocess.run([exe], input='\n'.join(cmds) + '\n',
                         capture_output=True, text=True, timeout=120)
    assert out.returncode == 0, out.stderr[:500]
    lines = [list(map(int, ln.split())) for ln in out.stdout.splitlines()
             if ln.strip()]
    assert len(lines) == len(expected), (len(lines), len(expected))
    for i, (got, exp) in enumerate(zip(lines, expected)):
        assert got == exp, (i, got[:16], exp[:16])
    print(f'helpers spec: constrain {n_constr} cas, direction '
          f'{len(blocks)} blocs, processus {n_proc} plans synthetiques '
          f'(idx=-1/skip/forces nulles/bords/mono) : exacts')


CASES = [
    # nom, motif, w, h, crf, pix, cpu, bruit
    ('cdef_sinus128', 'sinus', 128, 96, 15, 'yuv420p', 2, 10),
    ('cdef_walk256', 'walk', 256, 192, 25, 'yuv420p', 2, 10),
    ('cdef_rects128', 'rects', 128, 96, 35, 'yuv420p', 2, 4),
    ('cdef_blobs128', 'blobs', 128, 96, 15, 'yuv420p', 2, 10),
    ('cdef_diag16', 'diag', 16, 16, 15, 'yuv420p', 2, 10),
    ('cdef_odd63x65', 'walk', 63, 65, 20, 'yuv420p', 2, 10),
    ('cdef_odd37x29', 'sinus', 37, 29, 25, 'yuv420p', 4, 10),
    ('cdef_gray64', 'sinus', 64, 48, 15, 'gray', 2, 10),
    ('cdef_grayquad256', 'quad', 256, 256, 30, 'gray', 2, 10),
    ('cdef_quad256', 'quad', 256, 256, 30, 'yuv420p', 2, 10),
    ('cdef_quad512', 'quad', 512, 384, 20, 'yuv420p', 2, 10),
    ('cdef_quad384c40', 'quad', 384, 384, 40, 'yuv420p', 2, 10),
    ('cdef_half256', 'half', 256, 192, 20, 'yuv420p', 2, 10),
    ('cdef_flat256', 'flatnoise', 256, 192, 20, 'yuv420p', 2, 3),
    ('cdef_crf5', 'walk', 64, 64, 5, 'yuv420p', 2, 10),
    ('cdef_crf63', 'sinus', 128, 96, 63, 'yuv420p', 2, 10),
    ('cdef_edges256', 'edges', 256, 192, 20, 'yuv420p', 2, 0),
]
if not QUICK:
    CASES += [
        ('cdef_bands512c50', 'bands', 512, 512, 50, 'yuv420p', 2, 10),
        ('cdef_bands1024', 'bands', 1024, 768, 20, 'yuv420p', 4, 10),
        ('cdef_quad640', 'quad', 640, 480, 15, 'yuv420p', 2, 6),
        ('cdef_walk512', 'walk', 512, 384, 30, 'yuv420p', 6, 10),
    ]
STORE_NAMES = {'cdef_sinus128', 'cdef_walk256', 'cdef_quad256',
               'cdef_quad512', 'cdef_grayquad256', 'cdef_odd63x65',
               'cdef_quad384c40', 'cdef_crf63'}


def main():
    assert shutil.which('ffmpeg'), 'ffmpeg requis cote test'
    write = '--write-corpus' in sys.argv
    with tempfile.TemporaryDirectory() as tmp:
        exe = fi_mod.build_harness(tmp)
        print('== corpus CDEF on, deblock off (libaom) ==')
        all_r, all10, all11 = [], [], []
        cdef_path = None
        for name, pat, w, h, crf, pix, cpu, amp in CASES:
            p = encode(tmp, name, pat, w, h, crf, pix=pix, cpu=cpu,
                       amp=amp)
            r, t10, t11 = check_cdef(exe, p, tmp,
                                     'gray' if pix == 'gray' else 'yuv420p')
            all_r.append(r); all10 += t10; all11 += t11
            if cdef_path is None:
                cdef_path = p
            if write and name in STORE_NAMES:
                os.makedirs(STORED, exist_ok=True)
                shutil.copy(p, os.path.join(STORED, name + '.avif'))
        bits = Counter(r['cdef_bits'] for r in all_r)
        damps = Counter(r['cdef_damping'] for r in all_r)
        idxs = Counter(t[3] for t in all10)
        dirs = Counter(t[4] for t in all11)
        ypri = Counter((t[6] & 0xFFFF) for t in all11)
        print(f'TOTAL CDEF: {len(CASES)} fichiers MAE=0, '
              f'cdef_bits={dict(sorted(bits.items()))}, '
              f'damping={dict(sorted(damps.items()))}, '
              f'idx lus={len(all10)} valeurs={dict(sorted(idxs.items()))}, '
              f'blocs8x8={len(all11)}, directions='
              f'{dict(sorted(dirs.items()))}')
        assert set(bits) >= {0, 1, 2}, bits
        assert set(damps) >= {3, 4, 5}, damps
        if not QUICK:
            assert 3 in bits and 6 in damps, (bits, damps)
        assert len(idxs) >= 4 and sum(idxs.values()) >= 100, idxs
        assert set(d for d in dirs if d >= 0) == set(range(8)), dirs
        assert any(t[5] > 0 for t in all11), 'var jamais > 0'
        assert any(v > 0 and v % 2 for v in ypri), 'pri ajuste impair'
        assert any(v > 0 and not v % 2 for v in ypri), 'pri ajuste pair'
        secs = set()
        for r in all_r:
            for i in range(1 << r['cdef_bits']):
                s = strengths_of(r, i)
                secs.add(s[1]); secs.add(s[3])
        assert 4 in secs, f'sec=4 (brut 3) jamais exerce: {secs}'

        stored = sorted(glob.glob(os.path.join(STORED, '*.avif')))
        if stored:
            print('== corpus_cdef stocke ==')
            for p in stored:
                pix = 'gray' if 'gray' in os.path.basename(p) else 'yuv420p'
                check_cdef(exe, p, tmp, pix)

        print('== differentiel CDEF on/off (meme motif) ==')
        for pat, w, h, crf in [('quad', 256, 256, 30),
                               ('sinus', 128, 96, 15)]:
            pon = encode(tmp, f'diff_{pat}_on', pat, w, h, crf)
            poff = encode(tmp, f'diff_{pat}_off', pat, w, h, crf,
                          opts=CDEF_OPTS.replace('enable-cdef=1',
                                                 'enable-cdef=0'))
            ron, _, _ = check_cdef(exe, pon, tmp)
            assert any(any(strengths_of(ron, i))
                       for i in range(1 << ron['cdef_bits'])), \
                'forces CDEF toutes nulles, differentiel vide'
            ref_on = fi_mod.ffmpeg_yuv(pon)
            ref_off = fi_mod.ffmpeg_yuv(poff)
            code, _, _, yuv_off, _ = fi_mod.run_asm(exe, poff, tmp)
            assert code == 0 and yuv_off == ref_off
            ndiff = sum(1 for a, b in zip(ref_on, ref_off) if a != b)
            print(f'  {pat}: references on/off differentes sur '
                  f'{ndiff} octets, MAE=0 des deux cotes')
            assert ndiff > 0

        print('== combinaisons FI/edge avec CDEF ==')
        for label, opts in [
                ('cdef seul (FI=0, edge=0)',
                 CDEF_OPTS.replace('enable-filter-intra=1',
                                   'enable-filter-intra=0')
                          .replace('enable-intra-edge-filter=1',
                                   'enable-intra-edge-filter=0')),
                ('cdef+FI (edge=0)',
                 CDEF_OPTS.replace('enable-intra-edge-filter=1',
                                   'enable-intra-edge-filter=0')),
                ('cdef+edge (FI=0)',
                 CDEF_OPTS.replace('enable-filter-intra=1',
                                   'enable-filter-intra=0'))]:
            p = encode(tmp, 'combo', 'quad', 256, 192, 20, opts=opts)
            check_cdef(exe, p, tmp)
            print(f'  {label}: MAE=0')

        print('== deblock+CDEF / deblock seul exact v50, resto v51 ==')
        for name, opts in [
                ('pos_deblock_cdef',
                 CDEF_OPTS.replace('loopfilter-control=0',
                                   'loopfilter-control=1')),
                ('pos_deblock_nocdef',
                 CDEF_OPTS.replace('enable-cdef=1', 'enable-cdef=0')
                          .replace('loopfilter-control=0',
                                   'loopfilter-control=1'))]:
            p = encode(tmp, name, 'sinus', 128, 96, 15, opts=opts)
            r = parse_avif(open(p, 'rb').read())[0]
            code, w, h, yuv, trace = fi_mod.run_asm(exe, p, tmp)
            print(f"{name}: code={code} lf={r['lf_levels']} "
                  f"cdef={r['enable_cdef']}")
            assert code == 0 and yuv == fi_mod.ffmpeg_yuv(p), name
            assert any(r['lf_levels'][:2]), (name, 'deblock inactif')
            assert any(t[0] == 12 for t in trace), (name, 'trace12')
        for name, opts in [
                ('neg_resto_cdef',
                 CDEF_OPTS.replace('enable-restoration=0',
                                   'enable-restoration=1'))]:
            p = encode(tmp, name, 'sinus', 128, 96, 15, opts=opts)
            r = parse_avif(open(p, 'rb').read())[0]
            code, w, h, yuv, trace = fi_mod.run_asm(exe, p, tmp)
            print(f"{name}: code={code} lf={r['lf_levels']} "
                  f"cdef={r['enable_cdef']} resto={r['enable_restoration']}")
            assert code == 0 and yuv == fi_mod.ffmpeg_yuv(p), \
                (name, code)  # v51 : restoration acceptee

        print('== helpers vs reference spec 7.15 ==')
        test_helpers(tmp)

        print('== wrapper DecodeAvifNative (BGRA exact) ==')
        from test_avif3 import build_wrapper_harness, ref_bgra, run_wrap
        wexe = build_wrapper_harness(tmp)
        cand = os.path.join(STORED, 'cdef_quad256.avif')
        p = cand if os.path.exists(cand) else cdef_path
        r = run_wrap(wexe, p, tmp)
        assert r['code'] == 1, r
        assert r['bgra'] == ref_bgra(fi_mod.ffmpeg_yuv(p), *r['src']), \
            'BGRA CDEF'
        print(f"  {os.path.basename(p)}: wrapper code=1 BGRA exact "
              f"detail={r['detail']}")

        print('== corpus reel 27 (wrapper) : debloques mesures ==')
        dec = ref = 0
        masks = Counter()
        for p in sorted(glob.glob(os.path.join(HERE, 'corpus',
                                               'real_*.avif'))):
            r = run_wrap(wexe, p, tmp)
            if r['code'] == 1:
                dec += 1
                code, w, h, yuv, trace = fi_mod.run_asm(exe, p, tmp)
                pr = parse_avif(open(p, 'rb').read())[0]
                # v51 : pix natif + reduction octets du harnais
                pix = {(0, 8): 'gray', (0, 10): 'gray10le',
                       (0, 12): 'gray12le', (1, 8): 'yuv420p',
                       (1, 10): 'yuv420p10le', (1, 12): 'yuv420p12le',
                       (2, 8): 'yuv422p', (2, 10): 'yuv422p10le',
                       (2, 12): 'yuv422p12le', (3, 8): 'yuv444p',
                       (3, 10): 'yuv444p10le',
                       (3, 12): 'yuv444p12le'}[(pr['chroma'],
                                                pr['depth'])]
                if pr['mc'] == 0 and not pr['mono']:  # v55 GBR
                    pix = 'gbrp' if pr['depth'] == 8 else 'gbrp%dle' % pr['depth']
                refyuv = fi_mod.ffmpeg_yuv(p, pix)
                if pr['depth'] > 8:
                    import struct as _st
                    sh = pr['depth'] - 8
                    refyuv = bytes((v + (1 << (sh - 1))) >> sh
                                   for v in _st.unpack(
                                       '<%dH' % (len(refyuv) // 2),
                                       refyuv))
                assert code == 0 and yuv == refyuv, \
                    (p, 'faux pixel corpus reel')
                print(f'  {os.path.basename(p)}: DECODE exact')
            else:
                ref += 1
                masks[r['diag'][1]] += 1
        print(f'corpus reel: {dec}/27 decodes, {ref}/27 refuses propres, '
              f'masques diag1 des refuses={dict(sorted(masks.items()))} '
              f'(128/512 jamais poses)')
        assert dec + ref == 27
        assert all(not (m & 128) for m in masks), 'bit CDEF encore pose'
        assert all(not (m & 512) for m in masks), 'bit deblock pose'

        print('== fuzz sur fichiers CDEF ==')
        rng = random.Random(50)
        fuzz = os.path.join(tmp, 'fuzz.avif')
        sources = [open(cdef_path, 'rb').read()]
        quad = os.path.join(STORED, 'cdef_quad256.avif')
        if os.path.exists(quad):
            sources.append(open(quad, 'rb').read())
        n = 200 if QUICK else 500
        for trial in range(n):
            src = sources[trial % len(sources)]
            data = bytearray(src)
            if trial % 3 == 0:
                data = data[:rng.randrange(len(data) + 1)]
            else:
                for _ in range(rng.randrange(1, 9)):
                    if data:
                        data[rng.randrange(len(data))] = rng.randrange(256)
            open(fuzz, 'wb').write(bytes(data))
            code, w, h, yuv, trace = fi_mod.run_asm(exe, fuzz, tmp)
            assert code in (0, 1, 2, 3) or code >= 100, (trial, code)
            r = run_wrap(wexe, fuzz, tmp)
            assert r['code'] in (0, 1, 2, 3, 4), (trial, r['code'])
        print(f'fuzz: {n} cas sans crash (tuile + wrapper)')
    print('OK')


if __name__ == '__main__':
    main()
