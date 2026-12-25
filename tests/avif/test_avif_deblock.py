#!/usr/bin/env python3
"""Preuve v50 deblocking AV1 (integre, fusion deblock+CDEF).

Corpus contraint libaom : enable-cdef=0, enable-restoration=0,
loopfilter-control=1 (deblock actif), filter-intra/edge actifs.
Chaque fichier : flags verifies par ref_avif.py (niveaux, sharpness,
delta_enabled, ref/mode deltas), MAE=0 contre ffmpeg/libdav1d, trace
type12 (bords filtres, renumerote v50 fusion : 10/11 = CDEF ;
plan/passe/filterSize/lvl/limit/blimit/thresh
recalcules en Python depuis la spec 7.14.4/5 et compares).

L'encodeur n'emet ni sharpness != 0, ni delta_enabled=0, ni
delta_update=1, ni niveaux forts a bas crf : chirurgie d'en-tete
documentee (remplacement d'un champ de bits du frame header, tuile
inchangee, tailles OBU/mdat/iloc corrigees, reparse par ref_avif et
reference dav1d sur le fichier modifie) pour :
  - niveaux forces (dont 63, asymetriques, chroma 0) x sharpness 0..7,
  - delta_enabled 1->0 (suppression du bit update),
  - delta_update=1 avec ref/mode deltas non defaut (dont -64 su(7)),
  - delta_lf_present=1 (negatif : refus code 1 attendu).
Differentiels a tuile identique : niveaux faibles vs forts, ref delta
+20 vs -20 => pixels de reference differents, MAE=0 des deux cotes.

CDEF actif (deblock actif aussi) decode exact v50 fusion ;
negatifs : restoration active => refus ; delta_lf_present => refus.
Corpus reel 27 : decode exact ou refus propre, compte mesure.
Fuzz mutations/troncatures sans crash.

Lancer : python3 tests/avif/test_avif_deblock.py [--quick]
         python3 tests/avif/test_avif_deblock.py --write-corpus
ffmpeg/libaom/Pillow cote test uniquement.
"""
import glob, os, random, shutil, struct, subprocess, sys, tempfile
from collections import Counter

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from ref_avif import parse_avif  # noqa: E402
import test_filter_intra as fi_mod  # noqa: E402

QUICK = '--quick' in sys.argv
LF_ON = ('enable-cdef=0:enable-restoration=0:enable-filter-intra=1:'
         'enable-intra-edge-filter=1:loopfilter-control=1')
LF_OFF = LF_ON.replace('loopfilter-control=1', 'loopfilter-control=0')
STORED = os.path.join(HERE, 'corpus_deblock')

# nom, motif, w, h, crf, opts, pix, cpu, bruit
CASES = [
    ('db_sinus35', 'sinus', 128, 96, 35, LF_ON, 'yuv420p', 2, 10),
    ('db_sinus15', 'sinus', 128, 96, 15, LF_ON, 'yuv420p', 2, 10),
    ('db_walk45', 'walk', 128, 96, 45, LF_ON, 'yuv420p', 2, 10),
    ('db_walk25_sharp7enc', 'walk', 128, 96, 25,
     LF_ON + ':sharpness=7', 'yuv420p', 2, 10),
    ('db_blobs25', 'blobs', 128, 96, 25, LF_ON, 'yuv420p', 2, 10),
    ('db_gray35', 'sinus', 128, 96, 35, LF_ON, 'gray', 2, 10),
    ('db_odd_63x65', 'sinus', 63, 65, 35, LF_ON, 'yuv420p', 2, 10),
    ('db_odd_65x63', 'sinus', 65, 63, 35, LF_ON, 'yuv420p', 4, 10),
    ('db_odd_127x63', 'sinus', 127, 63, 35, LF_ON, 'yuv420p', 2, 10),
    ('db_rects45', 'rects', 128, 96, 45, LF_ON, 'yuv420p', 2, 10),
    ('db_noedge', 'sinus', 128, 96, 35,
     LF_ON.replace('enable-intra-edge-filter=1',
                   'enable-intra-edge-filter=0'), 'yuv420p', 2, 10),
    ('db_nofi', 'sinus', 128, 96, 35,
     LF_ON.replace('enable-filter-intra=1',
                   'enable-filter-intra=0'), 'yuv420p', 2, 10),
]
if not QUICK:
    CASES += [
        ('db_sinus512', 'sinus', 512, 384, 35, LF_ON, 'yuv420p', 4, 10),
        ('db_blobs256', 'blobs', 256, 192, 35, LF_ON, 'yuv420p', 4, 10),
        ('db_sinus256_45', 'sinus', 256, 192, 45, LF_ON, 'yuv420p', 4, 10),
        ('db_walk200', 'walk', 200, 150, 40, LF_ON, 'yuv420p', 4, 6),
    ]
