#!/usr/bin/env python3
"""Fusion v55 SCT + grain + GBR sur v54 : corpus reel 27/27 et
croisements constructibles, MAE=0 vs ffmpeg/libdav1d pix natif
(-filmgrain 1 explicite), wrapper DecodeAvifNative code 1.

Croisements prouves ici : GBR x palette/intrabc (8/10 bits),
GBR x grain, palette x grain (libaom denoise : allow_sct=1,
palette active, grain applique ; intrabc force a 0 par
l'encodeur dans ce mode), alpha compose x primaire SCT.
GBR x SCT x grain simultanes : non constructible avec libaom
(le denoise desactive SCT sur GBR, allow_sct=0 mesure) ;
chemins orthogonaux prouves deux a deux ci-dessus.
Trace grain = type 20 (18 palette / 19 intrabc SCT).
"""
import glob, os, random, struct, subprocess, sys, tempfile
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import test_avif_sct as sct
import test_avif_v51_chroma_depth as cd
import test_avif3 as t3
import test_avif_v51_tiles_alpha as ta
from gen_sct_corpus import pattern
from ref_avif import parse_avif

HERE = os.path.dirname(os.path.abspath(__file__))
QUICK = '--quick' in sys.argv

CASES = [
    # nom, motif, w, h, pix, options ffmpeg, controles (cles parse)
    ('x_gbr_pal', 'glyphs', 256, 192, 'gbrp',
     ['-enable-palette', '1'], dict(mc=0, allow_sct=1)),
    ('x_gbr_ibc', 'repeat', 384, 288, 'gbrp',
     ['-enable-palette', '1', '-enable-intrabc', '1'],
     dict(mc=0, allow_sct=1, allow_intrabc=1)),
    ('x_gbr10_pal', 'glyphs', 256, 192, 'gbrp10le',
     ['-enable-palette', '1'], dict(mc=0, allow_sct=1, depth=10)),
    ('x_gbr_grain', 'grad', 256, 192, 'gbrp',
     ['-denoise-noise-level', '12'], dict(mc=0, apply_grain=1)),
    ('x_pal_grain', 'repeat', 384, 288, 'yuv420p',
     ['-enable-palette', '1', '-enable-intrabc', '1',
      '-denoise-noise-level', '12'],
     dict(allow_sct=1, apply_grain=1)),
]


def enc(tmp, name, kind, w, h, pix, extra):
    png = os.path.join(tmp, name + '.png')
    pattern(kind, w, h).save(png)
    avif = os.path.join(tmp, name + '.avif')
    subprocess.run(
        ['ffmpeg', '-v', 'error', '-y', '-i', png, '-c:v', 'libaom-av1',
         '-still-picture', '1', '-crf', '30', '-b:v', '0',
         '-cpu-used', '2', '-pix_fmt', pix] + extra + [avif],
        check=True)
    return avif


