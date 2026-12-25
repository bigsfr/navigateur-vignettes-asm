#!/usr/bin/env python3
"""Preuve v51 (copie isolee avif-v51-chroma-depth) : chroma 4:2:2/4:4:4
et profondeurs 10/12 bits AV1 intra, MAE=0 plans natifs uint16 contre
ffmpeg/libdav1d, corpus genere libaom + corpus reel 27, fuzz.

Sous-ensemble : profils 0/1/2, 8/10/12 bits, mono/420/422/444 selon
profil, superbloc 64, 1 tuile, keyframe intra, deblocking 7.14 +
CDEF 7.15, filter-intra/edge, pas restoration/delta_lf/SCT/seg/
qmatrix/superres/grain/alpha/lossless, 4:4:0 refuse ; GBR
accepte depuis v55 (voir test_avif_v55_gbr.py).

Corpus genere : chaque combinaison chroma x profondeur (420 8/10/12,
422 8/10/12, 444 8/10/12, mono 8/10/12 si encodeur), motifs varies,
tailles impaires/petites/moyennes, crf varies, CDEF+deblock actifs
verifies par ref_avif.py, plus variantes CDEF/deblock off et balayage
crf 10/12 bits (validation tables quant Dc/Ac_Qlookup).
Reference : ffmpeg -c:v libdav1d, pix_fmt natif (yuv422p10le etc.),
comparaison echantillon par echantillon uint16, MAE et max = 0.
Wrapper DecodeAvifNative : BGRA exact par rapport a la conversion
documentee (reduction (v+arrondi)>>shift, nearest (x>>subx,y>>suby),
coefficients x256 601/709) recalculee depuis les plans dav1d.
Corpus reel : compte decode exact /27 et debloques seuls vs v50 (7).
Fuzz : mutations/troncatures deterministes sur 422/444 et 10/12 bits,
tuile + wrapper, aucun crash.

Lancer : python3 tests/avif/test_avif_v51_chroma_depth.py [--quick]
ffmpeg/libaom/Pillow cote test uniquement.
"""
import glob, os, random, shutil, struct, subprocess, sys, tempfile
from collections import Counter

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from ref_avif import parse_avif  # noqa: E402
import test_filter_intra as fi_mod  # noqa: E402
import test_avif_cdef as cdef_mod  # noqa: E402

QUICK = '--quick' in sys.argv
BOTH = ('enable-cdef=1:enable-restoration=0:enable-filter-intra=1:'
        'enable-intra-edge-filter=1:loopfilter-control=1:sb-size=64')
NOCDEF = BOTH.replace('enable-cdef=1', 'enable-cdef=0')
NOLF = BOTH.replace('loopfilter-control=1', 'loopfilter-control=0')
PLAIN = ('enable-cdef=0:enable-restoration=0:enable-filter-intra=1:'
         'enable-intra-edge-filter=1:loopfilter-control=0:sb-size=64')

PIX = {  # (chroma, depth) -> pix_fmt ffmpeg natif
    ('420', 8): 'yuv420p', ('420', 10): 'yuv420p10le',
    ('420', 12): 'yuv420p12le',
    ('422', 8): 'yuv422p', ('422', 10): 'yuv422p10le',
    ('422', 12): 'yuv422p12le',
    ('444', 8): 'yuv444p', ('444', 10): 'yuv444p10le',
    ('444', 12): 'yuv444p12le',
    ('mono', 8): 'gray', ('mono', 10): 'gray10le',
    ('mono', 12): 'gray12le',
}
CHROMA_OF = {0: 'mono', 1: '420', 2: '422', 3: '444', 4: '440'}


def pix_of(r):
    if r['mc'] == 0 and not r['mono']:  # v55 GBR natif
        return 'gbrp' if r['depth'] == 8 else 'gbrp%dle' % r['depth']
    return PIX[(CHROMA_OF[r['chroma']], r['depth'])]


