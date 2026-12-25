#!/usr/bin/env python3
"""Preuve v49 combinee : filter-intra + intra-edge-filter ensemble.

Corpus contraint libaom : enable-filter-intra=1 ET
enable-intra-edge-filter=1, enable-cdef=0, enable-restoration=0,
loopfilter-control=0 (pas de deblock), palette/intrabc off.
Tiers force (smooth/paeth off, exerce use_filter_intra) et complet
(smooth/angle-delta/CfL actifs, exerce edge filter/upsample).
Chaque fichier : flags verifies par ref_avif.py, MAE=0 contre
ffmpeg/libdav1d, traces type6 (blocs filter-intra) et type9
(tx directionnels edge) comptabilisees.

CDEF et deblock actifs decode exact v50 ; restoration => refus.
Corpus reel 27 : decode exact ou refus propre, compte des
debloques et masques diag1 des refuses (wrapper DecodeAvifNative).
Fuzz mutations/troncatures sur un fichier combine, sans crash.

Lancer : python3 tests/avif/test_avif_v49.py [--quick]
         python3 tests/avif/test_avif_v49.py --write-corpus
ffmpeg/libaom/Pillow cote test uniquement.
"""
import glob, os, random, shutil, subprocess, sys, tempfile
from collections import Counter

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from ref_avif import parse_avif  # noqa: E402
import test_filter_intra as fi_mod  # noqa: E402  (pattern/encode/harness)

QUICK = '--quick' in sys.argv
COMB_FULL = ('enable-cdef=0:enable-restoration=0:enable-filter-intra=1:'
             'enable-intra-edge-filter=1:loopfilter-control=0')
COMB_FORCED = COMB_FULL + ':enable-smooth-intra=0:enable-paeth-intra=0'
STORED = os.path.join(HERE, 'corpus_fi_edge')

# nom, motif, w, h, crf, opts, pix, cpu, bruit
CASES = [
    ('fe_sinus_forced', 'sinus', 128, 96, 15, COMB_FORCED, 'yuv420p', 2, 10),
    ('fe_vramp_forced', 'vramp', 128, 96, 15, COMB_FORCED, 'yuv420p', 2, 10),
    ('fe_walk_forced', 'walk', 128, 96, 15, COMB_FORCED, 'yuv420p', 2, 10),
    ('fe_rects_forced', 'rects', 128, 96, 15, COMB_FORCED, 'yuv420p', 2, 4),
    ('fe_blobs_forced', 'blobs', 128, 96, 15, COMB_FORCED, 'yuv420p', 2, 10),
    ('fe_sinus_full', 'sinus', 128, 96, 15, COMB_FULL, 'yuv420p', 2, 10),
    ('fe_walk_full', 'walk', 128, 96, 20, COMB_FULL, 'yuv420p', 2, 4),
    ('fe_blobs_full', 'blobs', 128, 96, 15, COMB_FULL, 'yuv420p', 2, 10),
    ('fe_gray', 'sinus', 64, 48, 15, COMB_FORCED, 'gray', 2, 10),
    ('fe_odd_63x65', 'walk', 63, 65, 20, COMB_FORCED, 'yuv420p', 2, 10),
    ('fe_odd_full_37x29', 'sinus', 37, 29, 25, COMB_FULL, 'yuv420p', 4, 10),
    ('fe_small_16', 'diag', 16, 16, 15, COMB_FORCED, 'yuv420p', 2, 10),
    ('fe_crf5', 'walk', 64, 64, 5, COMB_FORCED, 'yuv420p', 2, 10),
    ('fe_crf35_full', 'sinus', 128, 96, 35, COMB_FULL, 'yuv420p', 4, 10),
]
if not QUICK:
    CASES += [
        ('fe_sinus_256', 'sinus', 256, 192, 20, COMB_FORCED, 'yuv420p', 4, 10),
        ('fe_rects_200_full', 'rects', 200, 150, 20, COMB_FULL, 'yuv420p', 4, 6),
        ('fe_hramp_128', 'hramp', 128, 96, 15, COMB_FORCED, 'yuv420p', 2, 10),
        ('fe_512_full', 'sinus', 512, 384, 25, COMB_FULL, 'yuv420p', 6, 10),
    ]
STORE_NAMES = {'fe_sinus_forced', 'fe_walk_forced', 'fe_sinus_full',
               'fe_blobs_full', 'fe_gray', 'fe_odd_63x65',
               'fe_odd_full_37x29', 'fe_crf5'}


def check_flags(path):
    r = parse_avif(open(path, 'rb').read())[0]
    assert r['enable_filter_intra'] == 1, (path, 'filter-intra != 1')
    assert r['enable_intra_edge_filter'] == 1, (path, 'edge != 1')
    assert r['enable_cdef'] == 0 and r['enable_restoration'] == 0, path
    assert r['lf_levels'] == [0, 0, 0, 0], (path, r['lf_levels'])
    assert r['allow_sct'] == 0 and r['allow_intrabc'] == 0, path
    assert r['use128'] == 0 and r['tile_cols'] == 1 and \
        r['tile_rows'] == 1, path
    return r


