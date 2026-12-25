#!/usr/bin/env python3
"""Preuve v51 loop restoration AV1 + delta_q/delta_lf (copie isolee
avif-v51-restoration, sur v50 deblock+CDEF).

Loop restoration spec 5.11.57/58 + 7.17 : read_lr par superbloc,
use_wiener/use_sgrproj/restoration_type, subexp booleen signe avec
references par plan, unites 64/128/256 (chroma >> lr_uv_shift),
Wiener 7 taps (5 chroma), self-guided SGRPROJ (box A/B + projection),
stripes 64 decalees de 8, source CurrFrame hors stripe / CdefFrame
dedans. delta_q_present + delta_lf_present (multi ou non) spec
5.11.13/14 : CurrentQIndex par superbloc applique a la
dequantification, DeltaLF[4] cumule stocke par MI et applique au
deblocking 7.14.4 (repli bloc precedent si lvl==0). Ordre spec :
deblock 7.14, CDEF 7.15, restoration 7.17.

Corpus libaom contraint (enable-restoration=1, sb-size=64,
palette/intrabc off) : CDEF+deblock+LR, LR sans CDEF, LR sans
deblock, mono, tailles impaires/petites/extremes. Chaque fichier :
flags verifies par ref_avif.py, MAE=0 contre ffmpeg/libdav1d, traces
type13 (unites lues : compte exact count_units_in_frame, types,
coefficients Wiener, sets/xqd SGR), type17 (rectangles filtres),
type16 (deltas par superbloc), type12 (lvl recalcule avec DeltaLF).
Differentiels : LR on/off meme motif ; delta_lf vs delta_q seul a
niveaux forces par chirurgie d'en-tete (insertion des niveaux chroma
absents du flux si niveaux luma nuls). Chirurgies documentees
(tuile reinterpretée, reference dav1d sur le fichier modifie) :
delta_lf_res 0/3, delta_q_res 0/3, delta_lf_multi 0->1 (l'encodeur
n'emet que multi=0), lr_uv_shift 0->1 (jamais emis par libaom ici).
Corpus reel 27 mesure, wrapper DecodeAvifNative BGRA exact, fuzz
mutations/troncatures sans crash, negatifs hors sous-ensemble.

ffmpeg/libaom/Pillow cote test uniquement, rien dans le produit.
Lancer : python3 tests/avif/test_avif_restoration.py [--quick]
         python3 tests/avif/test_avif_restoration.py --write-corpus
"""
import glob, os, random, shutil, struct, subprocess, sys, tempfile
from collections import Counter

HERE = os.path.dirname(os.path.abspath(__file__))
PROJ = os.path.join(HERE, '..', '..')
sys.path.insert(0, HERE)
from ref_avif import parse_avif  # noqa: E402
import test_filter_intra as fi_mod  # noqa: E402
import test_avif_cdef as cdef_mod  # noqa: E402
import test_avif_deblock as db_mod  # noqa: E402

QUICK = '--quick' in sys.argv
STORED = os.path.join(HERE, 'corpus_restoration')

LR_FULL = ('enable-cdef=1:enable-restoration=1:enable-filter-intra=1:'
           'enable-intra-edge-filter=1:loopfilter-control=1:sb-size=64')
LR_NOCDEF = 'enable-cdef=0:enable-restoration=1:loopfilter-control=0:sb-size=64'
LR_NODEBLOCK = ('enable-cdef=1:enable-restoration=1:'
                'loopfilter-control=0:sb-size=64')
LR_OFF = LR_FULL.replace('enable-restoration=1', 'enable-restoration=0')
DLF = ':delta-lf-mode=1:deltaq-mode=2'
DQ = ':deltaq-mode=2'

