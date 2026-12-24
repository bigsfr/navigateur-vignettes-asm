#!/usr/bin/env python3
"""Test phase 1 AVIF : harnais asm (avif.inc) contre reference Python.

- corpus/ (gen_corpus.py) : statut, tous les champs de la structure info,
  table des tuiles, MiCol/MiRowStarts, extraction item primaire et alpha
  byte-exacte, valeurs spot du manifest.
- corruptions ciblees (>= 30) : refus propre des deux cotes, aucun crash.
- fuzz deterministe (flips d'octets) : aucun crash, accord succes/echec.
Usage : python3 test_avif.py
"""
import json, os, random, struct, subprocess, sys, tempfile
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ref_avif import parse_avif, AvifError, Parser

HERE = os.path.dirname(os.path.abspath(__file__))
CORPUS = os.path.join(HERE, 'corpus')

# champs compares : nom -> (offset, format struct)
FIELDS = {
    'status': (0, 'i'), 'major_brand': (4, 'I'), 'width': (8, 'i'),
    'height': (12, 'i'), 'depth': (16, 'i'), 'chroma': (20, 'i'),
    'seq_profile': (24, 'i'), 'seq_level': (28, 'i'), 'seq_tier': (32, 'i'),
    'primary_item_id': (36, 'i'), 'item_type': (40, 'I'),
    'extent_count': (44, 'i'), 'item_off': (48, 'q'), 'item_len': (56, 'q'),
    'alpha_item_id': (64, 'i'), 'construction': (68, 'i'),
    'obu_count': (72, 'i'), 'obu_mask': (76, 'i'), 'seq_seen': (80, 'i'),
    'frame_seen': (84, 'i'), 'frame_w': (88, 'i'), 'frame_h': (92, 'i'),
    'render_w': (96, 'i'), 'render_h': (100, 'i'),
    'upscaled_w': (104, 'i'), 'superres_denom': (108, 'i'),
    'tile_cols': (112, 'i'), 'tile_rows': (116, 'i'),
    'tile_cols_log2': (120, 'i'), 'tile_rows_log2': (124, 'i'),
    'ctx_update_tile_id': (128, 'i'), 'tile_size_bytes': (132, 'i'),
    'show_frame': (136, 'i'), 'frame_type': (140, 'i'),
    'allow_sct': (144, 'i'), 'force_int_mv': (148, 'i'),
    'subsx': (152, 'i'), 'subsy': (156, 'i'), 'mono': (160, 'i'),
    'cp': (164, 'i'), 'tc': (168, 'i'), 'mc': (172, 'i'),
    'full_range': (176, 'i'), 'csp': (180, 'i'), 'still': (184, 'i'),
    'reduced': (188, 'i'), 'frame_id_present': (192, 'i'),
    'max_frame_w': (196, 'i'), 'max_frame_h': (200, 'i'),
    'frame_w_bits': (204, 'i'), 'frame_h_bits': (208, 'i'),
    'frame_size_override': (212, 'i'), 'show_existing': (216, 'i'),
    'base_q': (220, 'i'), 'coded_lossless': (224, 'i'),
    'all_lossless': (228, 'i'), 'allow_intrabc': (232, 'i'),
    'disable_cdf': (236, 'i'), 'primary_ref': (240, 'i'),
    'refresh_flags': (244, 'i'), 'order_hint': (248, 'i'),
    'error_resilient': (252, 'i'), 'uniform_tiles': (256, 'i'),
    'use128': (260, 'i'), 'enable_cdef': (264, 'i'),
    'enable_restoration': (268, 'i'), 'enable_superres': (272, 'i'),
    'film_grain_present': (276, 'i'), 'apply_grain': (280, 'i'),
    'seg_enabled': (284, 'i'), 'delta_q_present': (288, 'i'),
    'tx_mode': (292, 'i'), 'reference_select': (296, 'i'),
    'skip_mode_present': (300, 'i'), 'allow_warped': (304, 'i'),
    'reduced_tx_set': (308, 'i'), 'num_planes': (312, 'i'),
    'separate_uv': (316, 'i'), 'order_hint_bits': (320, 'i'),
    'enable_order_hint': (324, 'i'), 'enable_warped_seq': (328, 'i'),
    'seq_force_sct': (332, 'i'), 'seq_force_imv': (336, 'i'),
    'ispe_w': (340, 'i'), 'ispe_h': (344, 'i'),
    'alpha_extents': (348, 'i'), 'has_av1c': (352, 'i'),
    'has_ispe': (356, 'i'), 'colr_type': (360, 'I'),
    'pixi_depth': (364, 'i'), 'tile_start': (368, 'i'),
    'tile_end': (372, 'i'), 'tiles_located': (376, 'i'),
    'header_bytes_frame': (380, 'i'), 'tg_off': (384, 'q'),
    'tg_len': (392, 'q'), 'alpha_off': (400, 'q'), 'alpha_len': (408, 'q'),
    'alpha_ispe_w': (416, 'i'), 'alpha_ispe_h': (420, 'i'),
    'frame_non_intra': (424, 'i'), 'av1c_depth': (428, 'i'),
    'av1c_chroma': (432, 'i'), 'handler': (436, 'I'),
    'item_count': (440, 'i'), 'prop_count': (444, 'i'),
    'tiles_total': (448, 'i'),
}