def check_combined(exe, path, tmp, pix='yuv420p'):
    check_flags(path)
    ref = fi_mod.ffmpeg_yuv(path, pix)
    code, w, h, yuv, trace = fi_mod.run_asm(exe, path, tmp)
    assert code == 0, (path, code)
    assert len(yuv) == len(ref), (path, len(yuv), len(ref))
    mae = sum(abs(a - b) for a, b in zip(yuv, ref)) / len(ref)
    fi = [t for t in trace if t[0] == 6]
    edge = [t for t in trace if t[0] == 9]
    print(f'{os.path.basename(path)}: MAE={mae} ({w}x{h}) '
          f'filter-intra blocs={len(fi)} edge tx={len(edge)}')
    assert mae == 0, path
    return fi, edge


def main():
    assert shutil.which('ffmpeg'), 'ffmpeg requis cote test'
    write = '--write-corpus' in sys.argv
    with tempfile.TemporaryDirectory() as tmp:
        exe = fi_mod.build_harness(tmp)
        print('== corpus combine FI+edge (sans CDEF/deblock) ==')
        all_fi, all_edge = [], []
        comb_path = None
        for name, pat, w, h, crf, opts, pix, cpu, amp in CASES:
            p = fi_mod.encode(tmp, name, pat, w, h, crf, opts, pix, cpu, amp)
            fi, edge = check_combined(exe, p, tmp,
                                      'gray' if pix == 'gray' else 'yuv420p')
            all_fi += fi
            all_edge += edge
            if comb_path is None:
                comb_path = p
            if write and name in STORE_NAMES:
                os.makedirs(STORED, exist_ok=True)
                shutil.copy(p, os.path.join(STORED, name + '.avif'))
        modes = Counter(t[4] for t in all_fi)
        print(f'TOTAL combine: {len(CASES)} fichiers MAE=0, '
              f'filter-intra blocs={len(all_fi)} modes='
              f'{dict(sorted(modes.items()))}, edge tx={len(all_edge)}')
        assert len(all_fi) >= 50, 'filter-intra non exerce en combine'
        assert len(all_edge) >= 50, 'edge non exerce en combine'

        stored = sorted(glob.glob(os.path.join(STORED, '*.avif')))
        if stored:
            print('== corpus_fi_edge stocke ==')
            for p in stored:
                pix = 'gray' if 'gray' in os.path.basename(p) else 'yuv420p'
                check_combined(exe, p, tmp, pix)

        print('== wrapper DecodeAvifNative sur fichier combine ==')
        from test_avif3 import build_wrapper_harness, ref_bgra, run_wrap
        wexe = build_wrapper_harness(tmp)
        cand = os.path.join(STORED, 'fe_sinus_forced.avif')
        p = cand if os.path.exists(cand) else comb_path
        r = run_wrap(wexe, p, tmp)
        assert r['code'] == 1, r
        assert r['bgra'] == ref_bgra(fi_mod.ffmpeg_yuv(p), *r['src']), 'BGRA'
        print(f'  {os.path.basename(p)}: wrapper code=1 BGRA exact')

        print('== CDEF/deblock v50 exact + restoration v51 ==')
        p = fi_mod.encode(tmp, 'comb_cdef', 'sinus', 128, 96, 15,
                          COMB_FULL.replace('enable-cdef=0',
                                            'enable-cdef=1'), amp=10)
        ref = fi_mod.ffmpeg_yuv(p)
        code, w, h, yuv, trace = fi_mod.run_asm(exe, p, tmp)
        assert code == 0 and yuv == ref, ('comb_cdef', code)
        print('comb_cdef: MAE=0 (CDEF accepte v50)')
        p = fi_mod.encode(tmp, 'comb_deblock', 'sinus', 128, 96, 15,
                          COMB_FULL.replace('loopfilter-control=0',
                                            'loopfilter-control=1'),
                          amp=10)
        ref = fi_mod.ffmpeg_yuv(p)
        code, w, h, yuv, trace = fi_mod.run_asm(exe, p, tmp)
        assert code == 0 and yuv == ref, ('comb_deblock', code)
        print('comb_deblock: MAE=0 (deblock accepte v50)')
        for name, opts in [
                ('neg_resto', COMB_FULL.replace('enable-restoration=0',
                                                'enable-restoration=1'))]:
            p = fi_mod.encode(tmp, name, 'sinus', 128, 96, 15, opts, amp=10)
            code, w, h, yuv, trace = fi_mod.run_asm(exe, p, tmp)
            print(f'{name}: code={code} (v51 restoration acceptee)')
            assert code == 0 and yuv == fi_mod.ffmpeg_yuv(p), (name, code)

        print('== corpus reel 27 (wrapper) : debloques mesures ==')
        dec = ref = 0
        masks = Counter()
        for p in sorted(glob.glob(os.path.join(HERE, 'corpus',
                                               'real_*.avif'))):
            r = run_wrap(wexe, p, tmp)
            if r['code'] == 1:
                dec += 1
                print(f'  {os.path.basename(p)}: DECODE wrapper')
            else:
                ref += 1
                masks[r['diag'][1]] += 1
        print(f'corpus reel: {dec}/27 decodes, {ref}/27 refuses propres, '
              f'masques diag1 des refuses={dict(sorted(masks.items()))}')
        assert dec + ref == 27

        print('== fuzz sur fichier combine ==')
        src = open(comb_path, 'rb').read()
        rng = random.Random(49)
        fuzz = os.path.join(tmp, 'fuzz.avif')
        n = 150 if QUICK else 500
        for trial in range(n):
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