# (nom, motif, w, h, crf, opts, pix, cpu)
CASES = [
    ('lr_quad256', 'quad', 256, 256, 30, LR_FULL, 'yuv420p', 2),
    ('lr_sinus128', 'sinus', 128, 96, 20, LR_FULL, 'yuv420p', 2),
    ('lr_blobs200', 'blobs', 200, 150, 25, LR_FULL, 'yuv420p', 2),
    ('lr_quad256_nc', 'quad', 256, 256, 30, LR_NOCDEF, 'yuv420p', 2),
    ('lr_blobs200_nc', 'blobs', 200, 150, 25, LR_NOCDEF, 'yuv420p', 2),
    ('lr_sinus_ndb', 'sinus', 256, 192, 25, LR_NODEBLOCK, 'yuv420p', 2),
    ('lr_odd333', 'blobs', 333, 257, 30, LR_FULL, 'yuv420p', 2),
    ('lr_small64', 'sinus', 64, 48, 25, LR_FULL, 'yuv420p', 2),
    ('lr_gray256', 'walk', 256, 192, 35,
     'enable-cdef=1:enable-restoration=1:loopfilter-control=1:sb-size=64',
     'gray', 2),
    ('lr_gray_switch', 'quad', 256, 256, 20,
     'enable-cdef=0:enable-restoration=1:loopfilter-control=0:sb-size=64',
     'gray', 2),
    ('lr_wide800', 'walk', 800, 8, 30, LR_FULL, 'yuv420p', 2),
    ('lr_tall800', 'walk', 8, 800, 30, LR_FULL, 'yuv420p', 2),
]
if not QUICK:
    CASES += [
        ('lr_walk512', 'walk', 512, 384, 45, LR_FULL, 'yuv420p', 4),
        ('lr_diag512', 'diag', 512, 384, 15, LR_FULL, 'yuv420p', 4),
        ('lr_rects384', 'rects', 384, 288, 35, LR_FULL, 'yuv420p', 4),
        ('lr_sinus512', 'sinus', 512, 384, 15, LR_FULL, 'yuv420p', 4),
        ('lr_bands384', 'bands', 384, 288, 40, LR_FULL, 'yuv420p', 4),
        ('lr_edges256', 'edges', 256, 256, 30, LR_NOCDEF, 'yuv420p', 2),
    ]
STORE_NAMES = {'lr_quad256', 'lr_sinus128', 'lr_blobs200',
               'lr_quad256_nc', 'lr_odd333', 'lr_gray256'}


