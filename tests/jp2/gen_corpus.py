#!/usr/bin/env python3
"""Corpus JP2/J2K v46 : generation PIL/OpenJPEG + oracle PNG + manifest.csv.

Usage : python3 gen_corpus.py [--samples-only]
Reproductible (graines fixes). Regenerer ecrase corpus/ et samples/.
Options PIL (Jpeg2KImagePlugin._save, PIL 10.2) : offset, tile_offset,
tile_size, quality_mode ('rates'|'dB'), quality_layers, num_resolutions,
codeblock_size, precinct_size, irreversible, progression, cinema_mode,
mct, signed, comment, plt, no_jp2. PAS de sop/eph : PIL ne les expose pas
(un kwarg sop=True est silencieusement ignore) ; le manifest releve donc
sop/eph reels dans le codestream (attendu 0 partout). Idem pas de choix
explicite des styles de codeblock (bypass/reset/termall/vsc/er...) ni des
marqueurs PPM/PPT/TLM/PLM, ni de quantification QCD manuelle, ni de
sous-echantillonnage de composantes : hors de portee PIL, a couvrir par
fuzz/mutation ou fichiers reels si le decodeur les vise.
"""
import csv, hashlib, io, json, math, os, random, struct, sys
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
CORPUS = os.path.join(HERE, 'corpus')
SAMPLES = os.path.join(HERE, 'samples')
JEROME = [os.path.expanduser('~/workspace/user/files/sample.jp2'),
          os.path.expanduser('~/workspace/user/files/sample1.jp2')]

# ---------------------------------------------------------------- parseur
PROG = {0: 'LRCP', 1: 'RLCP', 2: 'RPCL', 3: 'PCRL', 4: 'CPRL'}
MARKERS = {0x4F: 'SOC', 0x51: 'SIZ', 0x52: 'COD', 0x53: 'COC', 0x5C: 'QCD',
           0x5D: 'QCC', 0x5E: 'RGN', 0x5F: 'POC', 0x60: 'PPM', 0x61: 'PPT',
           0x63: 'CRG', 0x64: 'COM', 0x90: 'SOT', 0x91: 'SOP', 0x92: 'EPH',
           0x93: 'SOD', 0xD9: 'EOC', 0x55: 'TLM', 0x57: 'PLM', 0x58: 'PLT',
           0x30: 'CAP', 0x31: 'CPF'}

def codestream(data):
    """Retourne (offset, conteneur) du codestream JPEG2000."""
    if data[:4] == b'\xff\x4f\xff\x51':
        return 0, 'j2k'
    i = data.find(b'jp2c\xff\x4f\xff\x51')
    if i >= 0:
        return i + 4, 'jp2'
    return -1, 'inconnu'