STORE_NAMES = {'db_sinus35', 'db_walk45', 'db_gray35', 'db_odd_63x65',
               'db_walk25_sharp7enc'}


def expected_strength(base, sharp, delta_en, ref_delta):
    """Spec 7.14.4/5, ref intra, ni segmentation ni delta_lf."""
    lvl = max(0, min(63, base))
    if delta_en:
        lvl = max(0, min(63, lvl + (ref_delta << (lvl >> 5))))
    shift = 2 if sharp > 4 else (1 if sharp > 0 else 0)
    if sharp > 0:
        limit = max(1, min(9 - sharp, lvl >> shift))
    else:
        limit = max(1, lvl >> shift)
    return lvl, limit, 2 * (lvl + 2) + limit, lvl >> 4


def check_trace_lf(trace, r, path):
    """Trace type12 vs force recalculee ; retourne les bords."""
    edges = [t for t in trace if t[0] == 12]
    for t in edges:
        plane = t[1] & 255
        ps = (t[1] >> 8) & 255
        fs = (t[1] >> 16) & 255
        lvl = (t[1] >> 24) & 255
        base = r['lf_levels'][ps if plane == 0 else plane + 1]
        exp = expected_strength(base, r['lf_sharpness'],
                                r['lf_delta_enabled'],
                                r['lf_ref_deltas'][0])
        got = (lvl, t[7] & 255, (t[7] >> 8) & 255, (t[7] >> 16) & 255)
        assert got == exp, (path, t, exp)
        assert fs in (4, 8, 16), (path, t)
        if plane > 0:
            assert fs in (4, 8), (path, t)
        assert lvl > 0, (path, t)
    return edges


def check_file(exe, path, tmp, pix='yuv420p', expect_lf=True,
               expect_edges=True):
    r = parse_avif(open(path, 'rb').read())[0]
    assert r['enable_cdef'] == 0 and r['enable_restoration'] == 0, path
    assert r['allow_sct'] == 0 and r['allow_intrabc'] == 0, path
    assert r['use128'] == 0 and r['tile_cols'] == 1 and \
        r['tile_rows'] == 1, path
    assert r['delta_lf_present'] == 0, path
    ref = fi_mod.ffmpeg_yuv(path, pix)
    code, w, h, yuv, trace = fi_mod.run_asm(exe, path, tmp)
    assert code == 0, (path, code, r['lf_levels'])
    assert len(yuv) == len(ref), (path, len(yuv), len(ref))
    mae = sum(abs(a - b) for a, b in zip(yuv, ref)) / len(ref)
    edges = check_trace_lf(trace, r, path)
    print(f"{os.path.basename(path)}: MAE={mae} ({w}x{h}) "
          f"lf={r['lf_levels']} sharp={r['lf_sharpness']} "
          f"delta_en={r['lf_delta_enabled']} upd={r['lf_delta_update']} "
          f"refd0={r['lf_ref_deltas'][0]} bords={len(edges)}")
    assert mae == 0, path
    if expect_lf:
        assert any(r['lf_levels'][:2]), (path, 'deblock inactif')
    if expect_edges:
        assert edges, (path, 'aucun bord filtre')
    return r, edges, ref


# ---- chirurgie d'en-tete frame (bits), tuile inchangee ----

def _boxes(data, start, end):
    pos = start
    while pos + 8 <= end:
        size, typ = struct.unpack_from('>I4s', data, pos)
        assert size >= 8 and pos + size <= end, (pos, typ, size)
        yield pos, typ, size
        pos += size