def count_units(unit, size):
    return max((size + (unit >> 1)) // unit, 1)


def expected_units(r):
    """Nombre d'unites lues par read_lr (plans type != NONE)."""
    n = 0
    planes = 1 if r['mono'] else 3
    for p in range(planes):
        if r['lr_type'][p] == 0:
            continue
        sub = 0 if p == 0 else 1
        pw = (r['frame_w'] + sub) >> sub if sub else r['frame_w']
        ph = (r['frame_h'] + sub) >> sub if sub else r['frame_h']
        pw = (r['frame_w'] + 1) // 2 if sub else r['frame_w']
        ph = (r['frame_h'] + 1) // 2 if sub else r['frame_h']
        unit = r['lr_unit_size'][p]
        n += count_units(unit, pw) * count_units(unit, ph)
    return n


def s8(v):
    return v - 256 if v >= 128 else v


def check_file(exe, path, tmp, pix='yuv420p', expect_lr=None):
    r = parse_avif(open(path, 'rb').read())[0]
    ref = fi_mod.ffmpeg_yuv(path, pix)
    code, w, h, yuv, trace = fi_mod.run_asm(exe, path, tmp)
    assert code == 0, (path, code, r['lr_type'])
    assert len(yuv) == len(ref), (path, len(yuv), len(ref))
    mae = sum(abs(a - b) for a, b in zip(yuv, ref)) / len(ref)
    assert mae == 0, (path, mae)
    t13 = [t for t in trace if t[0] == 13]
    t17 = [t for t in trace if t[0] == 17]
    exp_u = expected_units(r)
    assert len(t13) == exp_u, (path, 'unites', len(t13), exp_u,
                               r['lr_type'], r['lr_unit_size'])
    # types d'unite coherents avec le type frame
    for t in t13:
        plane, rtype = t[1], t[4]
        ft = r['lr_type'][plane]
        assert rtype in (0, 1, 2), (path, t)
        if ft == 1:
            assert rtype in (0, 1), (path, t)
        elif ft == 2:
            assert rtype in (0, 2), (path, t)
        if rtype == 2:
            assert 0 <= t[5] <= 15, (path, t)
        else:
            assert t[5] == -1, (path, t)
    active = [t for t in t13 if t[4] != 0]
    if active:
        assert t17, (path, 'aucun rectangle filtre')
    if expect_lr is not None:
        assert bool(r['uses_lr']) == expect_lr, (path, r['lr_type'])
    print(f"{os.path.basename(path)}: MAE=0 ({w}x{h}) "
          f"lr_type={r['lr_type']} unit={r['lr_unit_size']} "
          f"uv={r['lr_uv_shift']} cdef={r['enable_cdef']} "
          f"lf={r['lf_levels']} unites={len(t13)} "
          f"actives={len(active)} rect={len(t17)}")
    return r, trace, ref


def check_delta_trace(trace, r, path):
    t16 = [t for t in trace if t[0] == 16]
    if not r['delta_q_present']:
        assert not t16, (path, t16[:2])
        return t16
    assert t16, (path, 'aucune trace delta')
    for t in t16:
        assert 1 <= t[3] <= 255, (path, t)       # CurrentQIndex
        for v in t[4:8]:
            assert -63 <= v <= 63, (path, t)     # DeltaLF clip
    return t16


def check_lf_lvls(trace, r, path):
    """lvl trace12 recalcule avec DeltaLF du superbloc (7.14.4)."""
    t16 = [t for t in trace if t[0] == 16]
    sb = {(t[1], t[2]): t[4:8] for t in t16}
    edges = [t for t in trace if t[0] == 12]
    checked = 0
    for t in edges:
        plane, ps = t[1] & 255, (t[1] >> 8) & 255
        lvl = (t[1] >> 24) & 255
        base = r['lf_levels'][ps if plane == 0 else plane + 1]
        delta = 0
        if r['delta_lf_present'] and sb:
            sub = 0 if plane == 0 else 1
            row_a, col_a = t[2] | sub, t[3] | sub
            key = (row_a // 16 * 16, col_a // 16 * 16)
            vals = sb.get(key)
            if vals is None:
                continue
            idx = 0
            if r['delta_lf_multi']:
                idx = ps if plane == 0 else plane + 1
            delta = vals[idx]
        exp = db_mod.expected_strength(
            max(0, min(63, base + delta)), r['lf_sharpness'],
            r['lf_delta_enabled'], r['lf_ref_deltas'][0])
        got = (lvl, t[7] & 255, (t[7] >> 8) & 255, (t[7] >> 16) & 255)
        if exp[0] > 0:
            assert got == exp, (path, t, exp, base, delta)
            checked += 1
        # exp lvl == 0 : repli bloc precedent possible, non verifie ici
    return edges, checked


# ---- chirurgies d'en-tete (reutilise db_mod.header_surgery) ----

def patch_levels_insert(data, levels, sharp):
    """Niveaux forces ; insere les niveaux chroma si absents du flux
    (niveaux luma nuls a l'origine : seuls 2 champs presents)."""
    r = parse_avif(data)[0]
    start, nlev, _, _ = db_mod.lf_bit_layout(r)
    return db_mod.header_surgery(
        data, start, start + 6 * nlev + 3,
        [(v, 6) for v in levels] + [(sharp, 3)])


def patch_delta_lf(data, res=None, multi=None):
    r = parse_avif(data)[0]
    assert r['delta_lf_present']
    start = r['delta_lf_bitpos'] - (r['item_off'] +
                                    r['_frame_item_rel']) * 8
    res = r['delta_lf_res'] if res is None else res
    multi = r['delta_lf_multi'] if multi is None else multi
    return db_mod.header_surgery(data, start, start + 4,
                                 [(1, 1), (res, 2), (multi, 1)])


def patch_delta_q_res(data, res):
    r = parse_avif(data)[0]
    assert r['delta_q_present']
    start = r['delta_q_bitpos'] - (r['item_off'] +
                                   r['_frame_item_rel']) * 8
    return db_mod.header_surgery(data, start, start + 3,
                                 [(1, 1), (res, 2)])


def patch_uv_shift(data):
    r = parse_avif(data)[0]
    assert r['uses_lr'] and r['lr_uv_shift'] == 0
    assert r['num_planes'] == 3
    shiftbits = 1 if r['lr_unit_shift'] == 0 else 2
    start = r['lr_bitpos'] - (r['item_off'] + r['_frame_item_rel']) * 8
    uvpos = start + 2 * r['num_planes'] + shiftbits
    return db_mod.header_surgery(data, uvpos, uvpos + 1, [(1, 1)])


def write_tmp(tmp, name, data):
    p = os.path.join(tmp, name + '.avif')
    open(p, 'wb').write(data)
    return p


def main():
    assert shutil.which('ffmpeg'), 'ffmpeg requis cote test'
    write = '--write-corpus' in sys.argv
    cov = Counter()
    with tempfile.TemporaryDirectory() as tmp:
        exe = fi_mod.build_harness(tmp)
        print('== corpus naturel loop restoration ==')
        paths = {}
        for name, pat, w, h, crf, opts, pix, cpu in CASES:
            p = cdef_mod.encode(tmp, name, pat, w, h, crf, opts,
                                pix=pix, cpu=cpu)
            paths[name] = p
            r, trace, _ = check_file(exe, p, tmp, pix)
            assert r['enable_restoration'] == 1, name
            cov['frame_types'] += len(set(r['lr_type']))
            for t in trace:
                if t[0] == 13:
                    cov[f'unit_type_{t[4]}'] += 1
                    if t[4] == 2:
                        cov[f'sgr_set_{t[5]}'] += 1
                        cov['xqd_nonzero'] += bool(
                            s8((t[7] >> 16) & 255) or s8((t[7] >> 24) & 255))
                    if t[4] == 1:
                        coeffs = [s8((t[6] >> (8 * i)) & 255)
                                  for i in range(4)] + \
                                 [s8((t[7] >> (8 * i)) & 255)
                                  for i in range(2)]
                        cov['wiener_nonmid'] += coeffs != [3, -7, 15, 3, -7, 15]
            cov[f"unit_size_{r['lr_unit_size'][0]}"] += 1
            if write and name in STORE_NAMES:
                os.makedirs(STORED, exist_ok=True)
                shutil.copy(p, os.path.join(STORED, name + '.avif'))
        print('couverture LR:', dict(sorted(cov.items())))
        assert cov['unit_type_1'] > 0 and cov['unit_type_2'] > 0
        assert cov['unit_type_0'] > 0, 'unites NONE non exercees'
        assert any(k.startswith('sgr_set_') for k in cov)
        assert cov['wiener_nonmid'] > 0

        print('== differentiel LR on/off meme motif ==')
        p_on = paths['lr_quad256']
        p_off = cdef_mod.encode(tmp, 'lr_quad256_off', 'quad', 256, 256,
                                30, LR_OFF, cpu=2)
        _, _, ref_on = check_file(exe, p_on, tmp)
        r_off, _, ref_off = check_file(exe, p_off, tmp, expect_lr=False)
        assert r_off['enable_restoration'] == 0
        assert ref_on != ref_off, 'references LR on/off identiques'
        print('  references dav1d differentes, MAE=0 des deux cotes')

        print('== delta_q seul + delta_q/delta_lf naturels ==')
        delta_cases = [
            ('dq_walk', 'walk', 384, 288, 40, LR_FULL + DQ),
            ('dlf_walk', 'walk', 384, 288, 40, LR_FULL + DLF),
            ('dlf_quad', 'quad', 256, 256, 30, LR_FULL + DLF),
            ('dlf_sinus', 'sinus', 384, 288, 25, LR_FULL + DLF),
            ('dlf_blobs', 'blobs', 320, 240, 50, LR_FULL + DLF),
            ('dlf_nocdef', 'diag', 384, 288, 35,
             'enable-cdef=0:enable-restoration=1:loopfilter-control=1:'
             'sb-size=64' + DLF),
            ('dlf_gray', 'walk', 256, 192, 35,
             'enable-cdef=1:enable-restoration=1:loopfilter-control=1:'
             'sb-size=64' + DLF),
        ]
        dpaths = {}
        for name, pat, w, h, crf, opts in delta_cases:
            pix = 'gray' if name == 'dlf_gray' else 'yuv420p'
            p = cdef_mod.encode(tmp, name, pat, w, h, crf, opts,
                                pix=pix, cpu=4)
            dpaths[name] = p
            r, trace, _ = check_file(exe, p, tmp, pix)
            assert r['delta_q_present'] == 1, name
            if name.startswith('dlf'):
                assert r['delta_lf_present'] == 1, name
                assert r['delta_lf_multi'] == 0, name
            t16 = check_delta_trace(trace, r, p)
            edges, checked = check_lf_lvls(trace, r, p)
            print(f'  {name}: traces16={len(t16)} '
                  f'curq={sorted(set(t[3] for t in t16))} '
                  f'deltaLF={sorted(set(t[4] for t in t16))} '
                  f'bords={len(edges)} lvl_verifies={checked}')
            if write and name in ('dlf_walk', 'dlf_quad'):
                os.makedirs(STORED, exist_ok=True)
                shutil.copy(p, os.path.join(STORED, name + '.avif'))

        print('== chirurgie niveaux : DeltaLF module lvl ==')
        dlf = open(dpaths['dlf_walk'], 'rb').read()
        dq = open(dpaths['dq_walk'], 'rb').read()
        p1 = write_tmp(tmp, 'dlf_walk_lvl',
                       patch_levels_insert(dlf, [20, 18, 12, 10], 0))
        p2 = write_tmp(tmp, 'dq_walk_lvl',
                       patch_levels_insert(dq, [20, 18, 12, 10], 0))
        r1, tr1, ref1 = check_file(exe, p1, tmp)
        r2, tr2, ref2 = check_file(exe, p2, tmp)
        assert ref1 != ref2
        for p, r, tr in ((p1, r1, tr1), (p2, r2, tr2)):
            edges, checked = check_lf_lvls(tr, r, p)
            assert edges and checked == len(edges), (p, checked, len(edges))
            print(f'  {os.path.basename(p)}: bords={len(edges)} '
                  f'lvl tous recalcules exacts (DeltaLF inclus)')
        blobs = open(dpaths['dlf_blobs'], 'rb').read()
        p3 = write_tmp(tmp, 'dlf_blobs_lvl',
                       patch_levels_insert(blobs, [30, 25, 15, 15], 2))
        r3, tr3, _ = check_file(exe, p3, tmp)
        edges, checked = check_lf_lvls(tr3, r3, p3)
        assert checked == len(edges) and edges
        print(f'  dlf_blobs_lvl: bords={len(edges)} lvl exacts, sharp=2')

        print('== chirurgies res / multi / uv_shift ==')
        base = patch_levels_insert(dlf, [20, 18, 12, 10], 0)
        for name, data in [
                ('dlf_res0', patch_delta_lf(base, res=0)),
                ('dlf_res3', patch_delta_lf(base, res=3)),
                ('dq_res0', patch_delta_q_res(dq, 0)),
                ('dq_res3', patch_delta_q_res(dq, 3)),
                ('dlf_multi_lvl', patch_delta_lf(base, multi=1)),
                # multi sur quad 256 : flux reinterprete invalide
                # (libaom 'corrupt tile data', dav1d tolerant, pixels
                # divergents) -> candidats sinus/nocdef valides MAE=0
                # + lvl traces verifies a la place.
                ('dlf_sinus_multi_lvl',
                 patch_delta_lf(patch_levels_insert(
                     open(dpaths['dlf_sinus'], 'rb').read(),
                     [20, 18, 12, 10], 0), multi=1)),
                ('dlf_nocdef_multi_lvl',
                 patch_delta_lf(patch_levels_insert(
                     open(dpaths['dlf_nocdef'], 'rb').read(),
                     [20, 18, 12, 10], 0), multi=1)),
                ('dlf_gray_multi',
                 patch_delta_lf(open(dpaths['dlf_gray'], 'rb').read(),
                                multi=1)),
        ]:
            pix = 'gray' if 'gray' in name else 'yuv420p'
            p = write_tmp(tmp, name, data)
            r, trace, _ = check_file(exe, p, tmp, pix)
            t16 = check_delta_trace(trace, r, p)
            edges, checked = check_lf_lvls(trace, r, p)
            print(f'  {name}: dlf_res={r["delta_lf_res"]} '
                  f'multi={r["delta_lf_multi"]} dq_res={r["delta_q_res"]} '
                  f'deltaLF4={sorted(set(t[4:8] for t in t16))[:4]} '
                  f'bords={len(edges)} lvl_verifies={checked}')
            if 'multi' in name and 'gray' not in name:
                assert any(t[5] or t[6] or t[7] for t in t16), name
        uv_done = 0
        for name in ('lr_quad256', 'lr_sinus128', 'lr_blobs200',
                     'lr_quad256_nc'):
            data = open(paths[name], 'rb').read()
            r0 = parse_avif(data)[0]
            if not r0['uses_lr'] or r0['mono']:
                continue
            p = write_tmp(tmp, name + '_uv1', patch_uv_shift(data))
            r, trace, _ = check_file(exe, p, tmp)
            assert r['lr_uv_shift'] == 1
            assert r['lr_unit_size'][1] == r['lr_unit_size'][0] // 2
            uv_done += 1
        assert uv_done >= 2, uv_done
        print(f'  lr_uv_shift=1 prouve MAE=0 sur {uv_done} fichiers')

        stored = sorted(glob.glob(os.path.join(STORED, '*.avif')))
        if stored:
            print('== corpus_restoration stocke ==')
            for p in stored:
                pix = 'gray' if 'gray' in os.path.basename(p) else 'yuv420p'
                r, trace, _ = check_file(exe, p, tmp, pix)
                check_delta_trace(trace, r, p)

        print('== wrapper DecodeAvifNative sur fichier LR + delta_lf ==')
        from test_avif3 import build_wrapper_harness, ref_bgra, run_wrap
        wexe = build_wrapper_harness(tmp)
        for name in ('lr_quad256', 'dlf_walk'):
            p = paths.get(name) or dpaths[name]
            r = parse_avif(open(p, 'rb').read())[0]
            res = run_wrap(wexe, p, tmp)
            assert res['code'] == 1, (name, res)
            assert res['src'] == (r['frame_w'], r['frame_h']), res
            assert res['diag'][1] & 256 == 0, ('bit LR pose', res)
            assert res['diag'][1] & 131072 == 0, ('bit delta_lf pose', res)
            ref = fi_mod.ffmpeg_yuv(p)
            # sortie wrapper = vignette thumb ; verifier via pleine
            # resolution si thumb >= taille, sinon juste code/diag
            res2 = run_wrap(wexe, p, tmp, thumb=4096)
            assert res2['code'] == 1, (name, res2)
            assert res2['bgra'] == ref_bgra(ref, r['frame_w'],
                                            r['frame_h']), name
            print(f'  {name}: wrapper BGRA exact, diag1={res["diag"][1]}')

        print('== corpus reel 27 ==')
        ok = refused = 0
        for p in sorted(glob.glob(os.path.join(HERE, 'corpus',
                                               'real_*.avif'))):
            r = parse_avif(open(p, 'rb').read())[0]
            code, w, h, yuv, trace = fi_mod.run_asm(exe, p, tmp)
            if code == 0:
                ref = fi_mod.ffmpeg_native_reduced(p)  # v51 fusion
                mae = sum(abs(a - b) for a, b in zip(yuv, ref)) / len(ref)
                assert mae == 0, (p, mae)
                ok += 1
                print(f'  {os.path.basename(p)}: MAE=0 '
                      f'rest={r["enable_restoration"]} lr={r["lr_type"]}')
            else:
                assert code == 1, (p, code)
                refused += 1
        print(f'REEL: {ok}/27 decodes exacts, {refused}/27 refuses proprement')
        assert ok == 24 and refused == 3, (ok, refused)  # v51 fusion

        print('== fuzz mutations/troncatures ==')
        rng = random.Random(51)
        seeds = [open(paths['lr_quad256'], 'rb').read(),
                 open(dpaths['dlf_walk'], 'rb').read(),
                 open(write_tmp(tmp, 'fz_multi',
                                patch_delta_lf(base, multi=1)),
                      'rb').read()]
        n_fuzz = 200 if QUICK else 500
        codes = Counter()
        for i in range(n_fuzz):
            data = bytearray(rng.choice(seeds))
            mode = rng.randrange(3)
            if mode == 0:
                data = data[:rng.randrange(1, len(data))]
            elif mode == 1:
                for _ in range(rng.randrange(1, 20)):
                    data[rng.randrange(len(data))] = rng.randrange(256)
            else:
                for _ in range(rng.randrange(1, 200)):
                    pos = rng.randrange(len(data))
                    data[pos] ^= 1 << rng.randrange(8)
            p = write_tmp(tmp, 'fuzz', bytes(data))
            code, w, h, yuv, trace = fi_mod.run_asm(exe, p, tmp)
            assert code in (0, 1, 2, 3) or code >= 100, (i, code)
            codes[code] += 1
        print(f'  fuzz {n_fuzz}: codes {dict(sorted(codes.items()))}, '
              'aucun crash')
    print('TEST AVIF RESTORATION v51 OK')


if __name__ == '__main__':
    main()