def parse_jp2(data):
    """Releve factuel en-tete principal : SIZ/COD/QCD + comptages marqueurs.
    Les octets MQ sont stuffes apres FF (<0x90), donc FF90/91/92 trouves
    dans tout le fichier sont de vrais SOT/SOP/EPH."""
    out = {'container': '?', 'width': '', 'height': '', 'components': '',
           'bitdepth': '', 'tiles': '', 'progression_actual': '',
           'layers_actual': '', 'mct_actual': '', 'resolutions_actual': '',
           'codeblock_actual': '', 'codeblock_style': '',
           'transform_actual': '', 'precincts_actual': '',
           'qcd_style': '', 'qcd_guard': '', 'sop': 0, 'eph': 0,
           'sot_count': 0, 'markers': ''}
    off, cont = codestream(data)
    out['container'] = cont
    if off < 0:
        return out
    cs = data[off:]
    out['sop'] = cs.count(b'\xff\x91')
    out['eph'] = cs.count(b'\xff\x92')
    out['sot_count'] = cs.count(b'\xff\x90')
    seen, pos = [], 0
    while pos + 4 <= len(cs):
        if cs[pos] != 0xFF:
            break
        m = cs[pos + 1]
        name = MARKERS.get(m, '%02X' % m)
        if name not in seen:
            seen.append(name)
        if m in (0x4F, 0xD9, 0x93):        # SOC/EOC/SOD : sans longueur
            pos += 2
            if m == 0x93:
                break
            continue
        ln = struct.unpack_from('>H', cs, pos + 2)[0]
        seg = cs[pos + 4:pos + 2 + ln]
        if m == 0x51 and len(seg) >= 34:   # SIZ
            (rsiz, xs, ys, xo, yo, xt, yt, xto, yto, ncomp) = \
                struct.unpack_from('>HIIIIIIIIH', seg)
            out['width'], out['height'] = xs - xo, ys - yo
            out['components'] = ncomp
            out['bitdepth'] = ','.join(str((seg[36 + 3 * i] & 0x7F) + 1)
                                       for i in range(ncomp))
            nx = (xs - xto + xt - 1) // xt if xt else 1
            ny = (ys - yto + yt - 1) // yt if yt else 1
            out['tiles'] = '%dx%d=%d' % (nx, ny, nx * ny)
            out['offset_actual'] = '%d,%d' % (xo, yo)
            out['tile_size_actual'] = '%dx%d' % (xt, yt)
            out['tile_offset_actual'] = '%d,%d' % (xto, yto)
            out['subsampling'] = ','.join(
                '%dx%d' % (seg[37 + 3 * i], seg[38 + 3 * i])
                for i in range(ncomp))
        elif m == 0x52 and len(seg) >= 9:  # COD
            scod = seg[0]
            out['progression_actual'] = PROG.get(seg[1], str(seg[1]))
            out['layers_actual'] = struct.unpack_from('>H', seg, 2)[0]
            out['mct_actual'] = seg[4]
            out['resolutions_actual'] = seg[5] + 1
            out['codeblock_actual'] = '%dx%d' % (1 << (seg[6] + 2),
                                                 1 << (seg[7] + 2))
            out['codeblock_style'] = seg[8]
            out['transform_actual'] = '5/3' if seg[9] else '9/7'  # 1=reversible
            if scod & 1:
                out['precincts_actual'] = ';'.join(
                    '%dx%d' % (1 << (b & 15), 1 << (b >> 4))
                    for b in seg[10:10 + seg[5] + 1])
            else:
                out['precincts_actual'] = 'max'
            out['scod'] = scod
        elif m == 0x5C and seg:            # QCD
            out['qcd_style'] = seg[0] & 31
            out['qcd_guard'] = seg[0] >> 5
        pos += 2 + ln
    out['markers'] = ' '.join(seen)
    return out