def build_harness():
    nasm = os.path.expanduser('~/workspace/tools/nasm/nasm')
    subprocess.run([nasm, '-f', 'elf64', 'harness_avif.asm',
                    '-o', 'harness_avif.o'], cwd=HERE, check=True)
    subprocess.run(['ld', 'harness_avif.o', '-o', 'harness_avif'],
                   cwd=HERE, check=True)

def run_harness(data):
    with tempfile.NamedTemporaryFile(suffix='.avif', delete=False) as fh:
        fh.write(data)
        inp = fh.name
    out = inp + '.out'
    try:
        r = subprocess.run([os.path.join(HERE, 'harness_avif'), inp, out],
                           capture_output=True, timeout=10)
        if r.returncode != 0:
            return None, r.returncode
        return open(out, 'rb').read(), 0
    finally:
        for p in (inp, out):
            if os.path.exists(p):
                os.unlink(p)

def asm_fields(dump):
    status, is_avif = struct.unpack_from('<qq', dump, 0)
    info = dump[16:16 + 4096]
    fields = {}
    for name, (off, fmt) in FIELDS.items():
        fields[name] = struct.unpack_from('<' + fmt, info, off)[0]
    tiles = []
    for i in range(min(fields['tiles_located'], 32)):
        off, ln = struct.unpack_from('<qq', info, 1064 + i * 16)
        tiles.append((off, ln))
    mi_col = [struct.unpack_from('<i', info, 1576 + 4 * i)[0]
              for i in range(fields['tile_cols'] + 1)] \
        if 0 < fields['tile_cols'] <= 64 else []
    mi_row = [struct.unpack_from('<i', info, 1836 + 4 * i)[0]
              for i in range(fields['tile_rows'] + 1)] \
        if 0 < fields['tile_rows'] <= 64 else []
    rest = dump[16 + 4096:]
    item = rest[:fields['item_len']] if fields['item_len'] else b''
    alpha = rest[fields['item_len']:fields['item_len'] + fields['alpha_len']] \
        if fields['alpha_len'] else b''
    return status, is_avif, fields, tiles, mi_col, mi_row, item, alpha

