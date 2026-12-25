#!/usr/bin/env python3
"""Preuve v55 (copie isolee avif-v55-grain) : film grain synthesis
AV1 7.18, 100% asm, MAE=0 plans natifs uint16 contre ffmpeg/libdav1d
avec -filmgrain 1 explicite, fuzz.

Parametres sequence/frame stockes (info 8192 o), LUT gaussienne
normative 2048, templates + filtre AR lag 0..3, ScalingLut
piecewise-linear, stripes 32 lignes + overlap 27/17 (23/22
sous-echantillonne), chroma avant luma (averageLuma pre-grain),
clip restreint/plein, apres deblock/CDEF/restoration, avant BGRA.

Corpus : reel 27 (attendu 27/27 apres fusion v55 SCT+grain+GBR), generes libaom
-denoise-noise-level (420/444, 8/10/12 bits, lossless, tuiles,
SB128, restoration, alpha+primaire grain, tailles impaires/petites),
422 par chirurgie d'en-tete (libaom ne denoises pas le 422 mais pose
film_grain_present=1), mono+grain non constructible avec les
encodeurs disponibles (libaom: assertion write_film_grain_params ;
SVT force 420) : chemin partage prouve par 444 luma-seule + mono
sans grain (corpus reel).
Chirurgies parametres : lag 0..3, grain_scaling_minus_8 0..3,
ar_coeff_shift_minus_6 0..3, grain_scale_shift 0..3, overlap 0/1,
clip 0/1, chroma_scaling_from_luma, num_y=0 (444 chroma seule ;
420 aucun grain), num_cb/cr=0, points 1/14/10, mult/luma_mult/
offset extremes, coefficients AR extremes, graines 0/0xffff.
Negatifs propres : num_y=15, num_cb=11, x non croissant, 420 un
seul chroma non nul -> code tuile 1 / wrapper 4, jamais faux pixel.
update_grain=0 : syntaxe inter uniquement, non constructible en
keyframe still-picture ; refus propre code (grain_valid=0).
Fuzz : mutations/troncatures deterministes grain reel + chirurgie,
tuile + wrapper, aucun crash.

Lancer : python3 tests/avif/test_avif_grain.py [--quick]
ffmpeg/libaom/Pillow cote test uniquement.
"""
import copy, glob, os, random, re, struct, subprocess, sys, tempfile
HERE = os.path.dirname(os.path.abspath(__file__))
PROJ = os.path.abspath(os.path.join(HERE, '..', '..'))
sys.path.insert(0, HERE)
from ref_avif import parse_avif  # noqa: E402
import test_avif_v51_chroma_depth as cd  # noqa: E402
import test_avif_deblock as db  # noqa: E402

QUICK = '--quick' in sys.argv
CORPUS = os.path.join(HERE, 'corpus')
GRAIN_FILE = os.path.join(CORPUS, 'real_333x257_denoise.avif')
NUMPOS = {0: 0, 1: 4, 2: 12, 3: 24}  # 2*lag*(lag+1)


