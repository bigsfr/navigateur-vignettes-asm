#!/usr/bin/env python3
"""Preuve v51 FUSION (integration des 3 copies prouvees) : combinaisons
croisees MAE=0 contre ffmpeg/libdav1d au pix_fmt natif.

- loop restoration 7.17 active x 422/444 x 8/10/12 bits (filtre
  generalise subx/suby + profondeur, spec 7.17.2/3/4) ;
- restoration x SB128, restoration x multi-tuiles ;
- delta_q/delta_lf x 422/444/profondeur, x SB128, x multi-tuiles
  (reset CurrentQIndex/DeltaLF/references LR par tuile) ;
- multi-tuiles x 422/444/profondeur, SB128 x 422/444/profondeur ;
- lossless x 422/444 x 10/12 bits (WHT clamp Max(BitDepth+6,16),
  CfL lossless subx/suby), lossless x tuiles, lossless x SB128 ;
- alpha compose x primaire 444/10 bits et x tuiles si constructible
  par libaom/ffmpeg (sinon saute documente, jamais alpha ignore) ;
- negatifs propres : GBR, 440, SCT/grain reels ;
- corpus reel 27 : compte final mesure (24 decodes exacts attendus) ;
- fuzz mutations/troncatures sur sources croisees, aucun crash.

Chaque cas : flags verifies par ref_avif.py (la feature croisee doit
etre presente dans le flux, pas seulement demandee a l'encodeur).
ffmpeg/libaom/Pillow cote test uniquement, rien dans le produit.
Lancer : python3 tests/avif/test_avif_v51.py [--quick]
"""
import glob, os, random, subprocess, sys, tempfile
from collections import Counter
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ref_avif import parse_avif  # noqa: E402
import test_avif_v51_chroma_depth as cd  # noqa: E402
import test_avif_v51_tiles_alpha as ta  # noqa: E402
import test_avif3 as t3  # noqa: E402

QUICK = '--quick' in sys.argv
HERE = os.path.dirname(os.path.abspath(__file__))
LR = ('enable-cdef=1:enable-restoration=1:enable-filter-intra=1:'
      'enable-intra-edge-filter=1:loopfilter-control=1:sb-size=64')
LR128 = LR.replace('sb-size=64', 'sb-size=128')
NOLR = LR.replace('enable-restoration=1', 'enable-restoration=0')
NOLR128 = LR128.replace('enable-restoration=1', 'enable-restoration=0')
DELTA = ':deltaq-mode=2:delta-lf-mode=1'
TILES = ['-tile-columns', '1', '-tile-rows', '1']

# (nom, w, h, crf, pix, aom, extra, controles ref)
CASES = [
    # restoration active x chroma/profondeur
    ('x_lr_444_8', 256, 256, 30, 'yuv444p', LR, (), 'lr'),
    ('x_lr_444_10', 256, 192, 25, 'yuv444p10le', LR, (), 'lr'),
    ('x_lr_444_12', 192, 192, 30, 'yuv444p12le', LR, (), 'lr'),
    ('x_lr_422_8', 256, 192, 30, 'yuv422p', LR, (), 'lr'),
    ('x_lr_422_10', 256, 192, 25, 'yuv422p10le', LR, (), 'lr'),
    ('x_lr_422_12', 192, 192, 30, 'yuv422p12le', LR, (), 'lr'),
    ('x_lr_420_10', 256, 192, 30, 'yuv420p10le', LR, (), 'lr'),
    # restoration x SB128 / tuiles
    ('x_lr_sb128_420', 256, 256, 30, 'yuv420p', LR128, (), 'lr128'),
    ('x_lr_sb128_444_10', 256, 256, 30, 'yuv444p10le', LR128, (),
     'lr128'),
    ('x_lr_tiles_420', 256, 256, 30, 'yuv420p', LR, TILES, 'lrtiles'),
    ('x_lr_tiles_444_10', 256, 256, 30, 'yuv444p10le', LR, TILES,
     'lrtiles'),
    # delta_q/delta_lf croises
    ('x_delta_444_10', 256, 192, 30, 'yuv444p10le', LR + DELTA, (),
     'delta'),
    ('x_delta_422_12', 256, 192, 30, 'yuv422p12le', LR + DELTA, (),
     'delta'),
    ('x_delta_sb128', 256, 256, 30, 'yuv420p', LR128 + DELTA, (),
     'delta128'),
    ('x_delta_tiles', 256, 256, 30, 'yuv444p', LR + DELTA, TILES,
     'deltatiles'),
    # tuiles / SB128 x chroma/profondeur (sans restoration)
    ('x_tiles_444_12', 256, 256, 30, 'yuv444p12le', NOLR, TILES,
     'tiles'),
    ('x_tiles_422_10', 256, 256, 30, 'yuv422p10le', NOLR, TILES,
     'tiles'),
    ('x_sb128_444_12', 256, 192, 30, 'yuv444p12le', NOLR128, (),
     'sb128'),
    ('x_sb128_422_10', 256, 192, 30, 'yuv422p10le', NOLR128, (),
     'sb128'),
    # lossless croise
    ('x_ll_444_8', 128, 96, 0, 'yuv444p', NOLR, (), 'll'),
    ('x_ll_444_10', 128, 96, 0, 'yuv444p10le', NOLR, (), 'll'),
    ('x_ll_444_12', 128, 96, 0, 'yuv444p12le', NOLR, (), 'll'),
    ('x_ll_422_10', 128, 96, 0, 'yuv422p10le', NOLR, (), 'll'),
    ('x_ll_422_12', 127, 63, 0, 'yuv422p12le', NOLR, (), 'll'),
    ('x_ll_tiles_444', 256, 128, 0, 'yuv444p', NOLR,
     ['-tile-columns', '1'], 'lltiles'),
    ('x_ll_sb128_444', 256, 192, 0, 'yuv444p', NOLR128, (), 'll128'),
]
if not QUICK:
    CASES += [
        ('x_lr_444_10_odd', 333, 257, 35, 'yuv444p10le', LR, (), 'lr'),
        ('x_lr_422_8_odd', 255, 191, 35, 'yuv422p', LR, (), 'lr'),
        ('x_delta_420_12', 256, 192, 35, 'yuv420p12le', LR + DELTA,
         (), 'delta'),
        ('x_lr_tiles_422_12', 256, 256, 35, 'yuv422p12le', LR, TILES,
         'lrtiles'),
        ('x_ll_420_12', 128, 96, 0, 'yuv420p12le', NOLR, (), 'll'),
    ]