def main():
    build_harness()
    manifest = json.load(open(os.path.join(CORPUS, 'manifest.json')))
    failures = []
    n_ok = 0
    for name in sorted(manifest):
        data = open(os.path.join(CORPUS, name), 'rb').read()
        expect = manifest[name]['expect_status']
        dump, rc = run_harness(data)
        if dump is None:
            failures.append(f'{name}: harnais rc={rc} (crash ?)')
            continue
        status, is_avif, fields, tiles, mi_col, mi_row, item, alpha = \
            asm_fields(dump)
        if is_avif != 1:
            failures.append(f'{name}: AvifIsAvif={is_avif}')
        if status != expect:
            failures.append(f'{name}: statut asm {status} != attendu {expect}')
            continue
        try:
            r, ref_item, ref_tiles, ref_mc, ref_mr = parse_avif(data)
            ref_status = 0
        except AvifError as e:
            ref_status = e.code
            r = None
        if ref_status != expect:
            failures.append(f'{name}: statut ref {ref_status} != {expect}')
            continue
        if expect != 0:
            n_ok += 1
            continue
        bad = []
        for fname in FIELDS:
            if fields[fname] != r[fname]:
                bad.append(f"{fname}: asm={fields[fname]} ref={r[fname]}")
        if tiles != ref_tiles:
            bad.append(f'tiles: asm={tiles} ref={ref_tiles}')
        if mi_col != ref_mc:
            bad.append(f'mi_col: asm={mi_col} ref={ref_mc}')
        if mi_row != ref_mr:
            bad.append(f'mi_row: asm={mi_row} ref={ref_mr}')
        if item != ref_item:
            bad.append(f'item: {len(item)} o vs ref {len(ref_item)} o, '
                       f'identique={item == ref_item}')
        ref_alpha = data[r['alpha_off']:r['alpha_off'] + r['alpha_len']] \
            if r['alpha_len'] else b''
        if alpha != ref_alpha:
            bad.append('alpha: extraction differente')
        for k, v in manifest[name]['spot'].items():
            if fields[k] != v:
                bad.append(f'spot {k}: asm={fields[k]} attendu={v}')
        if bad:
            failures.append(f'{name}: ' + '; '.join(bad))
        else:
            n_ok += 1
    print(f'corpus : {n_ok}/{len(manifest)} conformes')

    # ---- corruptions ciblees
    base = open(os.path.join(CORPUS, 'real_64x48_420.avif'), 'rb').read()
    tiles_base = open(os.path.join(CORPUS, 'real_1024x768_tiles2x2.avif'),
                      'rb').read()
    r, item, _, _, _ = parse_avif(base)
    item_off, item_len = r['item_off'], r['item_len']

    def mut(data, off, bs):
        d = bytearray(data)
        d[off:off + len(bs)] = bs
        return bytes(d)

    corruptions = []
    for ln in (0, 4, 8, 15, 16, 24, 40, 100, 200, len(base) // 2,
               len(base) - 1):
        corruptions.append((f'tronque {ln}', base[:ln]))
    corruptions += [
        ('brand heic', base[:32].replace(b'avif', b'heic') + base[32:]),
        ('ftyp absent', mut(base, 4, b'free')),
        ('taille ftyp mensongere', mut(base, 0, struct.pack('>I', 99999))),
        ('taille ftyp trop petite', mut(base, 0, struct.pack('>I', 12))),
        ('meta taille enorme', None),  # rempli ci-dessous
        ('meta absent', mut(base, base.index(b'meta'), b'free')),
        ('pitm item inconnu', None),
        ('iloc offset hors fichier', None),
        ('iloc longueur enorme', None),
        ('iloc version 9', None),
        ('av1C version 2', None),
        ('ispe tronque', None),
        ('obu forbidden bit', mut(base, item_off, bytes([base[item_off] | 0x80]))),
        ('obu reserved bit', mut(base, item_off, bytes([base[item_off] | 1]))),
        ('obu type reserve 0', mut(base, item_off, bytes([base[item_off] & 0x87]))),
        ('leb128 continuation infinie', None),
        ('obu taille enorme', None),
        ('seq trailing bit inverse', None),
        ('frame obu tronque', base[:item_off + item_len - 5]),
        ('mdat taille mensongere', None),
        ('largesize mensonger', None),
    ]
    # mutations dependantes des offsets reels
    def find_box(data, typ):
        i = data.index(typ)
        return i - 4
    meta_at = find_box(base, b'meta')
    pitm_at = find_box(base, b'pitm')
    iloc_at = find_box(base, b'iloc')
    av1c_at = find_box(base, b'av1C')
    ispe_at = find_box(base, b'ispe')
    mdat_at = find_box(base, b'mdat')
    p = Parser(base); p.parse()
    # iloc ffmpeg : localiser extent_offset/length du primaire
    iloc_ps = iloc_at + 8
    ver = base[iloc_ps]
    off_sz, len_sz = base[iloc_ps + 4] >> 4, base[iloc_ps + 4] & 15
    base_sz, idx_sz = base[iloc_ps + 5] >> 4, base[iloc_ps + 5] & 15
    pos = iloc_ps + 6 + (2 if ver < 2 else 4)
    pos += 2 if ver < 2 else 4          # item_ID
    if ver in (1, 2):
        pos += 2                        # construction
    pos += 2 + base_sz + 2              # dref, base, extent_count
    if ver in (1, 2) and idx_sz:
        pos += idx_sz
    ext_off_at, ext_len_at = pos, pos + off_sz
    filled = {
        'meta taille enorme': mut(base, meta_at, struct.pack('>I', 0xFFFFFFF0)),
        'pitm item inconnu': mut(base, pitm_at + 12, struct.pack('>H', 99)),
        'iloc offset hors fichier': mut(
            base, ext_off_at, (0xFFFFFFF0).to_bytes(off_sz, 'big')),
        'iloc longueur enorme': mut(
            base, ext_len_at, (0xFFFFFFF0).to_bytes(len_sz, 'big')),
        'iloc version 9': mut(base, iloc_ps, bytes([9])),
        'av1C version 2': mut(base, av1c_at + 8, bytes([0x82])),
        'ispe tronque': mut(base, ispe_at, struct.pack('>I', 12)),
        'leb128 continuation infinie': mut(
            base, item_off + 1, b'\xFF' * 10),
        'obu taille enorme': mut(base, item_off + 1, b'\xFF\xFF\xFF\x7F'),
        'mdat taille mensongere': mut(
            base, mdat_at, struct.pack('>I', len(base) + 1000)),
        'largesize mensonger': mut(
            base, mdat_at, struct.pack('>I', 1) + b'mdat' +
            struct.pack('>Q', 0xFFFFFFFFFFFFFFF0)),
    }
    # seq trailing : dernier octet du payload seq, inverser un zero de fin
    seq_len = None
    hdr = base[item_off]
    pp = item_off + 1
    size, shift = 0, 0
    while True:
        b = base[pp]; pp += 1
        size |= (b & 0x7F) << shift; shift += 7
        if not (b & 0x80):
            break
    seq_end = pp + size
    filled['seq trailing bit inverse'] = mut(
        base, seq_end - 1, bytes([base[seq_end - 1] | 1]))
    corruptions = [(n, filled.get(n, d)) for n, d in corruptions]
    # corruptions tuiles : tile_size mensonger dans le tile group
    rt, _, _, _, _ = parse_avif(tiles_base)
    tg_at = rt['item_off'] + rt['tg_off']
    corruptions.append(('tile_size enorme',
                        mut(tiles_base, tg_at + 1, b'\xFF\xFF\xFF')))
    corruptions.append(('tile group tronque', tiles_base[:-10]))
    # boites enfants mensongeres / compteurs
    iinf_at = find_box(base, b'iinf')
    corruptions.append(('iinf taille mensongere',
                        mut(base, iinf_at, struct.pack('>I', 9999))))
    ipma_at = find_box(base, b'ipma')
    corruptions.append(('ipma entry_count enorme',
                        mut(base, ipma_at + 12, struct.pack('>I', 0xFFFFFF))))
    n_corr_ok = 0
    code_agree = 0
    for name, data in corruptions:
        if data is None:
            failures.append(f'corruption {name}: non construite')
            continue
        dump, rc = run_harness(data)
        if dump is None:
            failures.append(f'corruption {name}: crash rc={rc}')
            continue
        status = struct.unpack_from('<q', dump, 0)[0]
        try:
            parse_avif(data)
            ref_status = 0
        except AvifError as e:
            ref_status = e.code
        if status == 0 or ref_status == 0:
            failures.append(f'corruption {name}: acceptee '
                            f'(asm={status} ref={ref_status})')
            continue
        n_corr_ok += 1
        if status == ref_status:
            code_agree += 1
        else:
            print(f'  note corruption {name}: codes asm={status} '
                  f'ref={ref_status} (refus des deux cotes)')
    print(f'corruptions : {n_corr_ok}/{len(corruptions)} refusees proprement '
          f'({code_agree} codes identiques)')

    # ---- fuzz deterministe : flips, aucun crash, accord succes/echec
    rng = random.Random(20261223)
    n_fuzz = 300
    fuzz_bad = 0
    fuzz_ok_both = 0
    for i in range(n_fuzz):
        src = bytearray(rng.choice([base, tiles_base]))
        for _ in range(rng.randint(1, 4)):
            src[rng.randrange(len(src))] ^= 1 << rng.randrange(8)
        data = bytes(src)
        dump, rc = run_harness(data)
        if dump is None:
            failures.append(f'fuzz {i}: crash rc={rc}')
            fuzz_bad += 1
            continue
        status = struct.unpack_from('<q', dump, 0)[0]
        try:
            parse_avif(data)
            ref_status = 0
        except AvifError as e:
            ref_status = e.code
        if (status == 0) != (ref_status == 0):
            failures.append(f'fuzz {i}: desaccord asm={status} '
                            f'ref={ref_status}')
            fuzz_bad += 1
        elif status == 0:
            fuzz_ok_both += 1
    print(f'fuzz : {n_fuzz} cas, {fuzz_ok_both} acceptes des deux cotes, '
          f'{fuzz_bad} problemes')

    if failures:
        print('\nECHECS :')
        for f in failures:
            print(' -', f)
        return 1
    print('\nTOUT PASSE')
    return 0

if __name__ == '__main__':
    sys.exit(main())