def ffmpeg_native(path, pix):
    """Reference dav1d, plans natifs (uint16 si depth>8, sinon octets
    convertis en uint16 pour comparaison uniforme)."""
    out = subprocess.run(
        ['ffmpeg', '-v', 'error', '-filmgrain', '1', '-c:v', 'libdav1d', '-i', path,
         '-frames:v', '1', '-f', 'rawvideo', '-pix_fmt', pix, '-'],
        capture_output=True, check=True).stdout
    if pix.endswith('le'):
        return list(struct.unpack('<%dH' % (len(out) // 2), out))
    return list(out)


def build_harness51(tmp):
    obj = os.path.join(tmp, 'harness_avif3_v51.o')
    exe = os.path.join(tmp, 'harness_avif3_v51')
    subprocess.run([fi_mod.NASM, '-f', 'elf64', 'harness_avif3_v51.asm',
                    '-o', obj], cwd=HERE, check=True)
    subprocess.run(['ld', obj, '-o', exe], check=True)
    return exe


def run51(exe, path, tmp):
    out = os.path.join(tmp, 'out51.bin')
    r = subprocess.run([exe, path, out], capture_output=True, timeout=60)
    assert r.returncode == 0, (path, r.returncode, r.stderr[:200])
    d = open(out, 'rb').read()
    code, w, h, tl, depth, subx, suby, mono = struct.unpack(
        '<8I', d[:32])
    trace = [struct.unpack('<8i', d[len(d) - tl * 32 + i * 32:
                                     len(d) - tl * 32 + (i + 1) * 32])
             for i in range(tl)] if tl else []
    body = d[32:len(d) - tl * 32]
    samples = list(struct.unpack('<%dH' % (len(body) // 2), body)) \
        if code == 0 else []
    return dict(code=code, w=w, h=h, depth=depth, subx=subx, suby=suby,
                mono=mono, samples=samples, trace=trace)


def check_mae0(exe, path, tmp, label='', need_both=True):
    r = parse_avif(open(path, 'rb').read())[0]
    if need_both:
        assert r['enable_cdef'] == 1 and r['enable_restoration'] == 0, path
        assert any(r['lf_levels'][:2]), (path, 'deblock inactif',
                                         r['lf_levels'])
        assert any(any(s) for s in r['cdef_strengths']), \
            (path, 'forces CDEF nulles', r['cdef_strengths'])
    ref = ffmpeg_native(path, pix_of(r))
    got = run51(exe, path, tmp)
    assert got['code'] == 0, (path, got['code'], r)
    assert got['depth'] == r['depth'] and got['w'] == r['frame_w'] \
        and got['h'] == r['frame_h'], (path, got, r)
    assert len(got['samples']) == len(ref), \
        (path, len(got['samples']), len(ref))
    diffs = [abs(a - b) for a, b in zip(got['samples'], ref)]
    mae = sum(diffs) / len(ref) if ref else 0
    mx = max(diffs) if diffs else 0
    assert mae == 0 and mx == 0, (path, mae, mx)
    t11 = [t for t in got['trace'] if t[0] == 11]
    edges = [t for t in got['trace'] if t[0] == 12]
    print(f"{label or os.path.basename(path)}: MAE=0 max=0 "
          f"{r['frame_w']}x{r['frame_h']} {CHROMA_OF[r['chroma']]} "
          f"{r['depth']}b profil{r['seq_profile']} q={r['base_q']} "
          f"lf={r['lf_levels']} cdef_bits={r['cdef_bits']} "
          f"blocsCDEF={len(t11)} bordsLF={len(edges)}")
    return r, got, ref


def encode(tmp, name, pat, w, h, crf, pix, opts=BOTH, cpu=2, amp=10):
    return cdef_mod.encode(tmp, name, pat, w, h, crf, opts=opts,
                           pix=pix, cpu=cpu, amp=amp)


# nom, motif, w, h, crf, pix, opts, cpu, bruit
CASES = [
    # 444 8/10/12
    ('c444_8_quad128', 'quad', 128, 96, 30, 'yuv444p', BOTH, 2, 10),
    ('c444_8_sinus63x65', 'sinus', 63, 65, 25, 'yuv444p', BOTH, 2, 10),
    ('c444_10_walk128', 'walk', 128, 96, 35, 'yuv444p10le', BOTH, 2, 10),
    ('c444_10_bands192', 'bands', 192, 128, 40, 'yuv444p10le', BOTH, 4, 10),
    ('c444_12_quad128', 'quad', 128, 96, 30, 'yuv444p12le', BOTH, 2, 10),
    ('c444_12_sinus127x63', 'sinus', 127, 63, 30, 'yuv444p12le', BOTH, 2, 10),
    # 422 8/10/12
    ('c422_8_quad128', 'quad', 128, 96, 30, 'yuv422p', BOTH, 2, 10),
    ('c422_8_walk63x65', 'walk', 63, 65, 35, 'yuv422p', BOTH, 2, 10),
    ('c422_10_sinus128', 'sinus', 128, 96, 30, 'yuv422p10le', BOTH, 2, 10),
    ('c422_10_quad192', 'quad', 192, 128, 45, 'yuv422p10le', BOTH, 4, 10),
    ('c422_12_bands128', 'bands', 128, 96, 30, 'yuv422p12le', BOTH, 2, 10),
    ('c422_12_walk127x63', 'walk', 127, 63, 20, 'yuv422p12le', BOTH, 2, 10),
    # 420 10/12 (8 deja prouve v50, rappele)
    ('c420_8_quad128', 'quad', 128, 96, 30, 'yuv420p', BOTH, 2, 10),
    ('c420_10_quad128', 'quad', 128, 96, 30, 'yuv420p10le', BOTH, 2, 10),
    ('c420_10_sinus63x65', 'sinus', 63, 65, 20, 'yuv420p10le', BOTH, 2, 10),
    ('c420_12_walk128', 'walk', 128, 96, 35, 'yuv420p12le', BOTH, 2, 10),
    ('c420_12_bands192', 'bands', 192, 128, 20, 'yuv420p12le', BOTH, 4, 10),
    # mono 10/12
    ('mono_10_quad128', 'quad', 128, 96, 30, 'gray10le', BOTH, 2, 10),
    ('mono_12_sinus128', 'sinus', 128, 96, 35, 'gray12le', BOTH, 2, 10),
    # variantes filtres off / plain, petites tailles
    ('c444_10_nocdef', 'quad', 128, 96, 30, 'yuv444p10le', NOCDEF, 2, 10),
    ('c422_12_nolf', 'sinus', 128, 96, 30, 'yuv422p12le', NOLF, 2, 10),
    ('c444_12_plain', 'walk', 96, 80, 35, 'yuv444p12le', PLAIN, 2, 10),
    ('c422_8_16x16', 'quad', 16, 16, 30, 'yuv422p', BOTH, 2, 10),
    ('c444_8_16x16', 'quad', 16, 16, 30, 'yuv444p', BOTH, 2, 10),
    ('c444_10_64x48', 'bands', 64, 48, 20, 'yuv444p10le', BOTH, 2, 10),
    ('c422_10_33x17', 'sinus', 33, 17, 15, 'yuv422p10le', BOTH, 2, 10),
]
if not QUICK:
    CASES += [
        ('c444_8_bands256', 'bands', 256, 192, 35, 'yuv444p', BOTH, 4, 10),
        ('c422_8_quad256', 'quad', 256, 192, 40, 'yuv422p', BOTH, 4, 10),
        ('c444_12_walk256', 'walk', 256, 192, 45, 'yuv444p12le', BOTH, 4, 10),
        ('c422_12_quad256', 'quad', 256, 192, 30, 'yuv422p12le', BOTH, 4, 10),
        ('c420_12_quad256', 'quad', 256, 192, 30, 'yuv420p12le', BOTH, 4, 10),
        ('c444_10_edges128', 'quad', 128, 96, 30, 'yuv444p10le', BOTH, 2, 6),
        ('c422_10_rects128', 'rects', 128, 96, 25, 'yuv422p10le', BOTH, 2, 10),
        ('c444_8_flatnoise', 'walk', 128, 96, 35, 'yuv444p', BOTH, 2, 10),
        ('c422_12_half128', 'half', 128, 96, 35, 'yuv422p12le', BOTH, 2, 6),
        ('mono_12_quad192', 'quad', 192, 128, 40, 'gray12le', BOTH, 4, 10),
    ]


def ref_bgra16(samples, r):
    """Conversion documentee recalculee depuis les plans natifs dav1d."""
    w, h, depth = r['frame_w'], r['frame_h'], r['depth']
    subx, suby, mono = r['subsx'], r['subsy'], r['mono']
    if mono:
        subx = suby = 0
    cw = (w + 1) // 2 if subx else w
    ch = (h + 1) // 2 if suby else h
    Y = samples[:w * h]
    U = samples[w * h:w * h + cw * ch]
    V = samples[w * h + cw * ch:w * h + 2 * cw * ch]
    shift = depth - 8
    rnd = (1 << (shift - 1)) if shift else 0

    def red(v):
        return (v + rnd) >> shift if shift else v

    mc, full = r['mc'], r['full_range']
    if mc == 0 and not mono:  # v55 identite : plans G,B,R sans matrice
        out = bytearray()
        for i in range(w * h):
            out += bytes((min(255, red(U[i])), min(255, red(Y[i])),
                          min(255, red(V[i])), 255))
        return bytes(out)
    if full:
        cy, yoff = 256, 0
        crv, cgu, cgv, cbu = (403, -48, -120, 475) if mc == 1 \
            else (359, -88, -183, 454)
    else:
        cy, yoff = 298, 16
        crv, cgu, cgv, cbu = (459, -55, -136, 541) if mc == 1 \
            else (409, -100, -208, 517)

    def clip(v):
        return 0 if v < 0 else 255 if v > 255 else v

    out = bytearray()
    for yy in range(h):
        for xx in range(w):
            base = cy * (red(Y[yy * w + xx]) - yoff)
            if mono:
                u = v = 0
            else:
                ci = (yy >> suby) * cw + (xx >> subx)
                u, v = red(U[ci]) - 128, red(V[ci]) - 128
            rr = clip((base + crv * v + 128) >> 8)
            gg = clip((base + cgu * u + cgv * v + 128) >> 8)
            bb = clip((base + cbu * u + 128) >> 8)
            out += bytes((bb, gg, rr, 255))
    return bytes(out)


def main():
    assert shutil.which('ffmpeg'), 'ffmpeg requis cote test'
    with tempfile.TemporaryDirectory() as tmp:
        exe = build_harness51(tmp)
        print('== corpus genere chroma x profondeur (CDEF+deblock) ==')
        combo = Counter()
        paths = {}
        for name, pat, w, h, crf, pix, opts, cpu, amp in CASES:
            try:
                p = encode(tmp, name, pat, w, h, crf, pix, opts, cpu, amp)
            except subprocess.CalledProcessError:
                print(f'{name}: encodeur refuse {pix} {w}x{h}, saute')
                continue
            paths[name] = p
            r, got, ref = check_mae0(exe, p, tmp, name,
                                     need_both=(opts == BOTH))
            combo[(CHROMA_OF[r['chroma']], r['depth'])] += 1
        print('combinaisons MAE=0:', dict(sorted(combo.items())),
              'total', sum(combo.values()))
        for chroma in ('420', '422', '444'):
            for depth in (8, 10, 12):
                assert combo[(chroma, depth)] >= 1, (chroma, depth)
        assert combo[('mono', 10)] >= 1 and combo[('mono', 12)] >= 1

        print('== balayage crf 10/12 bits (tables quant) ==')
        qs = set()
        for pix, tag in [('yuv444p10le', 'q10'), ('yuv422p12le', 'q12'),
                         ('yuv420p12le', 'q420_12')]:
            crfs = range(5, 64, 7) if QUICK else range(2, 64, 4)
            for crf in crfs:
                name = f'{tag}_crf{crf}'
                p = encode(tmp, name, 'quad', 96, 80, crf, pix)
                r, got, ref = check_mae0(exe, p, tmp, name, need_both=False)
                qs.add((r['depth'], r['base_q']))
        print('qindex couverts:', sorted(qs))

        print('== GBR v55 ; lossless/restoration croises v51 ==')
        # GBR : matrice identite conforme decodee exacte (v55)
        p = encode(tmp, 'gbr_v55', 'quad', 64, 48, 30, 'gbrp')
        r = parse_avif(open(p, 'rb').read())[0]
        got = run51(exe, p, tmp)
        ref = ffmpeg_native(p, pix_of(r))
        print(f"gbr_v55: code={got['code']} mc={r['mc']} "
              f"chroma={CHROMA_OF[r['chroma']]} exact="
              f"{got['samples'] == ref}")
        assert r['mc'] == 0 and got['code'] == 0
        assert got['samples'] == ref
        # lossless reel : decode exact v51 fusion (444 croise inclus)
        for base in ['real_64x48_lossless444.avif',
                     'real_64x48_crf0.avif']:
            p = os.path.join(HERE, 'corpus', base)
            r = parse_avif(open(p, 'rb').read())[0]
            got = run51(exe, p, tmp)
            ref = ffmpeg_native(p, pix_of(r))
            print(f"lossless_{base}: code={got['code']} "
                  f"exact={got['samples'] == ref}")
            assert got['code'] == 0 and got['samples'] == ref, base
        p = os.path.join(HERE, 'corpus', 'real_64x48_gbr.avif')
        r = parse_avif(open(p, 'rb').read())[0]
        got = run51(exe, p, tmp)
        assert got['code'] == 0, 'gbr reel decode v55'
        assert got['samples'] == ffmpeg_native(p, pix_of(r))
        # restoration active en 444 10 bits : decode exact v51 fusion
        p = encode(tmp, 'cross_resto444', 'sinus', 128, 96, 20,
                   'yuv444p10le',
                   opts=BOTH.replace('enable-restoration=0',
                                     'enable-restoration=1'))
        r, got, ref = check_mae0(exe, p, tmp, 'cross_resto444_10',
                                 need_both=False)
        print(f"cross_resto444_10: MAE=0 resto={r['enable_restoration']} "
              f"lr={r['lr_type']}")

        print('== wrapper DecodeAvifNative BGRA exact ==')
        from test_avif3 import build_wrapper_harness, run_wrap
        wexe = build_wrapper_harness(tmp)
        for name in ['c444_10_walk128', 'c422_12_bands128',
                     'c420_12_walk128', 'c444_8_quad128',
                     'mono_12_sinus128']:
            p = paths[name]
            r = parse_avif(open(p, 'rb').read())[0]
            ref = ffmpeg_native(p, pix_of(r))
            wr = run_wrap(wexe, p, tmp)
            assert wr['code'] == 1, (name, wr)
            assert wr['bgra'] == ref_bgra16(ref, r), name
            print(f"  {name}: wrapper code=1 BGRA exact "
                  f"workneed={wr['workneed']}")

        print('== corpus reel 27 : decodes exacts / refuses ==')
        dec, decoded, masks = 0, [], Counter()
        for p in sorted(glob.glob(os.path.join(HERE, 'corpus',
                                               'real_*.avif'))):
            base = os.path.basename(p)
            r = parse_avif(open(p, 'rb').read())[0]
            wr = run_wrap(wexe, p, tmp)
            if wr['code'] == 1:
                dec += 1
                decoded.append(base)
                ref = ffmpeg_native(p, pix_of(r))
                got = run51(exe, p, tmp)
                assert got['code'] == 0 and got['samples'] == ref, \
                    (p, 'faux pixel corpus reel')
                exp_bgra = ref_bgra16(ref, r)
                if r.get('alpha_item_id'):
                    # alpha compose (verifie exact par le test tuiles) :
                    # BGR exact, canal A = alpha decode (pas 255 force)
                    assert all(wr['bgra'][i:i + 3] == exp_bgra[i:i + 3]
                               for i in range(0, len(exp_bgra), 4)), \
                        (p, 'BGR alpha')
                else:
                    assert wr['bgra'] == exp_bgra, (p, 'BGRA')
                print(f"  {base}: DECODE exact "
                      f"{CHROMA_OF[r['chroma']]} {r['depth']}b "
                      f"profil{r['seq_profile']} lf={r['lf_levels']} "
                      f"cdef={r['enable_cdef']}")
            else:
                masks[wr['diag'][1]] += 1
                print(f"  {base}: refuse code={wr['code']} "
                      f"diag={wr['diag']} {CHROMA_OF[r['chroma']]} "
                      f"{r['depth']}b profil{r['seq_profile']}")
        print(f'corpus reel: {dec}/27 decodes exacts, '
              f'{27 - dec}/27 refuses propres, '
              f'masques diag1={dict(sorted(masks.items()))}')
        print(f'decodes: {decoded}')
        print(f'debloques seuls vs v50 (7): {dec - 7}')
        assert dec == 27, dec  # v55 fusion SCT+grain+GBR mesure

        print('== fuzz 422/444 + 10/12 bits (tuile + wrapper) ==')
        rng = random.Random(51)
        fuzz = os.path.join(tmp, 'fuzz.avif')
        sources = [open(paths[n], 'rb').read() for n in
                   ['c444_10_walk128', 'c422_12_bands128',
                    'c420_12_walk128', 'c444_8_quad128']]
        n = 300 if QUICK else 800
        codes = Counter()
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
            got = run51(exe, fuzz, tmp)
            assert got['code'] in (0, 1, 2, 3) or got['code'] >= 100, \
                (trial, got['code'])
            codes[got['code']] += 1
            wr = run_wrap(wexe, fuzz, tmp)
            assert wr['code'] in (0, 1, 2, 3, 4), (trial, wr['code'])
        print(f'fuzz: {n} cas sans crash, codes tuile='
              f'{dict(sorted(codes.items()))}')
    print('OK')


if __name__ == '__main__':
    main()