def _iloc_extent_length_field(data, primary_id):
    """(offset, taille) du champ extent_length du 1er extent primaire."""
    for pos, typ, size in _boxes(data, 0, len(data)):
        if typ != b'meta':
            continue
        for cpos, ctyp, csize in _boxes(data, pos + 12, pos + size):
            if ctyp != b'iloc':
                continue
            ps, pe = cpos + 8, cpos + csize
            ver = data[ps]
            b0, b1 = data[ps + 4], data[ps + 5]
            off_sz, len_sz = b0 >> 4, b0 & 15
            base_sz, idx_sz = b1 >> 4, b1 & 15
            p = ps + 6
            if ver < 2:
                count = struct.unpack_from('>H', data, p)[0]
                p += 2
            else:
                count = struct.unpack_from('>I', data, p)[0]
                p += 4
            for _ in range(count):
                if ver < 2:
                    iid = struct.unpack_from('>H', data, p)[0]
                    p += 2
                else:
                    iid = struct.unpack_from('>I', data, p)[0]
                    p += 4
                if ver in (1, 2):
                    p += 2  # construction_method
                p += 2      # data_reference_index
                p += base_sz
                ext_count = struct.unpack_from('>H', data, p)[0]
                p += 2
                for e in range(ext_count):
                    if ver in (1, 2) and idx_sz:
                        p += idx_sz
                    p += off_sz
                    if iid == primary_id and e == 0:
                        assert ext_count == 1
                        return p, len_sz
                    p += len_sz
    raise AssertionError('iloc primaire introuvable')


def _leb128(v):
    out = bytearray()
    while True:
        b = v & 0x7F
        v >>= 7
        if v:
            out.append(b | 0x80)
        else:
            out.append(b)
            return bytes(out)


def header_surgery(data, start_bit, end_bit, new_bits):
    """Remplace les bits [start_bit,end_bit) du frame header (relatifs
    au payload de l'OBU frame) par new_bits=[(valeur,nbits),...].
    Tuile inchangee ; tailles OBU frame, mdat et iloc corrigees."""
    r = parse_avif(data)[0]
    payload_off = r['item_off'] + r['_frame_item_rel']
    hdr_bits = r['_frame_header_bits']
    hdr_bytes = r['header_bytes_frame']
    assert 0 <= start_bit <= end_bit <= hdr_bits
    bits = []
    for i in range(hdr_bits):
        byte = data[payload_off + (i >> 3)]
        bits.append((byte >> (7 - (i & 7))) & 1)
    ins = []
    for val, n in new_bits:
        for k in range(n - 1, -1, -1):
            ins.append((val >> k) & 1)
    bits = bits[:start_bit] + ins + bits[end_bit:]
    # byte_alignment : zeros jusqu'a l'octet (pas de trailing_one)
    while len(bits) % 8:
        bits.append(0)
    new_hdr = bytearray()
    for i in range(0, len(bits), 8):
        byte = 0
        for b in bits[i:i + 8]:
            byte = (byte << 1) | b
        new_hdr.append(byte)
    tile = data[payload_off + hdr_bytes:
                r['item_off'] + r['_frame_obu_rel'] +
                r['_frame_obu_hdr_len'] + r['_frame_obu_size']]
    new_payload = bytes(new_hdr) + tile
    item = data[r['item_off']:r['item_off'] + r['item_len']]
    obu_rel = r['_frame_obu_rel']
    hdr0 = item[obu_rel]
    assert hdr0 & 2, 'OBU frame sans taille : chirurgie non prevue'
    obu_hdr = bytes([hdr0])
    if hdr0 & 4:
        obu_hdr += item[obu_rel + 1:obu_rel + 2]
    obu_hdr += _leb128(len(new_payload))
    new_item = (item[:obu_rel] + obu_hdr + new_payload +
                item[obu_rel + r['_frame_obu_hdr_len'] +
                     r['_frame_obu_size']:])
    delta = len(new_item) - len(item)
    out = bytearray(data[:r['item_off']] + new_item +
                    data[r['item_off'] + r['item_len']:])
    if delta:
        # mdat contenant l'item
        for pos, typ, size in _boxes(data, 0, len(data)):
            if typ == b'mdat' and pos < r['item_off'] < pos + size:
                struct.pack_into('>I', out, pos, size + delta)
                break
        else:
            raise AssertionError('mdat introuvable')
        fpos, fsz = _iloc_extent_length_field(data, r['primary_item_id'])
        old = int.from_bytes(data[fpos:fpos + fsz], 'big')
        out[fpos:fpos + fsz] = (old + delta).to_bytes(fsz, 'big')
    return bytes(out)