def main():
    with tempfile.TemporaryDirectory() as tmp:
        exe = sct.build(tmp)
        wexe = t3.build_wrapper_harness(tmp)
        seeds = []
        print('== croisements SCT/grain/GBR ==')
        for name, kind, w, h, pix, extra, want in CASES:
            p = enc(tmp, name, kind, w, h, pix, extra)
            r = parse_avif(open(p, 'rb').read())[0]
            for k, v in want.items():
                assert r.get(k) == v, (name, k, r.get(k), v)
            r2, got = sct.check(exe, p, tmp)
            t20 = [t for t in got['trace'] if t[0] == 20]
            if want.get('apply_grain'):
                assert len(t20) == 1, (name, 'trace grain 20', t20)
            wr = t3.run_wrap(wexe, p, tmp)
            assert wr['code'] == 1, (name, wr['code'], wr['detail'])
            print(f'  {name}: wrapper code=1 workneed={wr["workneed"]}')
            seeds.append(open(p, 'rb').read())

        print('== alpha compose x primaire SCT ==')
        png = os.path.join(tmp, 'x_alpha_sct.png')
        ta.make_png(png, 256, 192, 'photo', True)
        # motif ecran par-dessus pour exercer la palette
        from PIL import Image
        im = pattern('glyphs', 256, 192).convert('RGBA')
        im.putalpha(Image.linear_gradient('L').resize((256, 192)))
        im.save(png)
        avif = os.path.join(tmp, 'x_alpha_sct.avif')
        subprocess.run(
            ['ffmpeg', '-y', '-v', 'error', '-i', png,
             '-filter_complex',
             '[0:v]split[a][b];[b]alphaextract[al]',
             '-map', '[a]', '-map', '[al]', '-frames:v', '1',
             '-c:v:0', 'libaom-av1', '-c:v:1', 'libaom-av1',
             '-still-picture', '1', '-cpu-used', '2',
             '-pix_fmt:0', 'yuv420p', '-pix_fmt:1', 'gray',
             '-crf', '30', '-enable-palette:0', '1',
             '-enable-intrabc:0', '1', avif], check=True)
        r = parse_avif(open(avif, 'rb').read())[0]
        assert r.get('alpha_item_id') and r.get('allow_sct') == 1, r
        sct.check(exe, avif, tmp)
        wr = t3.run_wrap(wexe, avif, tmp)
        assert wr['code'] == 1, wr
        alpha = subprocess.run(
            ['ffmpeg', '-v', 'error', '-i', avif, '-map', '0:v:1',
             '-frames:v', '1', '-f', 'rawvideo', '-pix_fmt', 'gray', '-'],
            capture_output=True, check=True).stdout
        got_a = bytes(wr['bgra'][i * 4 + 3] for i in range(256 * 192))
        assert got_a == alpha[:256 * 192], 'canal A alpha x SCT'
        print('  x_alpha_sct: tuile MAE=0, wrapper code=1, A exact')
        seeds.append(open(avif, 'rb').read())

        print('== corpus reel 27 : tuile MAE=0 + wrapper code 1 ==')
        dec = []
        for p in sorted(glob.glob(os.path.join(HERE, 'corpus',
                                               'real_*.avif'))):
            base = os.path.basename(p)
            r = parse_avif(open(p, 'rb').read())[0]
            got = cd.run51(exe, p, tmp)
            assert got['code'] == 0, (base, got['code'])
            ref = cd.ffmpeg_native(p, cd.pix_of(r))
            assert got['samples'] == ref, base
            wr = t3.run_wrap(wexe, p, tmp)
            assert wr['code'] == 1, (base, wr['code'], wr['detail'])
            dec.append(base)
            if base in ('real_128x96_avis.avif',
                        'real_333x257_denoise.avif',
                        'real_64x48_gbr.avif'):
                seeds.append(open(p, 'rb').read())
                # grow workneed : code 3 puis BGRA identique
                small = t3.run_wrap(wexe, p, tmp, workcap=1024)
                assert small['code'] == 3 and small['workneed'] > 1024
                again = t3.run_wrap(wexe, p, tmp,
                                    workcap=small['workneed'])
                assert again['code'] == 1 and again['bgra'] == wr['bgra']
                print(f'  {base}: MAE=0 wrapper=1 '
                      f'workneed={wr["workneed"]} grow OK')
        print(f'REEL fusion v55: {len(dec)}/27 decodes exacts')
        assert len(dec) == 27, dec

        print('== fuzz fusion (aucun crash, codes propres) ==')
        rng = random.Random(20261225)
        n = 300 if QUICK else 900
        codes = {}
        mut = os.path.join(tmp, 'mut.avif')
        for i in range(n):
            data = bytearray(rng.choice(seeds))
            if i % 3 == 2:
                data = data[:max(1, int(len(data) *
                                         rng.choice((0.1, 0.5, 0.9,
                                                     0.99))))]
            else:
                for _ in range(rng.randint(1, 8)):
                    data[rng.randrange(len(data))] = rng.randrange(256)
            open(mut, 'wb').write(bytes(data))
            got = cd.run51(exe, mut, tmp)
            codes[got['code']] = codes.get(got['code'], 0) + 1
            assert got['code'] in (0, 1, 2, 3) or got['code'] >= 100, got
        print(f'fuzz fusion: {n} cas, codes={dict(sorted(codes.items()))}')
    print('OK fusion v55 SCT+grain+GBR : 27/27')


if __name__ == '__main__':
    main()
