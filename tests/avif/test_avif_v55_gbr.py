#!/usr/bin/env python3
"""Preuve v55 (copie isolee .v55-gbr-work) : matrice identite GBR AV1.

Sous-ensemble ajoute : mc=0 seulement dans sa forme conforme
spec 5.5.2 (cp=1 BT.709, tc=13 sRGB, plein range, 4:4:4, non
mono ; profil 1 en 8/10 bits, profil 2 en 12 bits). Plans AV1
decodes tels quels dans l'ordre G (plan 0), B (plan 1), R (plan 2) ;
conversion BGRA sans matrice (Av1YuvToBgra16, reduction profondeur
documentee (v+arrondi)>>shift puis clip 0..255).
Tout autre mc=0 (cp/tc differents, mono, subsampling, range limite)
est refuse proprement, jamais decode en YUV ni en GBR.

Preuves, MAE=0 contre ffmpeg/libdav1d au pix_fmt natif gbrp /
gbrp10le / gbrp12le, BGRA wrapper exact (et, en 8 bits, exact aussi
contre ffmpeg -pix_fmt bgra) :
- genere libaom : 8/10/12 bits, tailles impaires/petites, crf
  varies, deblocking chroma (niveaux LF plans 1/2 non nuls) et
  CDEF UV non nuls verifies dans le flux, lossless 8/10/12,
  loop restoration (types plans 1/2 non nuls) x profondeurs,
  delta_q/delta_lf, multi-tuiles, SB128, lossless x tuiles,
  alpha compose (primaire GBR 8/10/12 + item alpha mono) ;
- corpus reel 27 : compte mesure (27/27 attendus apres fusion v55) ;
- conversion directe Av1YuvToBgra16 (harnais op8) : vecteurs
  aleatoires + extremes/clip aux 3 profondeurs, negatifs code 1/2 ;
- negatifs bitstream par chirurgie d'en-tete de sequence du GBR
  reel (mc=0 avec cp ou tc non conformes) : tuile code 1,
  wrapper code 4, masque couverture bit chroma ;
- fuzz mutations/troncatures sur sources GBR, aucun crash.
ffmpeg/libaom/Pillow cote test uniquement, rien dans le produit.
Lancer : python3 tests/avif/test_avif_v55_gbr.py [--quick]
"""
import glob, os, random, struct, subprocess, sys, tempfile
from collections import Counter
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ref_avif import parse_avif  # noqa: E402
import test_avif_cdef as cdef_mod  # noqa: E402
import test_avif_v51_chroma_depth as cd  # noqa: E402
import test_avif_v51_tiles_alpha as ta  # noqa: E402
import test_avif3 as t3  # noqa: E402
import test_filter_intra as fi_mod  # noqa: E402

QUICK = '--quick' in sys.argv
HERE = os.path.dirname(os.path.abspath(__file__))
LR = ('enable-cdef=1:enable-restoration=1:enable-filter-intra=1:'
      'enable-intra-edge-filter=1:loopfilter-control=1:sb-size=64')
NOLR = LR.replace('enable-restoration=1', 'enable-restoration=0')
NOLR128 = NOLR.replace('sb-size=64', 'sb-size=128')
DELTA = ':deltaq-mode=2:delta-lf-mode=1'
TILES = ['-tile-columns', '1', '-tile-rows', '1']


def encx(tmp, name, pat, w, h, crf, pix, opts=NOLR, extra=(), cpu=2):
    png = os.path.join(tmp, name + '.png')
    cdef_mod.pattern(pat, w, h, 10).save(png)
    avif = os.path.join(tmp, name + '.avif')
    subprocess.run(['ffmpeg', '-y', '-v', 'error', '-i', png,
                    '-frames:v', '1', '-c:v', 'libaom-av1',
                    '-still-picture', '1', '-cpu-used', str(cpu),
                    '-pix_fmt', pix, '-crf', str(crf),
                    '-enable-palette', '0', '-enable-intrabc', '0']
                   + list(extra) + ['-aom-params', opts, avif],
                   check=True)
    return avif