def check_flags(name, r, kind):
    if 'lr' in kind or 'delta' in kind:
        assert r['enable_restoration'] == 1, (name, 'resto seq off')
        assert any(r['lr_type']), (name, 'aucun type LR actif',
                                   r['lr_type'])
    if '128' in kind:
        assert r['use128'] == 1, (name, 'pas SB128')
    if 'tiles' in kind:
        assert r['tile_cols'] * r['tile_rows'] > 1, (name, 'pas tuiles')
    if 'delta' in kind:
        assert r['delta_q_present'] == 1, (name, 'pas delta_q')
    if kind.startswith('ll'):
        assert r['coded_lossless'] == 1 and r['base_q'] == 0, \
            (name, 'pas lossless')


def main():
    assert t3.shutil.which('ffmpeg'), 'ffmpeg requis cote test'
    with tempfile.TemporaryDirectory() as tmp:
        exe = cd.build_harness51(tmp)
        paths = {}
        print('== combinaisons croisees MAE=0 (pix natif) ==')
        for name, w, h, crf, pix, aom, extra, kind in CASES:
            p = ta.enc(tmp, name, w, h, crf, pix=pix, aom=aom,
                       extra=list(extra), cpu=2)
            paths[name] = p
            r = parse_avif(open(p, 'rb').read())[0]
            check_flags(name, r, kind)
            r, got, ref = cd.check_mae0(exe, p, tmp, name,
                                        need_both=False)
            t13 = [x for x in got['trace'] if x[0] == 13]
            t17 = [x for x in got['trace'] if x[0] == 17]
            print(f"  {name}: lr={r['lr_type']} unites={len(t13)} "
                  f"rect={len(t17)} tuiles={r['tile_cols']}x"
                  f"{r['tile_rows']} sb128={r['use128']} "
                  f"dq={r['delta_q_present']} dlf="
                  f"{r['delta_lf_present']} ll={r['coded_lossless']}")

        print('== alpha croise (wrapper BGRA+alpha exact) ==')
        wexe = t3.build_wrapper_harness(tmp)
        for name, pix, extra in [
                ('x_alpha_444', 'yuva444p', ()),
                ('x_alpha_444_10', 'yuva444p10le', ()),
                ('x_alpha_tiles', 'yuva420p', ['-tile-columns', '1'])]:
            try:
                p = ta.enc(tmp, name, 128, 96, 30, pix=pix, aom=NOLR,
                           extra=list(extra), cpu=2, alpha=True)
                r = parse_avif(open(p, 'rb').read())[0]
            except Exception as e:  # encodeur ne construit pas ce cas
                print(f'  {name}: non constructible ({e}), saute')
                continue
            if not r.get('alpha_item_id'):
                print(f'  {name}: pas d item alpha emis, saute')
                continue
            wr = t3.run_wrap(wexe, p, tmp)
            assert wr['code'] == 1, (name, wr)
            ref = cd.ffmpeg_native(p, cd.pix_of(r))
            exp = bytearray(cd.ref_bgra16(ref, r))
            alpha = subprocess.run(
                ['ffmpeg', '-v', 'error', '-i', p, '-map', '0:v:1',
                 '-frames:v', '1', '-f', 'rawvideo', '-pix_fmt', 'gray',
                 '-'], capture_output=True, check=True).stdout
            assert len(alpha) == r['frame_w'] * r['frame_h'], name
            for k, a in enumerate(alpha):
                exp[k * 4 + 3] = a
            assert wr['bgra'] == bytes(exp), (name, 'BGRA+alpha')
            print(f"  {name}: BGRA+alpha exact "
                  f"{cd.CHROMA_OF[r['chroma']]} {r['depth']}b "
                  f"tuiles={r['tile_cols']}x{r['tile_rows']}")

        # alpha corpus (generation alpha non emise par ce ffmpeg) :
        # composition wrapper exacte sur les fichiers alpha du corpus
        for base in ('real_64x48_alpha.avif', 'syn_alpha_idat.avif',
                     'syn_alpha_iref_auxc.avif'):
            p = os.path.join(HERE, 'corpus', base)
            r = parse_avif(open(p, 'rb').read())[0]
            assert r.get('alpha_item_id'), base
            wr = t3.run_wrap(wexe, p, tmp)
            assert wr['code'] == 1, (base, wr)
            ref = cd.ffmpeg_native(p, cd.pix_of(r))
            exp = bytearray(cd.ref_bgra16(ref, r))
            alpha = subprocess.run(
                ['ffmpeg', '-v', 'error', '-i', p, '-map', '0:v:1',
                 '-frames:v', '1', '-f', 'rawvideo', '-pix_fmt', 'gray',
                 '-'], capture_output=True, check=True).stdout
            for k, a in enumerate(alpha):
                exp[k * 4 + 3] = a
            assert wr['bgra'] == bytes(exp), (base, 'BGRA+alpha')
            print(f'  {base}: BGRA+alpha exact')

        print('== negatifs propres ==')
        for base in ('real_128x96_avis.avif',
                     'real_333x257_denoise.avif',
                     'real_64x48_gbr.avif'):
            p = os.path.join(HERE, 'corpus', base)
            got = cd.run51(exe, p, tmp)
            assert got['code'] == 1, (base, got['code'])
            print(f'  {base}: refus code=1')
        try:
            p = ta.enc(tmp, 'x_neg_440', 128, 96, 30, pix='yuv440p',
                       aom=NOLR, cpu=2)
            r = parse_avif(open(p, 'rb').read())[0]
            got = cd.run51(exe, p, tmp)
            print(f"  440: chroma={r['chroma']} code={got['code']}")
            if r['chroma'] == 4:
                assert got['code'] == 1
            else:
                print('  440: encodeur convertit en 444, saute')
        except subprocess.CalledProcessError:
            print('  440: encodeur refuse yuv440p, saute')

        print('== corpus reel 27 (wrapper + tuile exacts) ==')
        dec, refused = [], []
        for p in sorted(glob.glob(os.path.join(HERE, 'corpus',
                                               'real_*.avif'))):
            base = os.path.basename(p)
            r = parse_avif(open(p, 'rb').read())[0]
            wr = t3.run_wrap(wexe, p, tmp)
            if wr['code'] == 1:
                got = cd.run51(exe, p, tmp)
                ref = cd.ffmpeg_native(p, cd.pix_of(r))
                assert got['code'] == 0 and got['samples'] == ref, base
                dec.append(base)
            else:
                assert wr['code'] == 4 and (wr['detail'] & 255) == 72, \
                    (base, wr)
                refused.append(base)
        print(f'REEL v51 fusion: {len(dec)}/27 decodes exacts, '
              f'{len(refused)} refuses {refused}')
        assert len(dec) == 24 and len(refused) == 3, (dec, refused)

        print('== fuzz sources croisees (aucun crash) ==')
        rng = random.Random(51)
        fuzz = os.path.join(tmp, 'fuzz.avif')
        srcs = [open(paths[n], 'rb').read() for n in
                ('x_lr_444_10', 'x_lr_tiles_444_10', 'x_ll_444_12',
                 'x_delta_tiles', 'x_sb128_444_12')]
        srcs.append(open(os.path.join(
            HERE, 'corpus', 'real_64x48_alpha.avif'), 'rb').read())
        n = 300 if QUICK else 600
        codes = Counter()
        for trial in range(n):
            data = bytearray(rng.choice(srcs))
            mode = rng.randrange(3)
            if mode == 0:
                data = data[:rng.randrange(1, len(data))]
            elif mode == 1:
                for _ in range(rng.randrange(1, 20)):
                    data[rng.randrange(len(data))] = rng.randrange(256)
            else:
                for _ in range(rng.randrange(1, 4)):
                    data[rng.randrange(len(data))] ^= 1 << rng.randrange(8)
            open(fuzz, 'wb').write(bytes(data))
            got = cd.run51(exe, fuzz, tmp)
            assert got['code'] in (0, 1, 2, 3) or got['code'] >= 100, \
                (trial, got['code'])
            codes[got['code']] += 1
            wr = t3.run_wrap(wexe, fuzz, tmp)
            assert wr['code'] in (0, 1, 2, 3, 4), (trial, wr['code'])
        print(f'fuzz: {n} cas sans crash, codes tuile='
              f'{dict(sorted(codes.items()))}')
    print('OK')


if __name__ == '__main__':
    main()