def lf_bit_layout(r):
    """Positions (relatives payload) des champs loop filter."""
    payload_off = r['item_off'] + r['_frame_item_rel']
    start = r['lf_bitpos'] - payload_off * 8
    nlev = 4 if (r['num_planes'] > 1 and any(r['lf_levels'][:2])) else 2
    sharp = start + 6 * nlev
    delta_en = sharp + 3
    return start, nlev, sharp, delta_en


def patch_levels_sharp(data, levels, sharp):
    r = parse_avif(data)[0]
    start, nlev, _, _ = lf_bit_layout(r)
    assert len(levels) == nlev, (levels, nlev)
    assert any(levels[:2]), 'un niveau luma doit rester non nul'
    new = [(v, 6) for v in levels] + [(sharp, 3)]
    return header_surgery(data, start, start + 6 * nlev + 3, new)


def check_info_fields(tmp, paths):
    """Champs loop filter stockes par avif.inc (asm) vs ref_avif.py."""
    obj = os.path.join(tmp, 'harness_info.o')
    exe = os.path.join(tmp, 'harness_info')
    subprocess.run([fi_mod.NASM, '-f', 'elf64', 'harness_info.asm',
                    '-o', obj], cwd=HERE, check=True)
    subprocess.run(['ld', obj, '-o', exe], check=True)
    out = os.path.join(tmp, 'info.bin')
    fields = [('lf_levels', 548, 4), ('lf_sharpness', 564, 1),
              ('lf_delta_enabled', 568, 1), ('lf_ref_deltas', 3912, 8),
              ('lf_mode_deltas', 3944, 2), ('delta_lf_present', 3952, 1),
              ('delta_lf_res', 3956, 1), ('delta_lf_multi', 3960, 1),
              ('lf_delta_update', 3964, 1), ('delta_q_res', 3968, 1),
              ('delta_q_present', 288, 1)]
    n = 0
    for path in paths:
        r = parse_avif(open(path, 'rb').read())[0]
        subprocess.run([exe, path, out], check=True)
        d = open(out, 'rb').read()
        code = struct.unpack_from('<I', d, 0)[0]
        assert code == 0, (path, code)
        info = d[4:4 + 4096]
        for name, off, cnt in fields:
            got = list(struct.unpack_from(f'<{cnt}i', info, off))
            exp = r[name] if cnt > 1 else [r[name]]
            assert got == exp, (path, name, got, exp)
        n += 1
    print(f'champs info asm vs ref: {n} fichiers exacts '
          f'(niveaux/sharpness/delta_en/ref+mode deltas/delta_lf)')
    return n


def write_tmp(tmp, name, data):
    p = os.path.join(tmp, name + '.avif')
    open(p, 'wb').write(data)
    return p