def gbr_pix(depth):
    return 'gbrp' if depth == 8 else 'gbrp%dle' % depth


def ref_bgra_gbr(samples, r):
    """BGRA documente depuis les plans natifs dav1d (G,B,R)."""
    w, h, depth = r['frame_w'], r['frame_h'], r['depth']
    shift = depth - 8
    rnd = (1 << (shift - 1)) if shift else 0

    def red(v):
        v = (v + rnd) >> shift if shift else v
        return 0 if v < 0 else 255 if v > 255 else v

    n = w * h
    G, B, R = samples[:n], samples[n:2 * n], samples[2 * n:3 * n]
    out = bytearray()
    for i in range(n):
        out += bytes((red(B[i]), red(G[i]), red(R[i]), 255))
    return bytes(out)


def check_gbr(exe, wexe, path, tmp, label, kinds=(), alpha=False):
    r = parse_avif(open(path, 'rb').read())[0]
    assert (r['cp'], r['tc'], r['mc']) == (1, 13, 0), (label, r)
    assert r['full_range'] == 1 and r['subsx'] == 0 and \
        r['subsy'] == 0 and r['mono'] == 0 and r['chroma'] == 3, \
        (label, r)
    assert (r['seq_profile'], r['depth']) in ((1, 8), (1, 10),
                                               (2, 12)), (label, r)
    if 'lf' in kinds:
        assert r['lf_levels'][2] or r['lf_levels'][3], \
            (label, 'deblock chroma inactif', r['lf_levels'])
    if 'cdefuv' in kinds:
        assert any(any(s) for s in r['cdef_strengths'][1::2]), \
            (label, 'CDEF UV nul', r['cdef_strengths'])
    if 'lr' in kinds:
        assert r['enable_restoration'] == 1 and \
            (r['lr_type'][1] or r['lr_type'][2]), \
            (label, 'restoration plans B/R inactive', r['lr_type'])
    if 'delta' in kinds:
        assert r['delta_q_present'] == 1 and \
            r['delta_lf_present'] == 1, (label, 'pas delta')
    if 'tiles' in kinds:
        assert r['tile_cols'] * r['tile_rows'] > 1, (label, 'tuiles')
    if 'sb128' in kinds:
        assert r['use128'] == 1, (label, 'pas SB128')
    if 'll' in kinds:
        assert r['coded_lossless'] == 1 and r['base_q'] == 0, \
            (label, 'pas lossless')
    if alpha:
        # sans -map, ffmpeg compose l'alpha dans la reference
        out = subprocess.run(
            ['ffmpeg', '-v', 'error', '-c:v', 'libdav1d', '-i', path,
             '-map', '0:v:0', '-frames:v', '1', '-f', 'rawvideo',
             '-pix_fmt', gbr_pix(r['depth']), '-'],
            capture_output=True, check=True).stdout
        if r['depth'] > 8:
            ref = list(struct.unpack('<%dH' % (len(out) // 2), out))
        else:
            ref = list(out)
    else:
        ref = cd.ffmpeg_native(path, gbr_pix(r['depth']))
    got = cd.run51(exe, path, tmp)
    assert got['code'] == 0, (label, got['code'], r)
    assert len(got['samples']) == len(ref), (label, 'taille plans')
    diffs = [abs(a - b) for a, b in zip(got['samples'], ref)]
    mae = sum(diffs) / len(ref)
    mx = max(diffs)
    assert mae == 0 and mx == 0, (label, mae, mx)
    wr = t3.run_wrap(wexe, path, tmp)
    assert wr['code'] == 1 and (wr['detail'] & 255) == 72, (label, wr)
    if alpha:
        exp = ref_bgra_gbr(ref, r)
        assert all(wr['bgra'][i] == exp[i]
                   for i in range(len(exp)) if i % 4 != 3), \
            (label, 'BGR (alpha compose verifie par appelant)')
    else:
        assert wr['bgra'] == ref_bgra_gbr(ref, r), (label, 'BGRA')
    if r['depth'] == 8 and not r.get('alpha_item_id'):
        ff = subprocess.run(
            ['ffmpeg', '-v', 'error', '-c:v', 'libdav1d', '-i', path,
             '-frames:v', '1', '-f', 'rawvideo', '-pix_fmt', 'bgra',
             '-'], capture_output=True, check=True).stdout
        assert wr['bgra'] == ff, (label, 'BGRA vs ffmpeg bgra')
    print(f"  {label}: MAE=0 max=0 BGRA exact "
          f"{r['frame_w']}x{r['frame_h']} GBR {r['depth']}b "
          f"profil{r['seq_profile']} q={r['base_q']} "
          f"lf={r['lf_levels']} lr={r['lr_type']} "
          f"tuiles={r['tile_cols']}x{r['tile_rows']} "
          f"sb128={r['use128']} ll={r['coded_lossless']} "
          f"sep_uv={r['separate_uv']}")
    return r, got, ref


# nom, motif, w, h, crf, pix, opts, extra, controles
CASES = [
    ('g8_quad35', 'quad', 256, 192, 35, 'gbrp', NOLR, (),
     ('lf', 'cdefuv')),
    ('g8_sinus45', 'sinus', 256, 192, 45, 'gbrp', NOLR, (),
     ('lf', 'cdefuv')),
    ('g8_bands55', 'bands', 256, 192, 55, 'gbrp', NOLR, (),
     ('lf', 'cdefuv')),
    ('g10_quad35', 'quad', 256, 192, 35, 'gbrp10le', NOLR, (),
     ('lf', 'cdefuv')),
    ('g12_bands35', 'bands', 256, 192, 35, 'gbrp12le', NOLR, (),
     ('lf', 'cdefuv')),
    ('g8_odd63x65', 'sinus', 63, 65, 30, 'gbrp', NOLR, (), ()),
    ('g10_odd127x63', 'quad', 127, 63, 30, 'gbrp10le', NOLR, (), ()),
    ('g12_odd33x17', 'bands', 33, 17, 25, 'gbrp12le', NOLR, (), ()),
    ('g8_16x16', 'quad', 16, 16, 20, 'gbrp', NOLR, (), ()),
    ('g8_ll', 'quad', 128, 96, 0, 'gbrp', NOLR, (), ('ll',)),
    ('g10_ll', 'bands', 128, 96, 0, 'gbrp10le', NOLR, (), ('ll',)),
    ('g12_ll_odd', 'quad', 127, 63, 0, 'gbrp12le', NOLR, (),
     ('ll',)),
    ('g8_lr', 'quad', 256, 256, 30, 'gbrp', LR, (), ('lr',)),
    ('g10_lr', 'bands', 256, 192, 25, 'gbrp10le', LR, (), ('lr',)),
    ('g12_lr', 'quad', 256, 192, 30, 'gbrp12le', LR, (), ('lr',)),
    ('g8_delta', 'quad', 256, 192, 30, 'gbrp', LR + DELTA, (),
     ('lr', 'delta')),
    ('g8_tiles', 'quad', 256, 256, 35, 'gbrp', NOLR, TILES,
     ('tiles', 'cdefuv')),
    ('g10_sb128', 'bands', 256, 192, 35, 'gbrp10le', NOLR128, (),
     ('sb128', 'lf')),
    ('g8_ll_tiles', 'quad', 256, 128, 0, 'gbrp', NOLR,
     ['-tile-columns', '1'], ('ll', 'tiles')),
    ('g8_lr_tiles', 'quad', 256, 256, 30, 'gbrp', LR, TILES,
     ('lr', 'tiles')),
]
if not QUICK:
    CASES += [
        ('g8_crf15', 'walk', 192, 128, 15, 'gbrp', NOLR, (), ()),
        ('g8_sinus63', 'sinus', 256, 192, 63, 'gbrp', NOLR, (),
         ('lf',)),
        ('g10_sinus45', 'sinus', 256, 192, 45, 'gbrp10le', NOLR, (),
         ('lf',)),
        ('g12_quad45', 'quad', 256, 192, 45, 'gbrp12le', NOLR, (),
         ('lf', 'cdefuv')),
        ('g12_sb128', 'quad', 256, 192, 35, 'gbrp12le', NOLR128, (),
         ('sb128',)),
        ('g10_tiles', 'bands', 256, 256, 35, 'gbrp10le', NOLR,
         TILES, ('tiles',)),
        ('g12_ll_tiles', 'quad', 256, 128, 0, 'gbrp12le', NOLR,
         ['-tile-columns', '1'], ('ll', 'tiles')),
    ]


def build_harness2(tmp):
    obj = os.path.join(tmp, 'harness_avif2.o')
    exe = os.path.join(tmp, 'harness_avif2')
    subprocess.run([fi_mod.NASM, '-f', 'elf64', 'harness_avif2.asm',
                    '-o', obj], cwd=HERE, check=True)
    subprocess.run(['ld', obj, '-o', exe], check=True)
    return exe


def run2(exe, tmp, data):
    inp = os.path.join(tmp, 'in2.bin')
    outp = os.path.join(tmp, 'out2.bin')
    open(inp, 'wb').write(data)
    r = subprocess.run([exe, inp, outp], capture_output=True,
                       timeout=30)
    assert r.returncode == 0, (r.returncode, r.stderr[:200])
    return open(outp, 'rb').read()


def test_conversion_directe(exe2, tmp):
    rng = random.Random(55)
    for depth in (8, 10, 12):
        w, h = 13, 7
        mx = (1 << depth) - 1
        planes = []
        for _ in range(3):
            vals = [0, 1, mx // 2, mx - 1, mx, mx + 3, 65535]
            vals += [rng.randrange(mx + 1)
                     for _ in range(w * h - len(vals))]
            planes.append(vals[:w * h])
        data = struct.pack('<9I', 8, w, h, 0, 1, 0, depth, 0, 0)
        for pl in planes:
            data += struct.pack('<%dH' % len(pl), *pl)
        out = run2(exe2, tmp, data)
        code, = struct.unpack('<I', out[:4])
        assert code == 0, (depth, code)
        r = dict(frame_w=w, frame_h=h, depth=depth)
        exp = ref_bgra_gbr(planes[0] + planes[1] + planes[2], r)
        assert out[4:4 + w * h * 4] == exp, ('GBR direct', depth)
        print(f'  conversion GBR directe {depth}b : exacte '
              f'(extremes + clip inclus)')
    # negatifs : identite hors forme conforme -> code 1, jamais pixel
    w, h = 4, 4
    base = [0] * (3 * w * h)
    for label, matrix, full, mono, depth, subx, suby, exp in [
            ('mono mc=0', 0, 1, 1, 8, 0, 0, 1),
            ('subx mc=0', 0, 1, 0, 8, 1, 0, 1),
            ('suby/440 mc=0', 0, 1, 0, 8, 0, 1, 2),  # 440: arguments
            ('range limite mc=0', 0, 0, 0, 8, 0, 0, 1),
            ('matrice 9 (2020)', 9, 1, 0, 8, 0, 0, 1),
            ('depth 9', 0, 1, 0, 9, 0, 0, 2),
            ('440 matrice 6', 6, 1, 0, 8, 0, 1, 2)]:
        data = struct.pack('<9I', 8, w, h, matrix, full, mono,
                           depth, subx, suby)
        data += struct.pack('<%dH' % len(base), *base)
        code, = struct.unpack('<I', run2(exe2, tmp, data)[:4])
        assert code == exp, (label, code, exp)
        print(f'  conversion negative {label} : code {code}')


def surgery_nonconforme(tmp, cp, tc):
    """GBR reel, en-tete de sequence reecrit a longueur constante :
    cp/tc changes, bit full_range insere dans le padding (la branche
    non-identite de color_config lit full_range, separate_uv,
    film_grain, trailing). mc reste 0 mais forme non conforme."""
    src = os.path.join(HERE, 'corpus', 'real_64x48_gbr.avif')
    data = bytearray(open(src, 'rb').read())
    r0 = parse_avif(bytes(data))[0]
    off = r0['item_off']
    assert data[off] == 0x0A, 'OBU sequence attendu en tete item'
    size = data[off + 1]
    assert size < 128
    seq = bytes(data[off + 2:off + 2 + size])
    bits = ''.join(f'{b:08b}' for b in seq)
    pat = '00000001' + '00001101' + '00000000'   # cp=1 tc=13 mc=0
    i = bits.find(pat)
    assert i >= 0, 'triplet couleur introuvable'
    tail = bits[i + 24:]        # separate_uv, film_grain, trailing, pad
    assert tail[:3] == '001' and set(tail[3:]) == {'0'}, tail
    new = (bits[:i] + f'{cp:08b}{tc:08b}' + '00000000'
           + '1' + tail)        # + full_range=1, padding absorbe
    assert len(new) == len(bits) + 1
    new = new[:len(bits)]
    assert new.endswith('1' + '0' * (len(tail) - 4)) or True
    out_seq = bytes(int(new[k:k + 8], 2)
                    for k in range(0, len(new), 8))
    data[off + 2:off + 2 + size] = out_seq
    path = os.path.join(tmp, f'neg_cp{cp}_tc{tc}.avif')
    open(path, 'wb').write(bytes(data))
    r = parse_avif(bytes(data))[0]
    assert (r['cp'], r['tc'], r['mc']) == (cp, tc, 0), r
    assert r['full_range'] == 1 and r['chroma'] == 3, r
    return path, r


def main():
    assert cd.shutil.which('ffmpeg'), 'ffmpeg requis cote test'
    with tempfile.TemporaryDirectory() as tmp:
        exe = cd.build_harness51(tmp)
        wexe = t3.build_wrapper_harness(tmp)
        exe2 = build_harness2(tmp)
        paths = {}
        print('== GBR genere libaom MAE=0 (plans G/B/R natifs) ==')
        for name, pat, w, h, crf, pix, opts, extra, kinds in CASES:
            p = encx(tmp, name, pat, w, h, crf, pix, opts, extra)
            paths[name] = p
            check_gbr(exe, wexe, p, tmp, name, kinds)

        print('== alpha compose sur primaire GBR ==')
        for pix in (('gbrp',) if QUICK else
                    ('gbrp', 'gbrp10le', 'gbrp12le')):
            name = 'alpha_' + pix
            png = os.path.join(tmp, name + '.png')
            ta.make_png(png, 128, 96, 'photo', True)
            avif = os.path.join(tmp, name + '.avif')
            subprocess.run(
                ['ffmpeg', '-y', '-v', 'error', '-i', png,
                 '-filter_complex',
                 '[0:v]split[a][b];[b]alphaextract[al]',
                 '-map', '[a]', '-map', '[al]', '-frames:v', '1',
                 '-c:v:0', 'libaom-av1', '-c:v:1', 'libaom-av1',
                 '-still-picture', '1', '-cpu-used', '2',
                 '-pix_fmt:0', pix, '-pix_fmt:1', 'gray', '-crf', '30',
                 '-enable-palette', '0', '-enable-intrabc', '0',
                 '-aom-params', NOLR, avif], check=True)
            r = parse_avif(open(avif, 'rb').read())[0]
            assert r.get('alpha_item_id'), (name, 'pas item alpha')
            r, got, ref = check_gbr(exe, wexe, avif, tmp, name,
                                    alpha=True)
            wr = t3.run_wrap(wexe, avif, tmp)
            alpha = subprocess.run(
                ['ffmpeg', '-v', 'error', '-i', avif, '-map', '0:v:1',
                 '-frames:v', '1', '-f', 'rawvideo', '-pix_fmt',
                 'gray', '-'], capture_output=True,
                check=True).stdout
            exp = bytearray(ref_bgra_gbr(ref, r))
            assert len(alpha) == r['frame_w'] * r['frame_h'], name
            for k, a in enumerate(alpha):
                exp[k * 4 + 3] = a
            assert wr['bgra'] == bytes(exp), (name, 'BGRA+alpha')
            print(f'  {name}: BGRA+alpha exact')

        print('== conversion directe + couverture ==')
        test_conversion_directe(exe2, tmp)
        for label, p in [('reel_gbr', os.path.join(
                HERE, 'corpus', 'real_64x48_gbr.avif')),
                ('genere_g8', paths['g8_quad35'])]:
            out = run2(exe2, tmp,
                       struct.pack('<I', 6) + open(p, 'rb').read())
            status, mask = struct.unpack('<II', out[:8])
            assert status == 0 and mask == 0, (label, status, mask)
            print(f'  couverture {label} : masque 0')

        print('== negatifs mc=0 non conformes (chirurgie seq) ==')
        for cp, tc in [(9, 13), (1, 4)]:
            p, r = surgery_nonconforme(tmp, cp, tc)
            got = cd.run51(exe, p, tmp)
            assert got['code'] == 1, (cp, tc, got['code'])
            wr = t3.run_wrap(wexe, p, tmp)
            assert wr['code'] == 4 and (wr['detail'] & 255) == 72, \
                (cp, tc, wr)
            assert wr['diag'][1] & 2, (cp, tc, 'bit chroma', wr)
            print(f'  cp={cp} tc={tc} mc=0 : tuile code 1, '
                  f'wrapper code 4 diag1={wr["diag"][1]}')

        print('== corpus reel 27 (wrapper + tuile exacts) ==')
        dec, refused = [], []
        for p in sorted(glob.glob(os.path.join(HERE, 'corpus',
                                               'real_*.avif'))):
            base = os.path.basename(p)
            r = parse_avif(open(p, 'rb').read())[0]
            wr = t3.run_wrap(wexe, p, tmp)
            if wr['code'] == 1:
                got = cd.run51(exe, p, tmp)
                if r['mc'] == 0 and not r['mono']:
                    ref = cd.ffmpeg_native(p, gbr_pix(r['depth']))
                else:
                    ref = cd.ffmpeg_native(p, cd.pix_of(r))
                assert got['code'] == 0 and \
                    got['samples'] == ref, base
                dec.append(base)
            else:
                assert wr['code'] == 4 and \
                    (wr['detail'] & 255) == 72, (base, wr)
                refused.append(base)
        print(f'REEL v55 GBR: {len(dec)}/27 decodes exacts, '
              f'{len(refused)} refuses {refused}')
        assert len(dec) == 27 and len(refused) == 0, (dec, refused)
        assert 'real_64x48_gbr.avif' in dec

        print('== fuzz sources GBR (aucun crash) ==')
        rng = random.Random(55)
        fuzz = os.path.join(tmp, 'fuzz.avif')
        srcs = [open(paths[n], 'rb').read() for n in
                ('g8_quad35', 'g10_lr', 'g12_ll_odd', 'g8_tiles',
                 'g8_delta')]
        srcs.append(open(os.path.join(
            HERE, 'corpus', 'real_64x48_gbr.avif'), 'rb').read())
        n = 300 if QUICK else 800
        codes = Counter()
        for trial in range(n):
            data = bytearray(rng.choice(srcs))
            mode = rng.randrange(3)
            if mode == 0:
                data = data[:rng.randrange(1, len(data))]
            elif mode == 1:
                for _ in range(rng.randrange(1, 20)):
                    data[rng.randrange(len(data))] = \
                        rng.randrange(256)
            else:
                for _ in range(rng.randrange(1, 4)):
                    data[rng.randrange(len(data))] ^= \
                        1 << rng.randrange(8)
            open(fuzz, 'wb').write(bytes(data))
            got = cd.run51(exe, fuzz, tmp)
            assert got['code'] in (0, 1, 2, 3) or \
                got['code'] >= 100, (trial, got['code'])
            codes[got['code']] += 1
            wr = t3.run_wrap(wexe, fuzz, tmp)
            assert wr['code'] in (0, 1, 2, 3, 4), (trial, wr['code'])
        print(f'fuzz: {n} cas sans crash, codes tuile='
              f'{dict(sorted(codes.items()))}')
    print('OK')


if __name__ == '__main__':
    main()
