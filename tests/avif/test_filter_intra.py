#!/usr/bin/env python3
"""Preuve v49 filter-intra AV1 (integre principal, fusion edge).

Corpus contraint encodeur libaom : enable-filter-intra=1,
enable-intra-edge-filter=0, enable-cdef=0, enable-restoration=0,
loopfilter-control=0 (pas de deblock), palette/intrabc off.
Deux tiers : complet (smooth/angle-delta/CfL actifs) et force
(smooth/paeth off, pour exercer use_filter_intra). Chaque fichier :
MAE=0 contre ffmpeg/libdav1d, et trace type6 du harnais = blocs
use_filter_intra=1 reellement decodes (mode + taille de bloc),
pour prouver que la syntaxe est exercee, pas seulement acceptee.

Controles : edge-filter=1 combine (FI+edge) decode MAE=0 ;
CDEF et deblock actifs => decode exact v50 (fusion). Regression : corpus_phase2 MAE=0,
corpus reel exact-ou-refus. Fuzz 300 mutations sur un fichier
filter-intra, sans crash.

ffmpeg/libaom/Pillow cote test uniquement.
Lancer : python3 tests/avif/test_filter_intra.py [--quick]
"""
import glob, math, os, random, shutil, struct, subprocess, sys, tempfile
from collections import Counter

HERE = os.path.dirname(os.path.abspath(__file__))
PROJ = os.path.join(HERE, '..', '..')
NASM = os.environ.get('NASM') or shutil.which('nasm') or \
    os.path.expanduser('~/workspace/tools/nasm/nasm')
QUICK = '--quick' in sys.argv
sys.path.insert(0, HERE)
from ref_avif import parse_avif  # noqa: E402

FI_FULL = ('enable-cdef=0:enable-restoration=0:enable-filter-intra=1:'
           'enable-intra-edge-filter=0:loopfilter-control=0')
FI_FORCED = FI_FULL + ':enable-smooth-intra=0:enable-paeth-intra=0'


