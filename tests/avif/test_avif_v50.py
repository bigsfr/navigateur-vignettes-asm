#!/usr/bin/env python3
"""Preuve v50 combinee : deblocking 7.14 + CDEF 7.15 ensemble.

Fusion des copies prouvees avif-v50-deblock (MAE=0 seul) et
avif-v50-cdef (MAE=0 seul) dans le projet principal. Corpus libaom
enable-cdef=1 ET loopfilter-control=1 (les deux actifs, verifies par
ref_avif.py : niveaux LF non nuls, forces CDEF non nulles), restoration
off, filter-intra/edge v49, sb-size=64. Ordre spec dans avif3.inc :
deblock puis CDEF, restoration refusee. Traces : type10/11 CDEF,
type12 bords deblock (renumerote a la fusion, 10/11 pris par CDEF).

Chirurgie d'en-tete sur fichier combine (tuile/CDEF inchanges) :
niveaux LF faibles vs forts x sharpness, differentiel pixels.
Negatifs : restoration active, delta_lf_present=1 => refus code 1.
Wrapper BGRA exact, corpus reel 27 mesure : 7 debloques exacts
(le 8e bloque par le seul deblock au masque 512 de la copie CDEF,
real_800x8_420, a enable_restoration=1 en sequence : refuse,
restoration refusee v50), fuzz sans crash.

Lancer : python3 tests/avif/test_avif_v50.py [--quick]
ffmpeg/libaom/Pillow cote test uniquement.
"""
import glob, os, random, shutil, sys, tempfile
from collections import Counter

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from ref_avif import parse_avif  # noqa: E402
import test_filter_intra as fi_mod  # noqa: E402
import test_avif_cdef as cdef_mod  # noqa: E402
import test_avif_deblock as db_mod  # noqa: E402

QUICK = '--quick' in sys.argv
V51_REAL_DECODED = 27  # v51 fusion 24 + v55 SCT+grain+GBR, mesure corpus reel
BOTH = ('enable-cdef=1:enable-restoration=0:enable-filter-intra=1:'
        'enable-intra-edge-filter=1:loopfilter-control=1:sb-size=64')

CASES = [
    # nom, motif, w, h, crf, pix, cpu, bruit
    ('both_quad256', 'quad', 256, 256, 30, 'yuv420p', 2, 10),
    ('both_sinus128', 'sinus', 128, 96, 15, 'yuv420p', 2, 10),
    ('both_walk256', 'walk', 256, 192, 45, 'yuv420p', 2, 10),
    ('both_odd63x65', 'quad', 63, 65, 35, 'yuv420p', 2, 10),
    ('both_gray256', 'quad', 256, 256, 35, 'gray', 2, 10),
    ('both_bands384', 'bands', 384, 288, 40, 'yuv420p', 4, 10),
    ('both_quad192', 'quad', 256, 192, 30, 'yuv420p', 2, 10),
    ('both_half200', 'half', 200, 150, 40, 'yuv420p', 2, 6),
]
if not QUICK:
    CASES += [
        ('both_quad512', 'quad', 512, 384, 35, 'yuv420p', 4, 10),
        ('both_sinus63', 'sinus', 63, 65, 25, 'yuv420p', 2, 10),
        ('both_walk_crf55', 'walk', 256, 256, 55, 'yuv420p', 2, 10),
        ('both_walk192', 'walk', 256, 192, 35, 'yuv420p', 2, 10),
    ]