def ffmpeg_native(path, pix, grain=1):
    out = subprocess.run(
        ['ffmpeg', '-v', 'error', '-filmgrain', str(grain),
         '-c:v', 'libdav1d', '-i', path, '-frames:v', '1',
         '-f', 'rawvideo', '-pix_fmt', pix, '-'],
        capture_output=True, check=True).stdout
    if pix.endswith('le'):
        return list(struct.unpack('<%dH' % (len(out) // 2), out))
    return list(out)


def check_mae0(exe, path, tmp, label, need_grain=True):
    r = parse_avif(open(path, 'rb').read())[0]
    if need_grain:
        assert r['apply_grain'] == 1 and r['grain'], (label, r['apply_grain'])
    ref = ffmpeg_native(path, cd.pix_of(r), 1)
    got = cd.run51(exe, path, tmp)
    assert got['code'] == 0, (label, got['code'])
    assert got['w'] == r['frame_w'] and got['h'] == r['frame_h'] \
        and got['depth'] == r['depth'], label
    assert len(got['samples']) == len(ref), (label, len(got['samples']),
                                              len(ref))
    mx = max((abs(a - b) for a, b in zip(got['samples'], ref)), default=0)
    mae = (sum(abs(a - b) for a, b in zip(got['samples'], ref))
           / len(ref)) if ref else 0
    assert mae == 0 and mx == 0, (label, mae, mx)
    t18 = [t for t in got['trace'] if t[0] == 20]  # trace grain renumerotee 20 a la fusion (18=palette SCT)
    if need_grain:
        assert len(t18) == 1, (label, t18)
        g = r['grain']
        assert t18[0][1] == g['seed'], (label, t18)
        assert t18[0][5] == r['frame_w'] and t18[0][6] == r['frame_h']
    print(f"{label}: MAE=0 max=0 {r['frame_w']}x{r['frame_h']} "
          f"{cd.CHROMA_OF[r['chroma']]} {r['depth']}b"
          + (f" seed={r['grain']['seed']} lag={r['grain']['ar_coeff_lag']} "
             f"y/cb/cr={len(r['grain']['y_points'])}/"
             f"{len(r['grain']['cb_points'])}/{len(r['grain']['cr_points'])} "
             f"cfl={r['grain']['chroma_from_luma']} "
             f"ov={r['grain']['overlap']} clip={r['grain']['clip']}"
             if need_grain else ""))
    return r


def make_png(path, w, h, seed=7, alpha=False):
    from PIL import Image
    rnd = random.Random(seed)
    im = Image.new('RGBA' if alpha else 'RGB', (w, h))
    px = im.load()
    for y in range(h):
        for x in range(w):
            c = (x * 255 // max(w - 1, 1), y * 255 // max(h - 1, 1),
                 (x * 3 + y * 5) % 256)
            c = tuple(max(0, min(255, v + rnd.randint(-30, 30))) for v in c)
            px[x, y] = c + (90 + (x * 2) % 160,) if alpha else c
    im.save(path)


def gen(tmp, name, w, h, pix='yuv420p', crf=30, denoise=12, extra=(),
        aom=None, alpha=False, seed=7):
    png = os.path.join(tmp, name + '.png')
    make_png(png, w, h, seed=seed, alpha=alpha)
    out = os.path.join(tmp, name + '.avif')
    if alpha:
        cmd = ['ffmpeg', '-y', '-v', 'error', '-i', png,
               '-filter_complex', '[0:v]split[a][b];[b]alphaextract[al]',
               '-map', '[a]', '-map', '[al]', '-frames:v', '1',
               '-c:v:0', 'libaom-av1', '-still-picture:v:0', '1',
               '-cpu-used:v:0', '8', '-pix_fmt:v:0', pix,
               '-crf:v:0', str(crf), '-denoise-noise-level:v:0',
               str(denoise),
               '-c:v:1', 'libaom-av1', '-still-picture:v:1', '1',
               '-cpu-used:v:1', '8', '-pix_fmt:v:1', 'gray',
               '-crf:v:1', '30', out]
    else:
        cmd = ['ffmpeg', '-y', '-v', 'error', '-i', png, '-frames:v', '1',
               '-c:v', 'libaom-av1', '-still-picture', '1', '-cpu-used',
               '8', '-pix_fmt', pix, '-crf', str(crf),
               '-denoise-noise-level', str(denoise),
               '-enable-palette', '0', '-enable-intrabc', '0'] \
            + list(extra) + (['-aom-params', aom] if aom else []) + [out]
    subprocess.run(cmd, check=True, capture_output=True)
    return out


def grain_bits(g, mono, subx, suby):
    """Syntaxe film_grain_params keyframe (update_grain implicite 1)."""
    bits = [(1, 1), (g['seed'] & 0xffff, 16),
            (len(g['y_points']), 4)]
    for x, y in g['y_points']:
        bits += [(x, 8), (y, 8)]
    cfl = 0 if mono else g['chroma_from_luma']
    if not mono:
        bits.append((cfl, 1))
    no_chroma = mono or cfl or (subx and suby and not g['y_points'])
    if not no_chroma:
        bits.append((len(g['cb_points']), 4))
        for x, y in g['cb_points']:
            bits += [(x, 8), (y, 8)]
        bits.append((len(g['cr_points']), 4))
        for x, y in g['cr_points']:
            bits += [(x, 8), (y, 8)]
    bits += [(g['grain_scaling_minus_8'], 2), (g['ar_coeff_lag'], 2)]
    npl = NUMPOS[g['ar_coeff_lag']]
    npc = npl + 1 if g['y_points'] else npl
    if g['y_points']:
        assert len(g['ar_y']) == npl
        bits += [(v & 0xff, 8) for v in g['ar_y']]
    if cfl or g['cb_points']:
        assert len(g['ar_cb']) == npc
        bits += [(v & 0xff, 8) for v in g['ar_cb']]
    if cfl or g['cr_points']:
        assert len(g['ar_cr']) == npc
        bits += [(v & 0xff, 8) for v in g['ar_cr']]
    bits += [(g['ar_coeff_shift_minus_6'], 2),
             (g['grain_scale_shift'], 2)]
    if g['cb_points']:
        bits += [(g['cb_mult'], 8), (g['cb_luma_mult'], 8),
                 (g['cb_offset'], 9)]
    if g['cr_points']:
        bits += [(g['cr_mult'], 8), (g['cr_luma_mult'], 8),
                 (g['cr_offset'], 9)]
    bits += [(g['overlap'], 1), (g['clip'], 1)]
    return bits


def ar(n, base=128, spread=40, seed=1):
    rnd = random.Random(seed)
    return [max(0, min(255, base + rnd.randint(-spread, spread)))
            for _ in range(n)]


def surgery(tmp, name, base_path, mutate):
    data = open(base_path, 'rb').read()
    r = parse_avif(data)[0]
    assert r['film_grain_present'] == 1, name
    g = copy.deepcopy(r['grain']) if r['grain'] else dict(
        seed=12345, y_points=[(0, 40), (128, 30), (255, 35)],
        cb_points=[(0, 35), (255, 30)], cr_points=[(0, 35), (255, 30)],
        chroma_from_luma=0, ar_y=[], ar_cb=[], ar_cr=[],
        grain_scaling_minus_8=3, ar_coeff_lag=3,
        ar_coeff_shift_minus_6=2, grain_scale_shift=0,
        cb_mult=128, cb_luma_mult=192, cb_offset=256,
        cr_mult=128, cr_luma_mult=192, cr_offset=256,
        overlap=1, clip=0)
    mutate(g)
    # longueurs AR coherentes avec lag/points apres mutation
    npl = NUMPOS[g['ar_coeff_lag']]
    npc = npl + 1 if g['y_points'] else npl
    if len(g['ar_y']) != npl:
        g['ar_y'] = ar(npl, seed=11)
    if len(g['ar_cb']) != npc:
        g['ar_cb'] = ar(npc, seed=12)
    if len(g['ar_cr']) != npc:
        g['ar_cr'] = ar(npc, seed=13)
    bits = grain_bits(g, r['mono'], r['subsx'], r['subsy'])
    out_data = db.header_surgery(data, r['_grain_bit_start'],
                                  r['_grain_bit_end'], bits)
    path = os.path.join(tmp, name + '.avif')
    open(path, 'wb').write(out_data)
    r2 = parse_avif(out_data)[0]
    assert r2['apply_grain'] == 1, name
    return path


def main():
    tmp = tempfile.mkdtemp(prefix='avif-grain-')
    exe = cd.build_harness51(tmp)
    n_mae = 0

    # LUT gaussienne : transcription normative controlee
    src = open(os.path.join(PROJ, 'avif3.inc')).read()
    seg = src.split('A3_GAUSSIAN:')[1]
    vals = [int(v) for v in re.findall(r'-?\d+', '\n'.join(
        l.split(';')[0] for l in seg.splitlines()
        if l.strip().startswith('dw')))]
    assert len(vals) == 2048, len(vals)
    assert vals[:12] == [56, 568, -180, 172, 124, -84, 172, -64,
                         -900, 24, 820, 224]
    assert vals[-8:] == [-80, 32, -16, 280, 288, 944, 428, -484]
    assert all(v % 4 == 0 for v in vals)
    mean = sum(vals) / 2048
    var = sum((v - mean) ** 2 for v in vals) / 2048
    print(f"Gaussian_Sequence: 2048 valeurs, min={min(vals)} "
          f"max={max(vals)} moyenne={mean:.6f} ecart-type={var ** .5:.3f}")

    # reel grain + effet reel (grain on != grain off chez dav1d)
    r = check_mae0(exe, GRAIN_FILE, tmp, 'reel denoise 333x257')
    n_mae += 1
    on = ffmpeg_native(GRAIN_FILE, 'yuv420p', 1)
    off = ffmpeg_native(GRAIN_FILE, 'yuv420p', 0)
    ndiff = sum(1 for a, b in zip(on, off) if a != b)
    assert ndiff > len(on) // 4, ndiff
    print(f"effet grain dav1d reel: {ndiff}/{len(on)} echantillons "
          f"modifies vs -filmgrain 0")

    # champs info 8192 vs ref
    info_exe = os.path.join(tmp, 'harness_info')
    subprocess.run(['nasm', '-f', 'elf64', 'harness_info.asm', '-o',
                    info_exe + '.o'], cwd=HERE, check=True)
    subprocess.run(['ld', info_exe + '.o', '-o', info_exe], check=True)
    subprocess.run([info_exe, GRAIN_FILE, tmp + '/info.bin'],
                   check=True, capture_output=True)
    d = open(tmp + '/info.bin', 'rb').read()
    assert len(d) == 4 + 8192, len(d)
    info = d[4:]
    def u32(off):
        return struct.unpack_from('<I', info, off)[0]
    g = r['grain']
    assert u32(4096) == g['seed'] and u32(4100) == 1
    assert u32(4104) == len(g['y_points'])
    assert u32(4108) == len(g['cb_points'])
    assert u32(4112) == len(g['cr_points'])
    assert u32(4124) == g['ar_coeff_lag'] and u32(4168) == 1
    assert list(info[4180:4180 + len(g['y_points'])]) == \
        [x for x, _ in g['y_points']]
    assert list(info[4248:4248 + len(g['ar_y'])]) == g['ar_y']
    print("info 8192: seed/points/lag/grain_valid/AR_y exacts vs ref")

    # generes libaom denoise
    cases = [
        ('g420_8', 333, 257, 'yuv420p', 30, 12, (), None),
        ('g420_8_petit', 97, 65, 'yuv420p', 30, 12, (), None),
        ('g444_8', 200, 150, 'yuv444p', 30, 12, (), None),
        ('g420_10', 200, 150, 'yuv420p10le', 30, 12, (), None),
        ('g444_10', 129, 97, 'yuv444p10le', 28, 16, (), None),
        ('g420_12', 128, 96, 'yuv420p12le', 30, 12, (), None),
        ('g444_12', 200, 150, 'yuv444p12le', 30, 12, (), None),
        ('g_lossless', 128, 96, 'yuv420p', 0, 12, (), None),
        ('g_tuiles', 512, 384, 'yuv420p', 30, 12,
         ('-tiles', '2x2'), None),
        ('g_sb128', 256, 192, 'yuv420p', 30, 12, (),
         'sb-size=128:enable-restoration=1'),
        ('g_resto', 256, 192, 'yuv420p', 36, 12, (),
         'enable-restoration=1:enable-cdef=1'),
    ]
    if QUICK:
        cases = cases[:6] + cases[8:10]
    gen_paths = {}
    for name, w, h, pix, crf, dn, extra, aom in cases:
        p = gen(tmp, name, w, h, pix, crf, dn, extra, aom)
        gen_paths[name] = p
        rr = parse_avif(open(p, 'rb').read())[0]
        assert rr['apply_grain'] == 1, (name, 'encodeur sans grain')
        check_mae0(exe, p, tmp, name)
        n_mae += 1

    # alpha + grain primaire (wrapper BGRA plus bas)
    alpha_path = gen(tmp, 'g_alpha', 128, 96, alpha=True)
    check_mae0(exe, alpha_path, tmp, 'g_alpha primaire')
    n_mae += 1

    # 422 par chirurgie (present=1, apply=0 chez libaom)
    base422 = gen(tmp, 'base422', 200, 150, 'yuv422p', 30, 12)
    r422 = parse_avif(open(base422, 'rb').read())[0]
    assert r422['film_grain_present'] == 1 and r422['apply_grain'] == 0
    p = surgery(tmp, 'g422_chir', base422, lambda g: None)
    check_mae0(exe, p, tmp, 'g422 chirurgie')
    n_mae += 1
    base422_10 = gen(tmp, 'base422_10', 129, 97, 'yuv422p10le', 30, 12)
    p = surgery(tmp, 'g422_10_chir', base422_10, lambda g: None)
    check_mae0(exe, p, tmp, 'g422_10 chirurgie')
    n_mae += 1

    # chirurgies parametres sur bases 420 8b / 444 8b / 420 10b
    base420 = gen_paths['g420_8_petit']
    base444 = gen_paths.get('g444_8') or gen(tmp, 'b444', 200, 150,
                                              'yuv444p')
    base10 = gen_paths.get('g420_10') or gen(tmp, 'b10', 200, 150,
                                              'yuv420p10le')

    def mut(**kw):
        def f(g):
            for k, v in kw.items():
                g[k] = v
        return f
    sur = [
        ('lag0', base420, mut(ar_coeff_lag=0)),
        ('lag1', base420, mut(ar_coeff_lag=1)),
        ('lag2', base420, mut(ar_coeff_lag=2)),
        ('lag3_ar_extremes', base420,
         lambda g: (g.update(ar_coeff_lag=3),
                    g.update(ar_y=[0, 255] * 12,
                             ar_cb=[255, 0] * 12 + [128],
                             ar_cr=[128] * 25))),
        ('overlap0', base420, mut(overlap=0)),
        ('clip1', base420, mut(clip=1,
                               y_points=[(0, 255), (255, 255)],
                               cb_points=[(0, 255), (255, 255)],
                               cr_points=[(0, 255), (255, 255)])),
        ('clip0_fort', base420, mut(clip=0,
                                    y_points=[(0, 255), (255, 255)],
                                    cb_points=[(0, 255), (255, 255)],
                                    cr_points=[(0, 255), (255, 255)])),
        ('scaling_m8_0', base420, mut(grain_scaling_minus_8=0)),
        ('scaling_m8_1', base420, mut(grain_scaling_minus_8=1)),
        ('scaling_m8_2', base420, mut(grain_scaling_minus_8=2)),
        ('ar_shift_0', base420, mut(ar_coeff_shift_minus_6=0)),
        ('ar_shift_3', base420, mut(ar_coeff_shift_minus_6=3)),
        ('scale_shift_1', base420, mut(grain_scale_shift=1)),
        ('scale_shift_3', base420, mut(grain_scale_shift=3)),
        ('seed0', base420, mut(seed=0)),
        ('seed_ffff', base420, mut(seed=0xffff)),
        ('chroma_from_luma', base420, mut(chroma_from_luma=1)),
        ('cfl_lag0', base420, mut(chroma_from_luma=1, ar_coeff_lag=0)),
        ('points_max', base420, mut(
            y_points=[(i * 255 // 13, 20 + i * 3) for i in range(14)],
            cb_points=[(i * 255 // 9, 25 + i * 2) for i in range(10)],
            cr_points=[(i * 255 // 9, 30) for i in range(10)])),
        ('point_unique', base420, mut(y_points=[(100, 80)],
                                       cb_points=[(50, 70)],
                                       cr_points=[(200, 60)])),
        ('scaling_zero', base420, mut(y_points=[(0, 0), (255, 0)],
                                       cb_points=[(0, 0), (255, 0)],
                                       cr_points=[(0, 0), (255, 0)])),
        ('mult_extremes', base420, mut(cb_mult=0, cb_luma_mult=255,
                                        cb_offset=0, cr_mult=255,
                                        cr_luma_mult=0, cr_offset=511)),
        ('num_y0_420', base420, mut(y_points=[])),
        ('num_y0_444_chroma', base444, mut(y_points=[])),
        ('cb0_444', base444, mut(cb_points=[])),
        ('cr0_444', base444, mut(cr_points=[])),
        ('cb_cr0_444', base444, mut(cb_points=[], cr_points=[])),
        ('cfl_444', base444, mut(chroma_from_luma=1)),
        ('lag0_444', base444, mut(ar_coeff_lag=0)),
        ('clip1_10b', base10, mut(clip=1,
                                    y_points=[(0, 255), (255, 255)],
                                    cb_points=[(0, 255), (255, 255)],
                                    cr_points=[(0, 255), (255, 255)])),
        ('scale_shift_2_10b', base10, mut(grain_scale_shift=2)),
        ('points_pente_10b', base10, mut(
            y_points=[(0, 0), (10, 255), (245, 0), (255, 255)])),
    ]
    if QUICK:
        sur = sur[::2]
    for name, base, f in sur:
        p = surgery(tmp, 'sur_' + name, base, f)
        check_mae0(exe, p, tmp, 'chirurgie ' + name)
        n_mae += 1

    # negatifs propres (tuile code 1)
    neg = [
        ('num_y15', base420, mut(y_points=[(i * 16, 30)
                                            for i in range(15)])),
        ('num_cb11', base444, mut(cb_points=[(i * 23, 30)
                                              for i in range(11)])),
        ('x_egal', base420, mut(y_points=[(0, 30), (0, 40), (255, 30)])),
        ('x_decroissant', base420, mut(cb_points=[(200, 30), (100, 30)])),
        ('420_cb_seul', base420, mut(cr_points=[])),
        ('420_cr_seul', base420, mut(cb_points=[])),
    ]
    for name, base, f in neg:
        p = surgery(tmp, 'neg_' + name, base, f)
        got = cd.run51(exe, p, tmp)
        assert got['code'] == 1, (name, got['code'])
        print(f"negatif {name}: refus propre code=1")

    # corpus reel complet
    ok = refus = 0
    refus_names = []
    for path in sorted(glob.glob(os.path.join(CORPUS, 'real_*.avif'))):
        got = cd.run51(exe, path, tmp)
        if got['code'] == 0:
            r = parse_avif(open(path, 'rb').read())[0]
            ref = ffmpeg_native(path, cd.pix_of(r), 1)
            assert got['samples'] == ref, path
            ok += 1
        else:
            assert got['code'] == 1, (path, got['code'])
            refus += 1
            refus_names.append(os.path.basename(path))
    print(f"corpus reel: {ok}/27 decodes exacts MAE=0, refus {refus}: "
          f"{refus_names}")
    assert ok == 27 and refus == 0, (ok, refus_names)

    # wrapper BGRA + workneed/budget grain
    from test_avif3 import build_wrapper_harness, ref_bgra, run_wrap
    wexe = build_wrapper_harness(tmp)
    res = run_wrap(wexe, GRAIN_FILE, tmp)
    assert res['code'] == 1, res
    ref = ffmpeg_native(GRAIN_FILE, 'yuv420p', 1)
    assert res['bgra'] == ref_bgra(bytes(ref), 333, 257), 'BGRA grain'
    print(f"wrapper grain reel: BGRA exact, workneed={res['workneed']} "
          f"budget_restant={res['budget_left']}")
    res2 = run_wrap(wexe, GRAIN_FILE, tmp, workcap=1024)
    assert res2['code'] == 3 and res2['workneed'] > 1024, res2
    res3 = run_wrap(wexe, GRAIN_FILE, tmp, workcap=res2['workneed'])
    assert res3['code'] == 1 and res3['bgra'] == res['bgra'], res3['code']
    print(f"wrapper grow: workcap 1024 -> code3 workneed="
          f"{res2['workneed']}, puis code1 BGRA identique")
    res4 = run_wrap(wexe, GRAIN_FILE, tmp, budget=1000)
    assert res4['code'] == 0 and res4['detail'] == 33 + (1 << 8), res4
    print("wrapper budget grain: placeholder code0 detail289 (33+256)")
    # alpha+grain wrapper : A depuis item alpha dav1d, RGB grain
    res = run_wrap(wexe, alpha_path, tmp)
    assert res['code'] == 1, res
    ra = parse_avif(open(alpha_path, 'rb').read())[0]
    ref = ffmpeg_native(alpha_path, cd.pix_of(ra), 1)
    exp = bytearray(ref_bgra(bytes(ref), ra['frame_w'], ra['frame_h']))
    alpha_ref = subprocess.run(
        ['ffmpeg', '-v', 'error', '-c:v', 'libdav1d', '-i', alpha_path,
         '-map', '0:v:1', '-frames:v', '1', '-f', 'rawvideo',
         '-pix_fmt', 'gray', '-'], capture_output=True, check=True).stdout
    for i, a in enumerate(alpha_ref[:ra['frame_w'] * ra['frame_h']]):
        exp[i * 4 + 3] = a
    assert res['bgra'] == bytes(exp), 'BGRA alpha+grain'
    print("wrapper alpha+grain primaire: BGRA exact (A=item alpha)")
    # negatif wrapper : diag bit grain 32
    p = surgery(tmp, 'neg_wrap', base420,
                mut(y_points=[(i * 16, 30) for i in range(15)]))
    res = run_wrap(wexe, p, tmp)
    assert res['code'] == 4 and res['diag'][1] & 32, res
    print(f"wrapper negatif grain: code4 detail={res['detail']} "
          f"diag={res['diag']} (bit grain 32)")

    # fuzz deterministe
    rnd = random.Random(20261225)
    seeds = [open(GRAIN_FILE, 'rb').read(),
             open(surgery(tmp, 'fuzz_base', base420,
                          mut(overlap=0, clip=1)), 'rb').read(),
             open(alpha_path, 'rb').read()]
    n_fuzz = 300 if QUICK else 600
    codes = {}
    for i in range(n_fuzz):
        data = bytearray(rnd.choice(seeds))
        mode = rnd.randrange(3)
        if mode == 0:
            data = data[:rnd.randrange(len(data))]
        elif mode == 1:
            for _ in range(rnd.randrange(1, 24)):
                data[rnd.randrange(len(data))] = rnd.randrange(256)
        else:  # mutations ciblees tete de frame (zone grain)
            for _ in range(rnd.randrange(1, 12)):
                pos = rnd.randrange(min(len(data), 4096))
                data[pos] ^= 1 << rnd.randrange(8)
        fp = os.path.join(tmp, 'fuzz.avif')
        open(fp, 'wb').write(bytes(data))
        got = cd.run51(exe, fp, tmp)
        assert got['code'] in (0, 1, 2, 3) or got['code'] >= 100, \
            (i, got['code'])
        codes[got['code']] = codes.get(got['code'], 0) + 1
        if i % 3 == 0:
            res = run_wrap(wexe, fp, tmp)
            assert res['code'] in (0, 1, 2, 3, 4), (i, res['code'])
    print(f"fuzz: {n_fuzz} cas tuile (+{n_fuzz // 3} wrapper), "
          f"codes tuile {codes}, aucun crash")
    print(f"TOTAL grain: {n_mae} cas MAE=0, corpus reel 27/27, "
          f"{len(neg)} negatifs, fuzz {n_fuzz} OK")


if __name__ == '__main__':
    main()