# ---------------------------------------------------------------- images
def make_image(mode, w, h, seed=46, pattern='photo'):
    """Image deterministe : degrade + formes + damier + bruit borne."""
    rnd = random.Random(seed * 1000003 + w * 131 + h)
    if mode == 'I;16':
        im = Image.new('I', (w, h))
        px = im.load()
        for y in range(h):
            for x in range(w):
                px[x, y] = (x * 65535 // max(w - 1, 1) +
                            y * 32768 // max(h - 1, 1)) % 65536
        return im.convert('I;16')
    im = Image.new('RGB', (w, h))
    px = im.load()
    for y in range(h):
        for x in range(w):
            r = int(127 + 110 * math.sin(x * 0.021 + seed) *
                    math.cos(y * 0.017))
            g = (x * 255 // max(w - 1, 1) + y * 64 // max(h - 1, 1)) % 256
            b = int(127 + 120 * math.sin((x + y) * 0.013 + 2.0))
            if pattern == 'noise':
                r = (r + rnd.randint(-70, 70)) % 256
                g = (g + rnd.randint(-70, 70)) % 256
                b = (b + rnd.randint(-70, 70)) % 256
            elif pattern == 'flat':
                r, g, b = (x // 16 * 37) % 256, (y // 16 * 53) % 256, 128
            px[x, y] = (r, g, b)
    d = ImageDraw.Draw(im)
    if w >= 24 and h >= 24:
        d.ellipse([w // 8, h // 8, w // 2, h // 2], fill=(240, 30, 30))
        d.rectangle([w // 2, h // 3, w - w // 8, h - h // 8],
                    outline=(20, 240, 120), width=max(1, w // 64))
        for i in range(0, min(w, 128), 8):       # damier fin (HF)
            for j in range(0, min(h, 128), 8):
                if (i // 8 + j // 8) % 2:
                    d.rectangle([i, j, i + 7, j + 7], fill=(0, 0, 0))
    if mode == 'RGB':
        return im
    if mode == 'L':
        return im.convert('L')
    if mode == 'RGBA':
        a = Image.new('L', (w, h))
        ap = a.load()
        for y in range(h):
            for x in range(w):
                ap[x, y] = (x * 255 // max(w - 1, 1) +
                            (64 if (x // 16 + y // 16) % 2 else 0)) % 256
        im.putalpha(a)
        return im
    if mode == 'LA':
        return Image.merge('LA', (im.convert('L'),
                                  make_image('RGBA', w, h, seed).split()[3]))
    raise ValueError(mode)

# ---------------------------------------------------------------- cas
# (nom, mode, w, h, pattern, kwargs PIL, expect)
# expect : exact (lossless), tol (lossy), maybe (rc 1 exact/tol ou rc 4)
def cases():
    C = []
    def add(name, mode, w, h, expect, pattern='photo', **kw):
        C.append((name, mode, w, h, pattern, kw, expect))
    # tailles lossless RGB (impaires, petites, grandes, bandes)
    for (w, h) in [(1, 1), (2, 2), (3, 5), (7, 7), (16, 16), (17, 13),
                   (63, 47), (64, 64), (127, 63), (128, 96), (255, 171),
                   (320, 200), (640, 480), (1024, 768), (800, 8), (8, 800),
                   (1, 64), (64, 1), (31, 257)]:
        add('ll_rgb_%dx%d' % (w, h), 'RGB', w, h, 'exact')
    add('ll_rgb_noise_128x96', 'RGB', 128, 96, 'exact', pattern='noise')
    add('ll_rgb_flat_128x96', 'RGB', 128, 96, 'exact', pattern='flat')
    # gris / alpha lossless + lossy
    for (w, h) in [(1, 1), (17, 13), (128, 96), (333, 257)]:
        add('ll_gray_%dx%d' % (w, h), 'L', w, h, 'exact')
    add('lossy_gray_128x96_r10', 'L', 128, 96, 'tol',
        irreversible=True, quality_layers=[10])
    for (w, h) in [(17, 13), (128, 96), (255, 171)]:
        add('ll_rgba_%dx%d' % (w, h), 'RGBA', w, h, 'exact')
    add('lossy_rgba_128x96_r10', 'RGBA', 128, 96, 'tol',
        irreversible=True, quality_layers=[10])
    add('ll_la_64x48', 'LA', 64, 48, 'maybe')
    add('ll_gray16_64x48', 'I;16', 64, 48, 'maybe')
    # lossy 9/7 : taux et PSNR cibles
    for r in (5, 10, 20, 40, 80):
        add('lossy_rgb_256x192_r%d' % r, 'RGB', 256, 192, 'tol',
            irreversible=True, quality_layers=[r])
    for db in (25, 35, 45):
        add('lossy_rgb_256x192_db%d' % db, 'RGB', 256, 192, 'tol',
            irreversible=True, quality_mode='dB', quality_layers=[db])
    add('lossy_rgb_noise_128x96_r10', 'RGB', 128, 96, 'tol',
        pattern='noise', irreversible=True, quality_layers=[10])
    # progressions x lossless/lossy (couches >= 3 pour LRCP/RLCP utiles)
    for prog in ('LRCP', 'RLCP', 'RPCL', 'PCRL', 'CPRL'):
        add('prog_%s_ll' % prog.lower(), 'RGB', 128, 96, 'exact',
            progression=prog, quality_layers=[40, 20, 1])
        add('prog_%s_lossy' % prog.lower(), 'RGB', 128, 96, 'tol',
            progression=prog, irreversible=True,
            quality_layers=[40, 20, 10])
    # couches 1/3/6
    for n, layers in [(1, [10]), (3, [40, 20, 10]),
                      (6, [80, 60, 40, 30, 20, 10])]:
        add('layers%d_lossy' % n, 'RGB', 192, 144, 'tol',
            irreversible=True, quality_layers=layers)
        # 5/3 + taux : exact seulement si derniere couche = 1 (sans perte
        # complete) ; [10] seul tronque (verifie : non exact)
        ll_layers = {1: [1], 3: [40, 20, 1],
                     6: [80, 60, 40, 30, 20, 1]}[n]
        add('layers%d_ll' % n, 'RGB', 192, 144, 'exact',
            quality_layers=ll_layers)
    # tuiles multiples / offsets
    add('tiles_32_ll', 'RGB', 128, 96, 'exact', tile_size=(32, 32))
    add('tiles_64x48_lossy', 'RGB', 255, 171, 'tol', tile_size=(64, 48),
        irreversible=True, quality_layers=[15])
    add('tiles_16_gray_ll', 'L', 64, 64, 'exact', tile_size=(16, 16))
    add('tiles_big_ll', 'RGB', 63, 47, 'exact', tile_size=(256, 256))
    # tile_offset <= offset exige par PIL ; offset seul refuse par PIL
    add('tiles_offset_ll', 'RGB', 128, 96, 'exact', tile_size=(32, 32),
        tile_offset=(5, 7), offset=(5, 7))
    # grille tuiles desalignee : OpenJPEG/PIL non exact vs source (546 o
    # differents mesures) mais oracle = decode PIL, exact attendu vs oracle
    add('tiles_offset_unaligned_ll', 'RGB', 128, 96, 'exact',
        tile_size=(32, 32), tile_offset=(3, 2), offset=(5, 7))
    add('offset_tiles_ll', 'RGB', 127, 63, 'exact', offset=(11, 3),
        tile_size=(64, 64))
    add('tiles_prog_rpcl_lossy', 'RGB', 256, 192, 'tol',
        tile_size=(64, 64), progression='RPCL', irreversible=True,
        quality_layers=[30, 15])
    # resolutions
    for nr in (1, 2, 3, 6):
        add('res%d_ll' % nr, 'RGB', 256, 192, 'exact', num_resolutions=nr)
    add('res6_lossy', 'RGB', 256, 192, 'tol', num_resolutions=6,
        irreversible=True, quality_layers=[20])
    # codeblocks
    for cb in [(16, 16), (32, 32), (64, 64), (64, 16), (16, 64)]:
        add('cb_%dx%d_ll' % cb, 'RGB', 128, 96, 'exact', codeblock_size=cb)
    add('cb_16x16_lossy', 'RGB', 128, 96, 'tol', codeblock_size=(16, 16),
        irreversible=True, quality_layers=[12])
    # precincts
    for pr in [(16, 16), (32, 32), (64, 64), (128, 32)]:
        add('prec_%dx%d_ll' % pr, 'RGB', 256, 192, 'exact',
            precinct_size=pr, num_resolutions=4)
    add('prec_32_lossy_prog_pcrl', 'RGB', 256, 192, 'tol',
        precinct_size=(32, 32), num_resolutions=4, progression='PCRL',
        irreversible=True, quality_layers=[25, 12])
    # MCT on/off (RGB et RGBA, ll et lossy)
    for mct in (0, 1):
        add('mct%d_ll' % mct, 'RGB', 128, 96, 'exact', mct=mct)
        add('mct%d_lossy' % mct, 'RGB', 128, 96, 'tol', mct=mct,
            irreversible=True, quality_layers=[15])
        add('mct%d_rgba_ll' % mct, 'RGBA', 96, 72, 'exact', mct=mct)
    # codestream brut .j2k (no_jp2)
    add('raw_ll', 'RGB', 128, 96, 'exact', no_jp2=True)
    add('raw_lossy', 'RGB', 128, 96, 'tol', no_jp2=True,
        irreversible=True, quality_layers=[15])
    add('raw_gray_ll', 'L', 63, 47, 'exact', no_jp2=True)
    add('raw_tiles_prog_cprl', 'RGB', 192, 144, 'exact', no_jp2=True,
        tile_size=(64, 48), progression='CPRL', quality_layers=[30, 10, 1])
    # divers PIL
    add('plt_ll', 'RGB', 128, 96, 'exact', plt=True)
    add('comment_ll', 'RGB', 64, 48, 'exact', comment=b'corpus jp2 v46')
    add('plt_lossy_layers3', 'RGB', 192, 144, 'tol', plt=True,
        irreversible=True, quality_layers=[40, 20, 10])
    return C

FIELDS = ['file', 'oracle', 'mode', 'width', 'height', 'expect',
          'irreversible', 'quality_mode', 'quality_layers', 'progression',
          'num_resolutions', 'tile_size', 'tile_offset', 'offset',
          'codeblock_size', 'precinct_size', 'mct', 'plt', 'comment',
          'no_jp2', 'bytes', 'sha256', 'container', 'components',
          'bitdepth', 'tiles', 'progression_actual', 'layers_actual',
          'mct_actual', 'resolutions_actual', 'codeblock_actual',
          'codeblock_style', 'transform_actual', 'precincts_actual',
          'qcd_style', 'qcd_guard', 'sop', 'eph', 'sot_count', 'markers',
          'offset_actual', 'tile_size_actual', 'tile_offset_actual',
          'subsampling', 'scod']

def gen_corpus():
    os.makedirs(CORPUS, exist_ok=True)
    rows = []
    for (name, mode, w, h, pattern, kw, expect) in cases():
        ext = '.j2k' if kw.get('no_jp2') else '.jp2'
        fname = name + ext
        im = make_image(mode, w, h, pattern=pattern)
        path = os.path.join(CORPUS, fname)
        im.save(path, **kw)
        data = open(path, 'rb').read()
        # oracle : redecodage PIL du fichier produit (pas l'image source,
        # pour que lossy compare au vrai rendu OpenJPEG)
        dec = Image.open(path)
        dec.load()
        oracle = name + '.oracle.png'
        if dec.mode == 'I;16':
            dec.save(os.path.join(CORPUS, oracle))
        else:
            dec.convert('RGBA').save(os.path.join(CORPUS, oracle))
        if expect == 'exact' and mode != 'I;16' and \
                kw.get('tile_offset', kw.get('offset')) == kw.get('offset'):
            # controle lossless : oracle == source convertie
            src = im.convert('RGBA') if mode != 'LA' else \
                im.convert('RGBA')
            assert dec.convert('RGBA').tobytes() == src.tobytes(), \
                'lossless non exact: ' + name
        row = {k: '' for k in FIELDS}
        row.update(file=fname, oracle=oracle, mode=mode, width=w, height=h,
                   expect=expect, bytes=len(data),
                   sha256=hashlib.sha256(data).hexdigest())
        for k, v in kw.items():
            row[k] = ('x'.join(map(str, v)) if isinstance(v, tuple)
                      else ','.join(map(str, v)) if isinstance(v, list)
                      else v.decode() if isinstance(v, bytes) else v)
        row.update({k: v for k, v in parse_jp2(data).items()
                    if k in FIELDS})
        rows.append(row)
        print('%-34s %5dx%-5d %-5s %7d o  %s' %
              (fname, w, h, mode, len(data), expect))
    with open(os.path.join(CORPUS, 'manifest.csv'), 'w', newline='') as fh:
        wr = csv.DictWriter(fh, fieldnames=FIELDS)
        wr.writeheader()
        wr.writerows(rows)
    print('corpus: %d fichiers, manifest.csv' % len(rows))
    return rows

def gen_samples():
    os.makedirs(SAMPLES, exist_ok=True)
    stats = {}
    for path in JEROME:
        base = os.path.splitext(os.path.basename(path))[0]
        data = open(path, 'rb').read()
        im = Image.open(path)
        im.load()
        rgba = im.convert('RGBA')
        red = rgba.copy()
        red.thumbnail((320, 320), Image.LANCZOS)
        red.save(os.path.join(SAMPLES, base + '.ref320.png'))
        if im.size[0] * im.size[1] <= 200000:   # sample : oracle pleine
            rgba.save(os.path.join(SAMPLES, base + '.oracle.png'))
        px = list(rgba.resize((min(256, im.size[0]),
                               max(1, 256 * im.size[1] // im.size[0])),
                              Image.BOX).getdata())
        means = [round(sum(p[c] for p in px) / len(px), 2) for c in range(4)]
        st = {'source': path, 'bytes': len(data),
              'sha256': hashlib.sha256(data).hexdigest(),
              'width': im.size[0], 'height': im.size[1], 'mode': im.mode,
              'extrema': [list(e) for e in im.getextrema()],
              'mean_rgba_echantillon': means,
              'comment': im.info.get('comment', b'').decode('latin1'),
              'ref320': base + '.ref320.png',
              'ref320_size': list(red.size)}
        st.update(parse_jp2(data))
        stats[base] = st
        print(base, st['width'], 'x', st['height'], st['mode'],
              st['container'], st['transform_actual'],
              st['progression_actual'], 'couches', st['layers_actual'],
              'tuiles', st['tiles'], 'mct', st['mct_actual'])
    with open(os.path.join(SAMPLES, 'samples.json'), 'w') as fh:
        json.dump(stats, fh, indent=1, ensure_ascii=False)
    print('samples: samples.json + ref320 (+ oracle sample)')

if __name__ == '__main__':
    if '--samples-only' not in sys.argv:
        gen_corpus()
    gen_samples()