def check_both(exe, path, tmp, pix='yuv420p', need_cdef_forces=True):
    r = parse_avif(open(path, 'rb').read())[0]
    assert r['enable_cdef'] == 1 and r['enable_restoration'] == 0, path
    assert any(r['lf_levels'][:2]), (path, 'deblock inactif', r['lf_levels'])
    assert r['delta_lf_present'] == 0, path
    if need_cdef_forces:
        assert any(any(s) for s in r['cdef_strengths']), \
            (path, 'forces CDEF nulles', r['cdef_strengths'])
    ref = fi_mod.ffmpeg_yuv(path, pix)
    code, w, h, yuv, trace = fi_mod.run_asm(exe, path, tmp)
    assert code == 0, (path, code)
    mae = sum(abs(a - b) for a, b in zip(yuv, ref)) / len(ref)
    assert mae == 0 and len(yuv) == len(ref), path
    t10 = [t for t in trace if t[0] == 10]
    t11 = [t for t in trace if t[0] == 11]
    edges = db_mod.check_trace_lf(trace, r, path)
    assert t10 and t11, (path, 'traces CDEF absentes')
    assert edges, (path, 'aucun bord deblock filtre')
    for t in t10:
        assert t[4] == r['cdef_bits'] and t[5] == r['cdef_damping'], t
        packed = t[6] & 0xFFFFFFFF
        got = (packed & 255, (packed >> 8) & 255,
               (packed >> 16) & 255, (packed >> 24) & 255)
        assert got == cdef_mod.strengths_of(r, t[3]), (path, t, got)
    print(f"{os.path.basename(path)}: MAE=0 ({w}x{h}) "
          f"lf={r['lf_levels']} sharp={r['lf_sharpness']} "
          f"cdef_bits={r['cdef_bits']} damp={r['cdef_damping']} "
          f"forces={r['cdef_strengths']} idx={len(t10)} "
          f"blocs8x8={len(t11)} bords={len(edges)}")
    return r, t10, t11, edges, ref


