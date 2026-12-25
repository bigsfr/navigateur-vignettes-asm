#!/usr/bin/env python3
"""Preuve v51 chantier C (copie isolee avif-v51-tiles-alpha) :
multi-tuiles (<=32), SB128, alpha AVIF compose, lossless.
MAE=0 contre ffmpeg/libdav1d, corpus genere libaom + corpus reel
wrapper (compte mesure), fuzz sans crash.
ffmpeg/libaom/Pillow cote test uniquement.
Lancer : python3 tests/avif/test_avif_v51_tiles_alpha.py [--quick]
"""
import glob, os, random, struct, subprocess, sys, tempfile
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import test_avif3 as t
from ref_avif import parse_avif

QUICK = '--quick' in sys.argv
CORPUS1 = t.CORPUS1


def make_png(path, w, h, kind='photo', alpha=False):
    from PIL import Image
    im = Image.new('RGBA' if alpha else 'RGB', (w, h)); px = im.load()
    for y in range(h):
        for x in range(w):
            n = ((x * 1103515245 + y * 12345) >> 8) % 61 - 30
            edge = 120 if (x // 64 + y // 64) % 2 else 0
            r = max(0, min(255, x * 255 // max(w - 1, 1) + n + edge - 60))
            g = max(0, min(255, y * 255 // max(h - 1, 1) - n))
            b = (x * 7 + y * 11 + n) % 256
            if kind == 'const':
                r, g, b = 100, 150, 200
            elif kind == 'grad':
                r, g, b = x * 255 // max(w - 1, 1), y * 255 // max(h - 1, 1), 128
            px[x, y] = (r, g, b, (x * 3 + y * 5) % 256) if alpha else (r, g, b)
    im.save(path)
    return path


def enc(tmp, name, w, h, crf, pix='yuv420p', aom='enable-restoration=0',
        extra=(), kind='photo', cpu=4, alpha=False):
    png = make_png(os.path.join(tmp, name + '.png'), w, h, kind, alpha)
    avif = os.path.join(tmp, name + '.avif')
    subprocess.run(['ffmpeg', '-y', '-v', 'error', '-i', png,
                    '-frames:v', '1', '-c:v', 'libaom-av1',
                    '-still-picture', '1', '-cpu-used', str(cpu),
                    '-pix_fmt', pix, '-crf', str(crf),
                    '-enable-palette', '0', '-enable-intrabc', '0']
                   + list(extra) + ['-aom-params', aom, avif], check=True)
    return avif


def info(path):
    return parse_avif(open(path, 'rb').read())[0]


def main():
    assert t.shutil.which('ffmpeg')
    with tempfile.TemporaryDirectory() as tmp:
        exe = t.build_harness(tmp)
        wexe = t.build_wrapper_harness(tmp)
        print('== tuiles generees (frontieres edge/deblock/CDEF) ==')
        tile_cases = [
            ('tiles2x1', 256, 128, 15, ['-tile-columns', '1']),
            ('tiles1x2', 128, 256, 40, ['-tile-rows', '1']),
            ('tiles2x2', 256, 256, 40, ['-tile-columns', '1', '-tile-rows', '1']),
            ('tiles4x1', 512, 128, 15, ['-tile-columns', '2']),
            ('tiles4x1_lf', 512, 128, 45, ['-tile-columns', '2']),
            ('tiles2x2_odd', 255, 191, 15, ['-tile-columns', '1', '-tile-rows', '1']),
        ]
        for name, w, h, crf, extra in tile_cases:
            p = enc(tmp, name, w, h, crf, extra=extra)
            i = info(p)
            assert i['tile_cols'] * i['tile_rows'] > 1, (name, i)
            assert i['tiles_located'] == i['tile_cols'] * i['tile_rows']
            t.check_mae0(exe, p, tmp)
            print(f"  {name}: tuiles {i['tile_cols']}x{i['tile_rows']} "
                  f"lf={i['lf_levels']} cdef={i['enable_cdef']}")
        print('== SB128 genere (partition W128, chunks residual) ==')
        sb = 'sb-size=128:enable-restoration=0'
        for name, w, h, crf, pix, kind in [
                ('sb128_256x192', 256, 192, 30, 'yuv420p', 'photo'),
                ('sb128_255x191', 255, 191, 20, 'yuv420p', 'photo'),
                ('sb128_const128', 128, 128, 30, 'yuv420p', 'const'),
                ('sb128_noise128', 128, 128, 30, 'yuv420p', 'photo'),
                ('sb128_gray256', 256, 256, 30, 'gray', 'photo'),
                ('sb128_lossless', 256, 192, 0, 'yuv420p', 'photo')]:
            p = enc(tmp, name, w, h, crf, pix=pix, aom=sb, kind=kind)
            i = info(p)
            assert i['use128'] == 1, (name, i)
            t.check_mae0(exe, p, tmp, 'gray' if pix == 'gray' else 'yuv420p')
        p = enc(tmp, 'sb128_tiles2x2', 256, 256, 30, aom=sb,
                extra=['-tile-columns', '1', '-tile-rows', '1'])
        i = info(p)
        assert i['use128'] == 1 and i['tile_cols'] == 2
        t.check_mae0(exe, p, tmp)
        print('== lossless genere (WHT, CfL lossless) ==')
        for name, w, h, pix, kind in [
                ('ll_grad16', 16, 16, 'yuv420p', 'grad'),
                ('ll_photo64x48', 64, 48, 'yuv420p', 'photo'),
                ('ll_photo32x32', 32, 32, 'yuv420p', 'photo'),
                ('ll_gray64x48', 64, 48, 'gray', 'photo'),
                ('ll_odd127x63', 127, 63, 'yuv420p', 'photo')]:
            p = enc(tmp, name, w, h, 0, pix=pix, kind=kind, cpu=2)
            i = info(p)
            assert i['coded_lossless'] == 1 and i['base_q'] == 0, (name, i)
            t.check_mae0(exe, p, tmp, 'gray' if pix == 'gray' else 'yuv420p')
        p = enc(tmp, 'll_tiles2x1', 256, 128, 0, cpu=4,
                extra=['-tile-columns', '1'])
        assert info(p)['coded_lossless'] == 1
        t.check_mae0(exe, p, tmp)
        print('== alpha reel + synthetique (wrapper BGRA exact) ==')
        for name in ('real_64x48_alpha.avif', 'syn_alpha_idat.avif',
                     'syn_alpha_iref_auxc.avif'):
            p = os.path.join(CORPUS1, name)
            i = info(p)
            assert i['alpha_item_id'], name
            r = t.run_wrap(wexe, p, tmp)
            assert r['code'] == 1, (name, r)
            w, h = r['out']
            yuv = t.ffmpeg_yuv(p, 'yuv420p')
            exp = bytearray(t.ref_bgra(yuv, w, h))
            alpha = subprocess.run(
                ['ffmpeg', '-v', 'error', '-i', p, '-map', '0:v:1',
                 '-frames:v', '1', '-f', 'rawvideo', '-pix_fmt', 'gray', '-'],
                capture_output=True, check=True).stdout
            assert len(alpha) == w * h and len(set(alpha)) > 1, name
            for k, a in enumerate(alpha):
                exp[k * 4 + 3] = a
            assert r['bgra'] == bytes(exp), name
            print(f'  {name}: BGRA+alpha exact ({w}x{h})')
        print('== corpus reel wrapper : compte mesure ==')
        dec, ref = [], []
        for p in sorted(glob.glob(os.path.join(CORPUS1, 'real_*.avif'))):
            r = t.run_wrap(wexe, p, tmp)
            assert r['code'] in (0, 1, 4), (p, r)
            if r['code'] == 1:
                # aucun faux pixel : YUV tuile exact (alpha deja verifie)
                code, w, h, yuv = t.run_asm(exe, p, tmp)
                assert code == 0 and yuv == t.ffmpeg_native_reduced(p), p
                dec.append(os.path.basename(p))
            else:
                assert (r['detail'] & 255) in (72, 33), (p, r)
                ref.append(os.path.basename(p))
        print(f'  wrapper reel: {len(dec)}/27 decodes exacts, '
              f'{len(ref)} refuses proprement')
        print('  decodes:', ', '.join(dec))
        assert len(dec) == 24, dec  # v51 fusion
        print('== fuzz tuiles/lossless/alpha/SB128 (aucun crash) ==')
        srcs = [os.path.join(CORPUS1, n) for n in
                ('real_1024x768_tiles2x2.avif', 'real_64x48_crf0.avif',
                 'real_64x48_alpha.avif')]
        srcs.append(enc(tmp, 'fuzz_sb128', 256, 192, 30, aom=sb))
        rng = random.Random(51)
        fuzz = os.path.join(tmp, 'fuzz.avif')
        n = 200 if QUICK else 600
        for trial in range(n):
            data = bytearray(open(srcs[trial % len(srcs)], 'rb').read())
            if trial % 3 == 0:
                data = data[:rng.randrange(len(data) + 1)]
            else:
                for _ in range(rng.randrange(1, 9)):
                    if data:
                        data[rng.randrange(len(data))] = rng.randrange(256)
            open(fuzz, 'wb').write(bytes(data))
            code, w, h, yuv = t.run_asm(exe, fuzz, tmp)
            assert code in (0, 1, 2, 3) or code >= 100, (trial, code)
            r = t.run_wrap(wexe, fuzz, tmp)
            assert r['code'] in (0, 1, 2, 3, 4), (trial, r)
        print(f'  fuzz: {n} cas sans crash (tuile + wrapper)')
        print('== assemblage win64 ==')
        stub = os.path.join(tmp, 'stub.asm')
        with open(stub, 'w') as f:
            f.write('bits 64\ndefault rel\nglobal Av1TileDecode\n')
            for inc in ('avif.inc', 'avif2.inc', 'av1_tables.inc', 'avif3.inc'):
                f.write(f'%include "{t.PROJ}/{inc}"\n')
        subprocess.run([t.NASM, '-f', 'win64', stub, '-o',
                        os.path.join(tmp, 'stub.obj')], check=True)
        print('  win64: objet assemble OK')
    print('OK')


if __name__ == '__main__':
    main()