def main():
    assert shutil.which('ffmpeg'), 'ffmpeg requis cote test'
    write = '--write-corpus' in sys.argv
    with tempfile.TemporaryDirectory() as tmp:
        exe = fi_mod.build_harness(tmp)
        print('== corpus naturel deblock on, CDEF off ==')
        all_edges = []
        base_path = None
        for name, pat, w, h, crf, opts, pix, cpu, amp in CASES:
            p = fi_mod.encode(tmp, name, pat, w, h, crf, opts, pix,
                              cpu, amp)
            r, edges, _ = check_file(
                exe, p, tmp, 'gray' if pix == 'gray' else 'yuv420p')
            all_edges += edges
            if name == 'db_sinus35':
                base_path = p
            if write and name in STORE_NAMES:
                os.makedirs(STORED, exist_ok=True)
                shutil.copy(p, os.path.join(STORED, name + '.avif'))
        dist = Counter(((t[1] & 255), (t[1] >> 8) & 255,
                        (t[1] >> 16) & 255) for t in all_edges)
        print(f'TOTAL naturel: {len(CASES)} fichiers MAE=0, '
              f'bords={len(all_edges)}, '
              f'dist(plan,passe,filterSize)={dict(sorted(dist.items()))}')
        assert {k[0] for k in dist} == {0, 1, 2}, 'plans chroma absents'
        assert {k[1] for k in dist} == {0, 1}, 'passes absentes'
        assert {k[2] for k in dist} == {4, 8, 16}, 'filterSize incomplet'

        print('== regression deblock off (niveaux 0) ==')
        p = fi_mod.encode(tmp, 'db_off', 'sinus', 128, 96, 35, LF_OFF,
                          amp=10)
        r, edges, _ = check_file(exe, p, tmp, expect_lf=False, expect_edges=False)
        assert r['lf_levels'] == [0, 0, 0, 0] and not edges

        base = open(base_path, 'rb').read()
        br = parse_avif(base)[0]
        assert br['lf_delta_enabled'] == 1 and br['lf_delta_update'] == 0

        print('== chirurgie niveaux/sharpness (tuile identique) ==')
        surg_edges = []
        refs = {}
        for name, levels, sharp in [
                ('surg_63', [63, 63, 63, 63], 0),
                ('surg_asym', [40, 10, 50, 5], 0),
                ('surg_chroma0', [35, 35, 0, 0], 0),
                ('surg_weak', [1, 1, 1, 1], 0),
                ('surg_vonly', [45, 1, 45, 1], 0),
                ('surg_honly', [1, 45, 1, 45], 0)] + \
                [(f'surg_sharp{s}', [40, 40, 40, 40], s)
                 for s in range(8)]:
            data = patch_levels_sharp(base, levels, sharp)
            p = write_tmp(tmp, name, data)
            r, edges, ref = check_file(exe, p, tmp)
            assert r['lf_levels'] == levels and \
                r['lf_sharpness'] == sharp, (name, r['lf_levels'])
            surg_edges += edges
            refs[name] = ref
            if write and name in ('surg_63', 'surg_sharp5'):
                os.makedirs(STORED, exist_ok=True)
                shutil.copy(p, os.path.join(STORED, name + '.avif'))
        assert refs['surg_weak'] != refs['surg_63'], \
            'differentiel niveaux : pixels identiques ?'
        ndiff = sum(1 for a, b in zip(refs['surg_weak'], refs['surg_63'])
                    if a != b)
        print(f'differentiel tuile identique niveaux 1 vs 63: '
              f'{ndiff} octets de reference differents, MAE=0 des 2 cotes')

        print('== chirurgie delta_enabled=0 / delta_update ==')
        start, nlev, sharp_pos, den_pos = lf_bit_layout(br)
        # delta_enabled 1,update 0 -> delta_enabled 0 (1 bit supprime)
        data = header_surgery(base, den_pos, den_pos + 2, [(0, 1)])
        p = write_tmp(tmp, 'surg_deltaoff', data)
        r, edges, _ = check_file(exe, p, tmp)
        assert r['lf_delta_enabled'] == 0, r['lf_delta_enabled']
        surg_edges += edges
        if write:
            shutil.copy(p, os.path.join(STORED, 'surg_deltaoff.avif'))
        # delta_update=1 : ref/mode deltas non defaut
        for name, refd, moded in [
                ('surg_refplus20', [20, 0, 0, 0, -1, 0, -1, -1], [0, 0]),
                ('surg_refminus20', [-20, 5, 0, 0, -1, 0, -1, -1],
                 [7, -3]),
                ('surg_refminus64', [-64, 0, 0, 0, -1, 0, -1, -1],
                 [63, -64]),
                ('surg_ref63', [63, 0, 0, 0, -1, 0, -1, -1], [0, 0])]:
            new = [(1, 1), (1, 1)]  # delta_enabled, delta_update
            defaults = [1, 0, 0, 0, -1, 0, -1, -1]
            for i in range(8):
                if refd[i] != defaults[i]:
                    new += [(1, 1), (refd[i] & 0x7F, 7)]
                else:
                    new += [(0, 1)]
            for i in range(2):
                if moded[i] != 0:
                    new += [(1, 1), (moded[i] & 0x7F, 7)]
                else:
                    new += [(0, 1)]
            data = header_surgery(base, den_pos, den_pos + 2, new)
            p = write_tmp(tmp, name, data)
            r, edges, ref = check_file(
                exe, p, tmp,
                expect_edges=(name != 'surg_refminus64'))
            assert r['lf_delta_enabled'] == 1 and \
                r['lf_delta_update'] == 1, name
            assert r['lf_ref_deltas'] == refd, (name, r['lf_ref_deltas'])
            assert r['lf_mode_deltas'] == moded, (name,
                                                  r['lf_mode_deltas'])
            surg_edges += edges
            refs[name] = ref
            if write and name == 'surg_refminus20':
                shutil.copy(p, os.path.join(STORED, name + '.avif'))
        assert refs['surg_refplus20'] != refs['surg_refminus20']
        ndiff = sum(1 for a, b in zip(refs['surg_refplus20'],
                                      refs['surg_refminus20']) if a != b)
        print(f'differentiel ref delta +20 vs -20: {ndiff} octets '
              f'differents, MAE=0 des 2 cotes')

        print('== mono chirurgie niveaux/sharpness ==')
        p = fi_mod.encode(tmp, 'db_gray_surg', 'sinus', 128, 96, 35,
                          LF_ON, 'gray', 2, 10)
        gdata = open(p, 'rb').read()
        gr = parse_avif(gdata)[0]
        if any(gr['lf_levels'][:2]):
            data = patch_levels_sharp(gdata, [50, 20], 6)
            p2 = write_tmp(tmp, 'surg_gray', data)
            r, edges, _ = check_file(exe, p2, tmp, pix='gray')
            assert r['lf_levels'][:2] == [50, 20] and \
                r['lf_sharpness'] == 6
            assert all((t[1] & 255) == 0 for t in edges)
        else:
            print('  mono niveaux nuls a l encodeur, chirurgie sautee')

        stored = sorted(glob.glob(os.path.join(STORED, '*.avif')))
        if stored:
            print('== corpus_deblock stocke ==')
            for p in stored:
                pix = 'gray' if 'gray' in os.path.basename(p) else \
                    'yuv420p'
                check_file(exe, p, tmp, pix=pix)

        print('== CDEF+deblock exact v50, resto/delta_lf v51 ==')
        p = fi_mod.encode(tmp, 'pos_cdef', 'sinus', 128, 96, 15,
                          LF_ON.replace('enable-cdef=0',
                                        'enable-cdef=1'), amp=10)
        r = parse_avif(open(p, 'rb').read())[0]
        code, w, h, yuv, trace = fi_mod.run_asm(exe, p, tmp)
        print(f"pos_cdef: code={code} lf={r['lf_levels']} "
              f"cdef_en={r['enable_cdef']} forces={r['cdef_strengths']}")
        assert r['enable_cdef'] == 1 and \
            any(any(s) for s in r['cdef_strengths'])
        assert code == 0 and yuv == fi_mod.ffmpeg_yuv(p), 'pos_cdef'
        assert any(t[0] == 12 for t in trace), 'trace12 absente'
        assert any(t[0] == 10 for t in trace), 'trace10 cdef absente'
        for name, opts in [
                ('neg_resto', LF_ON.replace('enable-restoration=0',
                                            'enable-restoration=1'))]:
            p = fi_mod.encode(tmp, name, 'sinus', 128, 96, 15, opts,
                              amp=10)
            r = parse_avif(open(p, 'rb').read())[0]
            code, w, h, yuv, trace = fi_mod.run_asm(exe, p, tmp)
            print(f"{name}: code={code} lf={r['lf_levels']} "
                  f"cdef_en={r['enable_cdef']} "
                  f"forces={r['cdef_strengths']} "
                  f"resto={r['enable_restoration']}")
            assert code == 0 and yuv == fi_mod.ffmpeg_yuv(p), \
                (name, code)  # v51 : restoration acceptee
        # delta_lf_present=1 par chirurgie sur deltaq-mode=2
        p = fi_mod.encode(tmp, 'dq2', 'sinus', 128, 96, 35,
                          LF_ON + ':deltaq-mode=2', amp=10)
        ddata = open(p, 'rb').read()
        dr = parse_avif(ddata)[0]
        print(f"deltaq-mode=2: delta_q={dr['delta_q_present']} "
              f"delta_lf={dr['delta_lf_present']} lf={dr['lf_levels']}")
        assert dr['delta_q_present'] == 1 and \
            dr['delta_lf_present'] == 0
        payload_off = dr['item_off'] + dr['_frame_item_rel']
        dlf_bit = dr['delta_lf_bitpos'] - payload_off * 8
        data = header_surgery(ddata, dlf_bit, dlf_bit + 1,
                              [(1, 1), (2, 2), (1, 1)])
        p = write_tmp(tmp, 'neg_deltalf', data)
        r = parse_avif(open(p, 'rb').read())[0]
        code, w, h, yuv, trace = fi_mod.run_asm(exe, p, tmp)
        print(f"neg_deltalf: code={code} delta_lf={r['delta_lf_present']} "
              f"res={r['delta_lf_res']} multi={r['delta_lf_multi']}")
        assert r['delta_lf_present'] == 1 and r['delta_lf_res'] == 2 \
            and r['delta_lf_multi'] == 1
        assert code == 0 and yuv == fi_mod.ffmpeg_yuv(p), \
            ('delta_lf v51 MAE', code)

        print('== corpus reel 27 : debloques mesures ==')
        dec = ref = 0
        reasons = Counter()
        for p in sorted(glob.glob(os.path.join(HERE, 'corpus',
                                               'real_*.avif'))):
            code, w, h, yuv, trace = fi_mod.run_asm(exe, p, tmp)
            if code == 0:
                dec += 1
                r = parse_avif(open(p, 'rb').read())[0]
                # v51 : pix natif + reduction octets du harnais
                pix = {(0, 8): 'gray', (0, 10): 'gray10le',
                       (0, 12): 'gray12le', (1, 8): 'yuv420p',
                       (1, 10): 'yuv420p10le', (1, 12): 'yuv420p12le',
                       (2, 8): 'yuv422p', (2, 10): 'yuv422p10le',
                       (2, 12): 'yuv422p12le', (3, 8): 'yuv444p',
                       (3, 10): 'yuv444p10le',
                       (3, 12): 'yuv444p12le'}[(r['chroma'],
                                                r['depth'])]
                if r['mc'] == 0 and not r['mono']:  # v55 GBR
                    pix = 'gbrp' if r['depth'] == 8 else 'gbrp%dle' % r['depth']
                refy = fi_mod.ffmpeg_yuv(p, pix)
                if r['depth'] > 8:
                    import struct as _st
                    sh = r['depth'] - 8
                    refy = bytes((v + (1 << (sh - 1))) >> sh
                                 for v in _st.unpack(
                                     '<%dH' % (len(refy) // 2), refy))
                mae = sum(abs(a - b) for a, b in zip(yuv, refy)) / \
                    len(refy)
                print(f'  {os.path.basename(p)}: DECODE MAE={mae} '
                      f"lf={r['lf_levels']}")
                assert mae == 0, p
            else:
                ref += 1
                reasons[code] += 1
        print(f'corpus reel: {dec}/27 decodes MAE=0, {ref}/27 refuses '
              f'propres, codes={dict(sorted(reasons.items()))}')
        assert dec + ref == 27

        print('== champs info asm vs reference ==')
        info_paths = sorted(glob.glob(os.path.join(STORED, '*.avif'))) + \
            sorted(glob.glob(os.path.join(HERE, 'corpus', 'real_*.avif')))
        check_info_fields(tmp, info_paths)

        print('== fuzz sur fichier deblock + chirurgie ==')
        rng = random.Random(50)
        fuzz = os.path.join(tmp, 'fuzz.avif')
        sources = [base, open(os.path.join(
            tmp, 'surg_refminus20.avif'), 'rb').read()]
        n = 150 if QUICK else 500
        for trial in range(n):
            src = sources[trial % len(sources)]
            data = bytearray(src)
            if trial % 3 == 0:
                data = data[:rng.randrange(len(data) + 1)]
            else:
                for _ in range(rng.randrange(1, 9)):
                    if data:
                        data[rng.randrange(len(data))] = \
                            rng.randrange(256)
            open(fuzz, 'wb').write(bytes(data))
            code, w, h, yuv, trace = fi_mod.run_asm(exe, fuzz, tmp)
            assert code in (0, 1, 2, 3) or code >= 100, (trial, code)
        print(f'fuzz: {n} cas sans crash')
    print('OK')


if __name__ == '__main__':
    main()