def main():
    assert shutil.which('ffmpeg'), 'ffmpeg requis cote test'
    with tempfile.TemporaryDirectory() as tmp:
        exe = fi_mod.build_harness(tmp)
        print('== corpus combine CDEF on + deblock on (libaom) ==')
        all10, all11, alledges, paths = [], [], [], {}
        for name, pat, w, h, crf, pix, cpu, amp in CASES:
            p = cdef_mod.encode(tmp, name, pat, w, h, crf, opts=BOTH,
                                pix=pix, cpu=cpu, amp=amp)
            paths[name] = p
            r, t10, t11, edges, ref = check_both(
                exe, p, tmp, 'gray' if pix == 'gray' else 'yuv420p')
            all10 += t10; all11 += t11; alledges += edges
        dirs = Counter(t[4] for t in all11)
        dist = Counter(((t[1] & 255), (t[1] >> 8) & 255,
                        (t[1] >> 16) & 255) for t in alledges)
        print(f'TOTAL combine: {len(CASES)} fichiers MAE=0, '
              f'idx CDEF={len(all10)}, blocs8x8={len(all11)}, '
              f'directions={dict(sorted(dirs.items()))}, '
              f'bords deblock={len(alledges)}, '
              f'dist(plan,passe,filterSize)={dict(sorted(dist.items()))}')
        assert set(d for d in dirs if d >= 0) == set(range(8)), dirs
        assert {k[0] for k in dist} == {0, 1, 2}, dist
        assert {k[1] for k in dist} == {0, 1}, dist

        print('== chirurgie LF sur fichier combine (CDEF inchange) ==')
        base = open(paths['both_quad256'], 'rb').read()
        refs = {}
        for name, levels, sharp in [('both_surg_weak', [1, 1, 1, 1], 0),
                                    ('both_surg_63', [63, 63, 63, 63], 0),
                                    ('both_surg_sharp7', [40, 40, 40, 40], 7),
                                    ('both_surg_asym', [40, 10, 50, 5], 3)]:
            data = db_mod.patch_levels_sharp(base, levels, sharp)
            p = db_mod.write_tmp(tmp, name, data)
            r, t10, t11, edges, ref = check_both(exe, p, tmp)
            assert r['lf_levels'] == levels and \
                r['lf_sharpness'] == sharp, name
            refs[name] = ref
        assert refs['both_surg_weak'] != refs['both_surg_63']
        ndiff = sum(1 for a, b in zip(refs['both_surg_weak'],
                                      refs['both_surg_63']) if a != b)
        print(f'differentiel combine niveaux 1 vs 63 (tuile+CDEF '
              f'identiques): {ndiff} octets differents, MAE=0 des 2 cotes')
        assert ndiff > 0

        print('== restoration / delta_lf acceptes v51 (ex-negatifs v50) ==')
        p = cdef_mod.encode(tmp, 'neg_resto_both', 'sinus', 128, 96, 15,
                            opts=BOTH.replace('enable-restoration=0',
                                              'enable-restoration=1'))
        r = parse_avif(open(p, 'rb').read())[0]
        code, w, h, yuv, trace = fi_mod.run_asm(exe, p, tmp)
        print(f"neg_resto_both: code={code} resto={r['enable_restoration']} "
              f"lf={r['lf_levels']} cdef={r['enable_cdef']}")
        assert code == 0 and yuv == fi_mod.ffmpeg_yuv(p)  # v51 LR
        # delta_lf_present=1 par chirurgie sur deltaq-mode=2, CDEF+deblock on
        p = cdef_mod.encode(tmp, 'dq2_both', 'walk', 128, 96, 45,
                            opts=BOTH + ':deltaq-mode=2')
        ddata = open(p, 'rb').read()
        dr = parse_avif(ddata)[0]
        assert dr['delta_q_present'] == 1 and dr['delta_lf_present'] == 0
        assert dr['enable_cdef'] == 1 and any(dr['lf_levels'][:2])
        payload_off = dr['item_off'] + dr['_frame_item_rel']
        dlf_bit = dr['delta_lf_bitpos'] - payload_off * 8
        data = db_mod.header_surgery(ddata, dlf_bit, dlf_bit + 1,
                                     [(1, 1), (2, 2), (1, 1)])
        p = db_mod.write_tmp(tmp, 'neg_deltalf_both', data)
        r = parse_avif(open(p, 'rb').read())[0]
        code, w, h, yuv, trace = fi_mod.run_asm(exe, p, tmp)
        print(f"neg_deltalf_both: code={code} "
              f"delta_lf={r['delta_lf_present']} res={r['delta_lf_res']} "
              f"multi={r['delta_lf_multi']}")
        assert r['delta_lf_present'] == 1 and code == 0 \
            and yuv == fi_mod.ffmpeg_yuv(p)  # v51 delta_lf multi

        print('== wrapper DecodeAvifNative (BGRA exact, combine) ==')
        from test_avif3 import build_wrapper_harness, ref_bgra, run_wrap
        wexe = build_wrapper_harness(tmp)
        p = paths['both_quad256']
        r = run_wrap(wexe, p, tmp)
        assert r['code'] == 1, r
        assert r['bgra'] == ref_bgra(fi_mod.ffmpeg_yuv(p), *r['src'])
        print(f"  both_quad256: wrapper code=1 BGRA exact "
              f"detail={r['detail']}")

        print('== corpus reel 27 (wrapper) : debloques mesures ==')
        dec = ref = 0
        masks = Counter()
        decoded = []
        for p in sorted(glob.glob(os.path.join(HERE, 'corpus',
                                               'real_*.avif'))):
            r = run_wrap(wexe, p, tmp)
            if r['code'] == 1:
                dec += 1
                decoded.append(os.path.basename(p))
                code, w, h, yuv, trace = fi_mod.run_asm(exe, p, tmp)
                pr = parse_avif(open(p, 'rb').read())[0]
                # v51 (copie) : 422/444 et 10/12 bits decodes ; le
                # harnais historique reduit en octets, reference
                # dav1d native reduite de meme ((v+arrondi)>>shift).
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
                    refyuv = bytes((v + (1 << (sh - 1))) >> sh for v in
                                   _st.unpack('<%dH' % (len(refyuv) // 2),
                                              refyuv))
                assert code == 0 and yuv == refyuv, \
                    (p, 'faux pixel corpus reel')
                print(f"  {os.path.basename(p)}: DECODE exact "
                      f"lf={pr['lf_levels']} cdef={pr['enable_cdef']} "
                      f"forces={pr['cdef_strengths']}")
            else:
                ref += 1
                masks[r['diag'][1]] += 1
        print(f'corpus reel: {dec}/27 decodes exacts, {ref}/27 refuses '
              f'propres, masques diag1 des refuses='
              f'{dict(sorted(masks.items()))}')
        print(f'decodes: {decoded}')
        assert dec + ref == 27
        # v51 fusion : compte final mesure (voir RAPPORT-AVIF-V51.md)
        assert dec == V51_REAL_DECODED, f'{V51_REAL_DECODED} attendus, mesure {dec}'
        assert all(not (m & 128) for m in masks), 'bit CDEF pose'
        assert all(not (m & 512) for m in masks), 'bit deblock pose'
        assert all(not (m & 256) for m in masks), 'bit LR pose'
        assert all(not (m & 131072) for m in masks), 'bit delta_lf pose'

        print('== fuzz sur fichier combine ==')
        rng = random.Random(50)
        fuzz = os.path.join(tmp, 'fuzz.avif')
        sources = [open(paths['both_quad256'], 'rb').read(),
                   open(paths['both_sinus128'], 'rb').read()]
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