def pattern(name, w, h, amp=0):
    from PIL import Image
    im = Image.new('RGB', (w, h)); px = im.load()
    rng = random.Random(sum(name.encode()) * 131 + w)
    blobs = [(rng.uniform(0, w), rng.uniform(0, h), rng.uniform(8, 40),
              rng.uniform(-90, 90)) for _ in range(14)]
    for y in range(h):
        for x in range(w):
            if name == 'diag':
                v = (x + y) * 255 // max(w + h - 2, 1)
                r, g, b = v, 255 - v, (x * 255 // max(w - 1, 1))
            elif name == 'hramp':
                v = x * 255 // max(w - 1, 1); r, g, b = v, v, 255 - v
            elif name == 'vramp':
                v = y * 255 // max(h - 1, 1); r, g, b = v, 255 - v, v
            elif name == 'blobs':
                v = 128 + sum(a * math.exp(-((x - cx) ** 2 + (y - cy) ** 2)
                                           / (2 * s * s))
                              for cx, cy, s, a in blobs)
                r = max(0, min(255, int(v)))
                g = max(0, min(255, int(255 - v * 0.7)))
                b = max(0, min(255, int(v * 0.6 + 40)))
            elif name == 'sinus':
                r = int(128 + 110 * math.sin((x + 2 * y) / 9.0))
                g = int(128 + 110 * math.sin((2 * x - y) / 13.0))
                b = int(128 + 110 * math.cos((x - y) / 7.0))
            elif name == 'rects':
                v = 40 + ((x // 16) * 37 + (y // 16) * 91) % 180
                r, g, b = v, (v * 2) % 256, 255 - v
            elif name == 'walk':
                n = ((x * 1103515245 + y * 12345) >> 8) % 25 - 12
                r = max(0, min(255, x * 255 // max(w - 1, 1) + n))
                g = max(0, min(255, y * 255 // max(h - 1, 1) - n))
                b = (x * 5 + y * 9 + n) % 256
            else:
                raise ValueError(name)
            px[x, y] = (r, g, b)
    if amp:  # bruit deterministe : evite la detection screen-content
        nrng = random.Random(7)     # (allow_sct=1 refuse) et fait
        for y in range(h):          # concourir filter-intra vs DC
            for x in range(w):
                n = nrng.randint(-amp, amp)
                px[x, y] = tuple(max(0, min(255, c + n))
                                  for c in px[x, y])
    return im


def encode(tmp, name, pat, w, h, crf, opts, pix='yuv420p', cpu=2, amp=0):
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
    """Reference dav1d au pix_fmt natif, reduite en octets comme le
    harnais historique ((v+arrondi)>>shift, identite 8 bits)."""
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


def build_harness(tmp):
    obj = os.path.join(tmp, 'harness_avif3.o')
    exe = os.path.join(tmp, 'harness_avif3')
    subprocess.run([NASM, '-f', 'elf64', 'harness_avif3.asm', '-o', obj],
                   cwd=HERE, check=True)
    subprocess.run(['ld', obj, '-o', exe], check=True)
    return exe


def run_asm(exe, path, tmp):
    out = os.path.join(tmp, 'out.bin')
    r = subprocess.run([exe, path, out], capture_output=True, timeout=30)
    assert r.returncode == 0, (path, r.returncode, r.stderr[:200])
    d = open(out, 'rb').read()
    code, w, h, tl = struct.unpack('<IIII', d[:16])
    trace = [struct.unpack('<8i', d[16 + len(d) - 16 - tl * 32 + i * 32:
                                     16 + len(d) - 16 - tl * 32 + (i + 1) * 32])
             for i in range(tl)] if tl else []
    rest = len(d) - 16 - tl * 32
    yuv = d[16:16 + rest] if code == 0 else b''
    return code, w, h, yuv, trace


def check_mae0(exe, path, tmp, pix='yuv420p'):
    ref = ffmpeg_yuv(path, pix)
    code, w, h, yuv, trace = run_asm(exe, path, tmp)
    assert code == 0, (path, code)
    assert len(yuv) == len(ref), (path, len(yuv), len(ref))
    mae = sum(abs(a - b) for a, b in zip(yuv, ref)) / len(ref)
    fi = [t for t in trace if t[0] == 6]
    modes = Counter(t[4] for t in fi)
    sizes = Counter(t[3] for t in fi)
    print(f'{os.path.basename(path)}: MAE={mae} ({w}x{h}) '
          f'filter-intra blocs={len(fi)} modes={dict(sorted(modes.items()))} '
          f'misizes={dict(sorted(sizes.items()))}')
    assert mae == 0, path
    return fi


def main():
    assert shutil.which('ffmpeg'), 'ffmpeg requis cote test'
    with tempfile.TemporaryDirectory() as tmp:
        exe = build_harness(tmp)
        # nom, motif, w, h, crf, opts, pix, cpu, bruit
        cases = [
            ('fi_sinus_128', 'sinus', 128, 96, 15, FI_FORCED,
             'yuv420p', 2, 10),
            ('fi_vramp_128', 'vramp', 128, 96, 15, FI_FORCED,
             'yuv420p', 2, 10),
            ('fi_walk_128', 'walk', 128, 96, 15, FI_FORCED,
             'yuv420p', 2, 10),
            ('fi_rects_128', 'rects', 128, 96, 15, FI_FORCED,
             'yuv420p', 2, 4),
            ('fi_blobs_128', 'blobs', 128, 96, 15, FI_FORCED,
             'yuv420p', 2, 10),
            ('fi_sinus_full', 'sinus', 128, 96, 15, FI_FULL,
             'yuv420p', 2, 10),
            ('fi_walk_full', 'walk', 128, 96, 20, FI_FULL,
             'yuv420p', 2, 4),
            ('fi_blobs_full', 'blobs', 128, 96, 15, FI_FULL,
             'yuv420p', 2, 10),
            ('fi_gray', 'sinus', 64, 48, 15, FI_FORCED, 'gray', 2, 10),
            ('fi_odd', 'walk', 63, 65, 20, FI_FORCED, 'yuv420p', 2, 10),
            ('fi_small', 'diag', 16, 16, 15, FI_FORCED, 'yuv420p', 2, 10),
            ('fi_crf5', 'walk', 64, 64, 5, FI_FORCED, 'yuv420p', 2, 10),
            ('fi_walk_crf35', 'walk', 128, 96, 35, FI_FORCED,
             'yuv420p', 2, 4),
        ]
        if not QUICK:
            cases += [
                ('fi_sinus_256', 'sinus', 256, 192, 20, FI_FORCED,
                 'yuv420p', 4, 10),
                ('fi_rects_200_full', 'rects', 200, 150, 20, FI_FULL,
                 'yuv420p', 4, 6),
                ('fi_hramp_128', 'hramp', 128, 96, 15, FI_FORCED,
                 'yuv420p', 2, 10),
            ]
        print('== corpus filter-intra contraint (sans CDEF/deblock/edge) ==')
        all_fi = []
        fi_path = None
        for name, pat, w, h, crf, opts, pix, cpu, amp in cases:
            p = encode(tmp, name, pat, w, h, crf, opts, pix, cpu, amp)
            fi = check_mae0(exe, p, tmp, 'gray' if pix == 'gray'
                            else 'yuv420p')
            all_fi += fi
            if fi and fi_path is None:
                fi_path = p
        modes = Counter(t[4] for t in all_fi)
        sizes = Counter(t[3] for t in all_fi)
        print(f'TOTAL filter-intra: {len(all_fi)} blocs, '
              f'modes={dict(sorted(modes.items()))}, '
              f'misizes={dict(sorted(sizes.items()))}')
        assert len(all_fi) >= 100, 'syntaxe filter-intra non exercee'
        assert set(modes) == {0, 1, 2, 3, 4}, f'modes FI: {modes}'
        assert len(sizes) >= 6, f'tailles FI: {sizes}'

        stored = sorted(glob.glob(os.path.join(
            HERE, 'corpus_filter_intra', '*.avif')))
        if stored:
            print('== corpus_filter_intra stocke ==')
            for p in stored:
                fi = check_mae0(exe, p, tmp, 'gray' if 'gray' in
                                os.path.basename(p) else 'yuv420p')
                assert fi, f'{p}: aucun bloc filter-intra'
        print('== wrapper DecodeAvifNative sur fichier filter-intra ==')
        from test_avif3 import build_wrapper_harness, ref_bgra, run_wrap
        wexe = build_wrapper_harness(tmp)
        p = os.path.join(HERE, 'corpus_filter_intra', 'fi_sinus_128.avif')
        r = run_wrap(wexe, p, tmp)
        assert r['code'] == 1 and r['src'] == (128, 96), r
        assert r['bgra'] == ref_bgra(ffmpeg_yuv(p), 128, 96), 'BGRA FI'
        print(f"  fi_sinus_128: wrapper code=1 BGRA exact detail={r['detail']}")
        print('== combine FI+edge (decode exact) + CDEF/deblock v50 ==')
        p = encode(tmp, 'fi_edge_combined', 'sinus', 128, 96, 15,
                   FI_FULL.replace('enable-intra-edge-filter=0',
                                   'enable-intra-edge-filter=1'), amp=10)
        check_mae0(exe, p, tmp)
        # v50 : CDEF actif decode exact (preuve complete test_avif_cdef.py)
        p = encode(tmp, 'fi_cdef', 'sinus', 128, 96, 15,
                   FI_FULL.replace('enable-cdef=0', 'enable-cdef=1'),
                   amp=10)
        check_mae0(exe, p, tmp)
        print('fi_cdef: MAE=0 (CDEF accepte v50)')
        # v50 fusion : deblock actif decode exact aussi
        p = encode(tmp, 'fi_deblock', 'sinus', 128, 96, 15,
                   FI_FULL.replace('loopfilter-control=0',
                                   'loopfilter-control=1'), amp=10)
        check_mae0(exe, p, tmp)
        print('fi_deblock: MAE=0 (deblock accepte v50)')
        neg = []
        for name, opts in neg:
            p = encode(tmp, name, 'sinus', 128, 96, 15, opts, amp=10)
            code, w, h, yuv, trace = run_asm(exe, p, tmp)
            print(f'{name}: code={code} (refus attendu)')
            assert code == 1, (name, code)

        print('== regression corpus_phase2 + reel ==')
        for p in sorted(glob.glob(os.path.join(
                HERE, 'corpus_phase2', '*.avif'))):
            check_mae0(exe, p, tmp)
        dec = ref = 0
        for p in sorted(glob.glob(os.path.join(HERE, 'corpus',
                                               'real_*.avif'))):
            code, w, h, yuv, trace = run_asm(exe, p, tmp)
            if code != 0:
                ref += 1
                continue
            r = ffmpeg_native_reduced(p)  # v51 natif
            assert yuv == r, (p, 'faux pixel corpus reel')
            dec += 1
        print(f'corpus reel: {dec} decodes exacts, {ref} refuses propres')

        print('== fuzz sur fichier filter-intra ==')
        assert fi_path, 'aucun fichier filter-intra pour le fuzz'
        src = open(fi_path, 'rb').read()
        rng = random.Random(49)
        fuzz = os.path.join(tmp, 'fuzz.avif')
        n = 100 if QUICK else 300
        for trial in range(n):
            data = bytearray(src)
            if trial % 3 == 0:
                data = data[:rng.randrange(len(data) + 1)]
            else:
                for _ in range(rng.randrange(1, 9)):
                    if data:
                        data[rng.randrange(len(data))] = rng.randrange(256)
            open(fuzz, 'wb').write(bytes(data))
            code, w, h, yuv, trace = run_asm(exe, fuzz, tmp)
            assert code in (0, 1, 2, 3) or code >= 100, (trial, code)
        print(f'fuzz: {n} cas sans crash')
    print('OK')


if __name__ == '__main__':
    main()
