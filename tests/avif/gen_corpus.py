#!/usr/bin/env python3
"""Genere le corpus AVIF de test phase 1 dans corpus/ + manifest.json.

Sources :
- encodes reels ffmpeg/libaom-av1 (rien de tout ca dans le binaire livre)
- conteneurs ISOBMFF synthetiques construits ici autour d'items AV1 reels
  (iloc v0/v1/v2, construction idat, extents multiples, largesize,
  size=0, alpha iref/auxC, pitm/infe/ipma versions)
- deux bitstreams AV1 synthetiques conformes en syntaxe (en-tetes
  seulement, tuiles factices) pour les chemins que libaom still-picture
  ne produit pas : segmentation, film grain, superres, tuiles
  non-uniformes, loop restoration, timing/decoder-model/frame-id.
Usage : python3 gen_corpus.py
"""
import json, os, struct, subprocess, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ref_avif import parse_avif, AvifError
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
CORPUS = os.path.join(HERE, 'corpus')
os.makedirs(CORPUS, exist_ok=True)
manifest = {}

def save(name, data, status=0, spot=None):
    with open(os.path.join(CORPUS, name), 'wb') as fh:
        fh.write(data)
    manifest[name] = {'expect_status': status, 'spot': spot or {}}
    print(name, len(data), 'status attendu', status)

def make_png(path, w, h, alpha=False):
    im = Image.new('RGBA' if alpha else 'RGB', (w, h))
    px = im.load()
    for y in range(h):
        for x in range(w):
            r = x * 255 // max(w - 1, 1)
            g = y * 255 // max(h - 1, 1)
            b = (x * 3 + y * 5) % 256
            px[x, y] = (r, g, b, 128 + (x % 128)) if alpha else (r, g, b)
    d = ImageDraw.Draw(im)
    if w > 20 and h > 20:
        d.ellipse([w // 5, h // 5, 4 * w // 5, 4 * h // 5],
                  fill=(220, 40, 40, 200) if alpha else (220, 40, 40))
    im.save(path)

def ffmpeg(args, out_name, status=0, spot=None):
    out = os.path.join(CORPUS, out_name)
    cmd = ['ffmpeg', '-y', '-v', 'error'] + args + [out]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        print('ECHEC ffmpeg', out_name, r.stderr.strip()[:300])
        return None
    manifest[out_name] = {'expect_status': status, 'spot': spot or {}}
    print(out_name, os.path.getsize(out))
    return out

TMP = os.path.join(CORPUS, '_tmp')
os.makedirs(TMP, exist_ok=True)
for name, (w, h) in {'g1': (1, 1), 'g2': (2, 2), 'g3': (3, 5),
                     'g16': (16, 16), 'g64': (64, 48), 'g127': (127, 63),
                     'g333': (333, 257), 'g640': (640, 480),
                     'g1024': (1024, 768), 'gwide': (800, 8),
                     'gtall': (8, 800)}.items():
    make_png(os.path.join(TMP, name + '.png'), w, h)
make_png(os.path.join(TMP, 'alpha.png'), 64, 48, alpha=True)

def enc(png, out, *extra, spot=None):
    return ffmpeg(['-i', os.path.join(TMP, png), '-frames:v', '1',
                   '-c:v', 'libaom-av1', '-still-picture', '1',
                   '-cpu-used', '8'] + list(extra), out, spot=spot)

enc('g1.png', 'real_1x1_420.avif', '-pix_fmt', 'yuv420p', '-crf', '30',
    spot={'width': 1, 'height': 1, 'chroma': 1, 'depth': 8})
enc('g2.png', 'real_2x2_420.avif', '-pix_fmt', 'yuv420p', '-crf', '30')
enc('g3.png', 'real_3x5_420.avif', '-pix_fmt', 'yuv420p', '-crf', '30')
enc('g16.png', 'real_16x16_444.avif', '-pix_fmt', 'yuv444p', '-crf', '20')
enc('g64.png', 'real_64x48_420.avif', '-pix_fmt', 'yuv420p', '-crf', '30',
    spot={'width': 64, 'height': 48, 'chroma': 1, 'seq_profile': 0})
enc('g64.png', 'real_64x48_422.avif', '-pix_fmt', 'yuv422p', '-crf', '30',
    spot={'chroma': 2, 'seq_profile': 2})
enc('g64.png', 'real_64x48_444.avif', '-pix_fmt', 'yuv444p', '-crf', '30',
    spot={'chroma': 3, 'seq_profile': 1})
enc('g64.png', 'real_64x48_gray.avif', '-pix_fmt', 'gray', '-crf', '30',
    spot={'chroma': 0, 'mono': 1, 'num_planes': 1})
enc('g64.png', 'real_64x48_420_10.avif', '-pix_fmt', 'yuv420p10le', '-crf', '30',
    spot={'depth': 10, 'chroma': 1})
enc('g64.png', 'real_64x48_422_10.avif', '-pix_fmt', 'yuv422p10le', '-crf', '30',
    spot={'depth': 10, 'chroma': 2})
enc('g64.png', 'real_64x48_444_10.avif', '-pix_fmt', 'yuv444p10le', '-crf', '30',
    spot={'depth': 10, 'chroma': 3})
enc('g64.png', 'real_64x48_420_12.avif', '-pix_fmt', 'yuv420p12le', '-crf', '30',
    spot={'depth': 12, 'chroma': 1, 'seq_profile': 2})
enc('g64.png', 'real_64x48_444_12.avif', '-pix_fmt', 'yuv444p12le', '-crf', '30',
    spot={'depth': 12, 'chroma': 3})
enc('g64.png', 'real_64x48_gbr.avif', '-pix_fmt', 'gbrp', '-crf', '30',
    spot={'chroma': 3, 'mc': 0, 'full_range': 1})
enc('g64.png', 'real_64x48_lossless444.avif', '-pix_fmt', 'yuv444p',
    '-aom-params', 'lossless=1',
    spot={'base_q': 0, 'coded_lossless': 1, 'all_lossless': 1})
enc('g127.png', 'real_127x63_420.avif', '-pix_fmt', 'yuv420p', '-crf', '25')
enc('g333.png', 'real_333x257_420.avif', '-pix_fmt', 'yuv420p', '-crf', '30',
    spot={'width': 333, 'height': 257})
enc('g640.png', 'real_640x480_420.avif', '-pix_fmt', 'yuv420p', '-crf', '32')
enc('g1024.png', 'real_1024x768_420.avif', '-pix_fmt', 'yuv420p', '-crf', '30',
    spot={'width': 1024, 'height': 768})
enc('g1024.png', 'real_1024x768_tiles2x2.avif', '-pix_fmt', 'yuv420p',
    '-crf', '30', '-tile-columns', '1', '-tile-rows', '1',
    spot={'tile_cols': 2, 'tile_rows': 2, 'tiles_located': 4})
enc('g1024.png', 'real_1024x768_tiles4x1.avif', '-pix_fmt', 'yuv420p',
    '-crf', '30', '-tile-columns', '2', '-tile-rows', '0',
    spot={'tile_cols': 4, 'tile_rows': 1, 'tiles_located': 4})
enc('gwide.png', 'real_800x8_420.avif', '-pix_fmt', 'yuv420p', '-crf', '30')
enc('gtall.png', 'real_8x800_420.avif', '-pix_fmt', 'yuv420p', '-crf', '30')
enc('g64.png', 'real_64x48_crf0.avif', '-pix_fmt', 'yuv420p', '-crf', '0')
# alpha reel (item auxiliaire)
ffmpeg(['-i', os.path.join(TMP, 'alpha.png'), '-filter_complex',
        '[0:v]split[a][b];[b]alphaextract[al]', '-map', '[a]', '-map', '[al]',
        '-frames:v', '1', '-c:v:0', 'libaom-av1', '-c:v:1', 'libaom-av1',
        '-still-picture', '1', '-cpu-used', '8', '-pix_fmt:0', 'yuv420p',
        '-pix_fmt:1', 'gray', '-crf', '30'],
       'real_64x48_alpha.avif', spot={'alpha_item_id': 2})
# sequence avis (pas still-picture : en-tete non reduit)
ffmpeg(['-f', 'lavfi', '-i', 'testsrc2=size=128x96:rate=5:duration=1',
        '-c:v', 'libaom-av1', '-cpu-used', '8', '-pix_fmt', 'yuv420p',
        '-crf', '35'],
       'real_128x96_avis.avif', spot={'reduced': 0, 'width': 128})
# film grain via denoise (peut ne pas activer apply_grain selon version)
enc('g333.png', 'real_333x257_denoise.avif', '-pix_fmt', 'yuv420p',
    '-crf', '30', '-denoise-noise-level', '12')

# ---------- construction ISOBMFF synthetique ----------
def box(typ, payload):
    return struct.pack('>I', len(payload) + 8) + typ + payload

def fullbox(typ, version, flags, payload):
    return box(typ, bytes([version]) + flags.to_bytes(3, 'big') + payload)

def leb128(v):
    out = b''
    while True:
        b = v & 0x7F
        v >>= 7
        if v:
            out += bytes([b | 0x80])
        else:
            out += bytes([b])
            return out

def obu(typ, payload, ext=False, has_size=True):
    hdr = (typ << 3) | (4 if ext else 0) | (2 if has_size else 0)
    out = bytes([hdr]) + (b'\x00' if ext else b'')
    if has_size:
        out += leb128(len(payload))
    return out + payload

base = open(os.path.join(CORPUS, 'real_64x48_420.avif'), 'rb').read()
br, base_item, base_tiles, _, _ = parse_avif(base)
# av1C d'origine : retrouver via les proprietes du parseur de reference
from ref_avif import Parser
bp = Parser(base); bp.parse()
av1c_payload = None
for typ, off, ln in bp.props:
    if typ == b'av1C':
        av1c_payload = base[off:off + ln]
assert av1c_payload

def build_container(item, w=64, h=48, av1c=None, alpha_item=None,
                    iloc_version=0, construction=0, extents=1, gap=False,
                    largesize_mdat=False, size0_mdat=False,
                    major=b'avif', compat=(b'avif', b'mif1', b'miaf'),
                    pitm_version=0, infe_version=2, ipma_version=0,
                    ipma_flags=0, base_offset_mode=False, index_size=0):
    av1c = av1c if av1c is not None else av1c_payload
    ftyp = box(b'ftyp', major + struct.pack('>I', 0) + b''.join(compat))
    hdlr = fullbox(b'hdlr', 0, 0, struct.pack('>I', 0) + b'pict' +
                   b'\0' * 12 + b'\0')
    if pitm_version == 0:
        pitm = fullbox(b'pitm', 0, 0, struct.pack('>H', 1))
    else:
        pitm = fullbox(b'pitm', 1, 0, struct.pack('>I', 1))
    def infe(iid):
        if infe_version == 2:
            return fullbox(b'infe', 2, 0, struct.pack('>HH', iid, 0) +
                           b'av01' + b'\0')
        return fullbox(b'infe', 3, 0, struct.pack('>IH', iid, 0) +
                       b'av01' + b'\0')
    items = [infe(1)] + ([infe(2)] if alpha_item else [])
    iinf = fullbox(b'iinf', 0, 0, struct.pack('>H', len(items)) + b''.join(items))
    ispe = fullbox(b'ispe', 0, 0, struct.pack('>II', w, h))
    av1c_box = box(b'av1C', av1c)
    colr = box(b'colr', b'nclx' + struct.pack('>HHHB', 1, 13, 6, 0))
    pixi = fullbox(b'pixi', 0, 0, bytes([3, 8, 8, 8]))
    props = [ispe, av1c_box, colr, pixi]
    assoc = {1: [1, 2, 3, 4]}
    if alpha_item:
        props.append(fullbox(b'ispe', 0, 0, struct.pack('>II', w, h)))
        props.append(box(b'auxC',
                         b'urn:mpeg:mpegB:cicp:systems:auxiliary:alpha\0'))
        assoc[2] = [5, 6]
    ipco = box(b'ipco', b''.join(props))
    ipma_payload = struct.pack('>I', len(assoc))
    for iid, idxs in assoc.items():
        if ipma_version == 0:
            ipma_payload += struct.pack('>H', iid)
        else:
            ipma_payload += struct.pack('>I', iid)
        ipma_payload += bytes([len(idxs)])
        for ix in idxs:
            if ipma_flags & 1:
                ipma_payload += struct.pack('>H', 0x8000 | ix)
            else:
                ipma_payload += bytes([0x80 | ix])
    ipma = fullbox(b'ipma', ipma_version, ipma_flags, ipma_payload)
    iprp = box(b'iprp', ipco + ipma)
    iref = b''
    if alpha_item:
        auxl = box(b'auxl', struct.pack('>HHH', 2, 1, 1))
        iref = fullbox(b'iref', 0, 0, auxl)
    # donnees : mdat (item + alpha + gap eventuel) ou idat
    gap_bytes = b'\xEE' if gap else b''
    if alpha_item:
        split = len(item) // 2
        mdat_payload = item[:split] + gap_bytes + item[split:] + alpha_item
        alpha_rel = split + len(gap_bytes) + (len(item) - split)
    else:
        split = len(item) // 2
        mdat_payload = item[:split] + gap_bytes + item[split:]
        alpha_rel = 0
    if extents == 1 and not gap:
        mdat_payload = item + (alpha_item or b'')
        alpha_rel = len(item)
    idat = b''
    if construction == 1:
        idat = box(b'idat', item + (alpha_item or b''))
        alpha_rel = len(item)
    # iloc (taille fixe par variante : offset patche apres calcul meta)
    def make_iloc(item_off, alpha_off):
        offset_size = 8 if iloc_version == 2 else 4
        length_size = 8 if iloc_version == 2 else 4
        base_size = 8 if base_offset_mode else 0
        b0 = (offset_size << 4) | length_size
        b1 = (base_size << 4) | index_size
        payload = bytes([b0, b1])
        n_items = 2 if alpha_item else 1
        if iloc_version < 2:
            payload += struct.pack('>H', n_items)
        else:
            payload += struct.pack('>I', n_items)
        def entry(iid, off, length, n_ext):
            e = struct.pack('>H', iid) if iloc_version < 2 \
                else struct.pack('>I', iid)
            if iloc_version in (1, 2):
                e += struct.pack('>H', construction)
            e += struct.pack('>H', 0)  # data_reference_index
            if base_offset_mode:
                e += struct.pack('>Q', off)
                off = 0
            elif base_size:
                e += b'\0' * base_size
            e += struct.pack('>H', n_ext)
            if n_ext == 1:
                parts = [(off, length)]
            elif n_ext == 2:
                parts = [(off, split), (off + split + len(gap_bytes),
                                         length - split)]
            else:  # 3 extents contigus
                s1, s2 = length // 3, length // 3
                parts = [(off, s1), (off + s1, s2),
                         (off + s1 + s2, length - s1 - s2)]
            for eo, el in parts:
                if iloc_version in (1, 2) and index_size:
                    e += (1).to_bytes(index_size, 'big')
                e += eo.to_bytes(offset_size, 'big')
                e += el.to_bytes(length_size, 'big')
            return e
        payload += entry(1, item_off, len(item), extents)
        if alpha_item:
            payload += entry(2, alpha_off, len(alpha_item), 1)
        return fullbox(b'iloc', iloc_version, 0, payload)
    # meta provisoire pour connaitre la taille, puis offsets reels
    meta0 = fullbox(b'meta', 0, 0, hdlr + pitm + iinf + make_iloc(0, 0) +
                    iprp + iref + idat)
    mdat_hdr = 16 if largesize_mdat else 8
    mdat_start = len(ftyp) + len(meta0)
    if construction == 1:
        item_off = 0
        alpha_off = alpha_rel
    elif base_offset_mode:
        item_off = mdat_start + mdat_hdr
        alpha_off = item_off + alpha_rel
    else:
        item_off = mdat_start + mdat_hdr
        alpha_off = item_off + alpha_rel
    meta = fullbox(b'meta', 0, 0, hdlr + pitm + iinf +
                   make_iloc(item_off, alpha_off) + iprp + iref + idat)
    assert len(meta) == len(meta0)
    if construction == 1:
        return ftyp + meta
    if largesize_mdat:
        mdat = struct.pack('>I', 1) + b'mdat' + \
            struct.pack('>Q', len(mdat_payload) + 16) + mdat_payload
    elif size0_mdat:
        mdat = struct.pack('>I', 0) + b'mdat' + mdat_payload
    else:
        mdat = box(b'mdat', mdat_payload)
    return ftyp + meta + mdat

save('syn_iloc_v0.avif', build_container(base_item))
save('syn_iloc_v1_index.avif', build_container(base_item, iloc_version=1,
                                               index_size=4))
save('syn_iloc_v2_64bit.avif', build_container(base_item, iloc_version=2),
     spot={'extent_count': 1})
save('syn_iloc_v1_idat.avif', build_container(base_item, iloc_version=1,
                                              construction=1),
     spot={'construction': 1})
save('syn_extents3_contigus.avif', build_container(base_item, extents=3),
     spot={'extent_count': 3})
save('syn_extents2_gap.avif', build_container(base_item, extents=2, gap=True),
     status=7)
save('syn_largesize_mdat.avif', build_container(base_item, largesize_mdat=True))
save('syn_size0_mdat.avif', build_container(base_item, size0_mdat=True))
save('syn_major_mif1.avif', build_container(base_item, major=b'mif1'))
save('syn_versions_pitm1_infe3_ipma1.avif',
     build_container(base_item, pitm_version=1, infe_version=3,
                     ipma_version=1, ipma_flags=1))
save('syn_base_offset.avif', build_container(base_item, iloc_version=1,
                                             base_offset_mode=True))
gray = open(os.path.join(CORPUS, 'real_64x48_gray.avif'), 'rb').read()
_, gray_item, _, _, _ = parse_avif(gray)
save('syn_alpha_iref_auxc.avif',
     build_container(base_item, alpha_item=gray_item),
     spot={'alpha_item_id': 2, 'alpha_ispe_w': 64})
save('syn_alpha_idat.avif',
     build_container(base_item, alpha_item=gray_item, iloc_version=1,
                     construction=1),
     spot={'alpha_item_id': 2, 'construction': 1})

# ---------- transformations OBU sur item reel ----------
def split_obus(item):
    out, pos = [], 0
    while pos < len(item):
        hdr = item[pos]
        typ = (hdr >> 3) & 0xF
        p = pos + 1 + ((hdr >> 2) & 1)
        if (hdr >> 1) & 1:
            size, shift = 0, 0
            while True:
                b = item[p]; p += 1
                size |= (b & 0x7F) << shift; shift += 7
                if not (b & 0x80):
                    break
        else:
            size = len(item) - p
        out.append((typ, item[p:p + size]))
        pos = p + size
    return out

obus = split_obus(base_item)
seq_payload = [p for t, p in obus if t == 1][0]
frame_payload = [p for t, p in obus if t == 6][0]
hdr_bytes = br['header_bytes_frame']
tg_payload = frame_payload[hdr_bytes:]

item_meta = (obu(2, b'') + obu(5, leb128(4) + struct.pack('>II', 1000, 400))
             + obu(1, seq_payload) + obu(6, frame_payload)
             + obu(15, b'\x00\x00'))
save('syn_obu_td_metadata_padding.avif', build_container(item_meta),
     spot={'obu_count': 5})
item_ext = obu(1, seq_payload, ext=True) + obu(6, frame_payload, ext=True)
save('syn_obu_extension.avif', build_container(item_ext))
item_nosize = obu(1, seq_payload) + obu(6, frame_payload, has_size=False)
save('syn_obu_no_size_last.avif', build_container(item_nosize))
item_noseq = obu(6, frame_payload)
# ffmpeg laisse configOBUs vide : on construit un av1C complet
av1c_full = av1c_payload[:4] + obu(1, seq_payload)
save('syn_obu_seq_from_av1c.avif',
     build_container(item_noseq, av1c=av1c_full),
     spot={'seq_seen': 1, 'frame_w': 64})
# frame header OBU + tile group OBU separes : retrouver la position exacte
# du trailing bit par essais (plus grand p donnant les memes parametres)
found = None
for p in range(7, -1, -1):
    cand = bytearray(frame_payload[:hdr_bytes])
    if cand[-1] & ((1 << (p + 1)) - 1):
        continue  # bits apres p non nuls : pas la fin d'en-tete
    cand[-1] |= (1 << p)
    item_c = obu(1, seq_payload) + obu(3, bytes(cand)) + obu(4, tg_payload)
    try:
        r_c, _, tiles_c, _, _ = parse_avif(build_container(item_c))
    except AvifError:
        continue
    if (r_c['frame_w'], r_c['base_q'], r_c['tiles_located']) == \
            (br['frame_w'], br['base_q'], br['tiles_located']):
        found = item_c
        break
assert found, 'separation frame header / tile group impossible'
save('syn_obu_framehdr_tilegroup.avif', build_container(found),
     spot={'obu_count': 3, 'tiles_located': 1})

# ---------- bitstreams synthetiques (en-tetes conformes) ----------
class BW:
    def __init__(self):
        self.bits = []
    def f(self, v, n):
        for i in range(n - 1, -1, -1):
            self.bits.append((v >> i) & 1)
        return self
    def su(self, v, n):
        return self.f(v & ((1 << n) - 1), n)
    def ns(self, v, n):
        if n <= 1:
            return self
        w = n.bit_length()
        m = (1 << w) - n
        if v < m:
            return self.f(v, w - 1)
        return self.f((v + m) >> 1, w - 1).f((v + m) & 1, 1)
    def trailing(self):
        self.bits.append(1)
        while len(self.bits) % 8:
            self.bits.append(0)
        return self
    def align(self):
        while len(self.bits) % 8:
            self.bits.append(0)
        return self
    def bytes(self):
        assert len(self.bits) % 8 == 0
        out = bytearray()
        for i in range(0, len(self.bits), 8):
            b = 0
            for bit in self.bits[i:i + 8]:
                b = (b << 1) | bit
            out.append(b)
        return bytes(out)

def delta_q(bw, v):
    if v == 0:
        bw.f(0, 1)
    else:
        bw.f(1, 1).su(v, 7)

# --- synthetique A : reduced still, cuisine complete
bw = BW()
bw.f(0, 3).f(1, 1).f(1, 1)          # profile0 still reduced
bw.f(5, 5)                            # seq_level_idx
bw.f(10, 4).f(9, 4)                   # frame width/height bits -1
bw.f(1023, 11).f(767, 10)             # max frame 1024x768
bw.f(1, 1).f(1, 1).f(1, 1)           # use128, filter_intra, edge
bw.f(1, 1).f(1, 1).f(1, 1)           # superres, cdef, restoration
bw.f(0, 1)                            # high_bitdepth
bw.f(0, 1)                            # mono
bw.f(1, 1).f(1, 8).f(13, 8).f(6, 8)  # description 709
bw.f(0, 1)                            # full_range
bw.f(1, 2)                            # chroma_sample_position (420)
bw.f(1, 1)                            # separate_uv_delta_q
bw.f(1, 1)                            # film_grain_params_present
seq_a = bw.trailing().bytes()

bw = BW()
bw.f(0, 1)                            # disable_cdf_update
bw.f(1, 1)                            # allow_screen_content_tools
bw.f(0, 1)                            # force_integer_mv (intra -> 1)
# frame_size : superres denom 11
bw.f(1, 1).f(2, 3)
# render_size different 1000x700
bw.f(1, 1).f(999, 16).f(699, 16)
# allow_intrabc non code (upscaled != frame)
# tile_info non-uniforme : sbCols=6 (745px, sb128), sbRows=6
bw.f(0, 1)                            # uniform_tile_spacing_flag
bw.ns(1, 6).ns(0, 4).ns(2, 3)         # largeurs sb 2,1,3
# maxTileHeightSb : minLog2Tiles=0 -> area 36 / widest 3 = 12, borne sbRows
bw.ns(3, 6).ns(1, 2)                  # hauteurs sb 4,2
bw.f(5, 3)                            # context_update_tile_id
bw.f(2, 2)                            # tile_size_bytes_minus_1 -> 3
# quantization
bw.f(80, 8)
delta_q(bw, -5)
bw.f(1, 1)                            # diff_uv_delta
delta_q(bw, 3); delta_q(bw, -2); delta_q(bw, 1); delta_q(bw, 0)
bw.f(1, 1).f(5, 4).f(6, 4).f(7, 4)    # qmatrix
# segmentation
bw.f(1, 1)
seg_feats = {(0, 0): -20, (0, 5): 3, (1, 1): 10}
seg_bits = [8, 6, 6, 6, 6, 3, 0, 0]
seg_signed = [1, 1, 1, 1, 1, 0, 0, 0]
for i in range(8):
    for j in range(8):
        if (i, j) in seg_feats:
            bw.f(1, 1)
            if seg_signed[j]:
                bw.su(seg_feats[(i, j)], 1 + seg_bits[j])
            else:
                bw.f(seg_feats[(i, j)], seg_bits[j])
        else:
            bw.f(0, 1)
# delta_q / delta_lf
bw.f(1, 1).f(2, 2)
bw.f(1, 1).f(1, 2).f(1, 1)
# loop filter
bw.f(20, 6).f(18, 6).f(10, 6).f(12, 6).f(3, 3)
bw.f(1, 1).f(1, 1)                    # delta enabled + update
for i in range(8):
    if i == 0:
        bw.f(1, 1).su(1, 7)
    elif i == 3:
        bw.f(1, 1).su(-2, 7)
    else:
        bw.f(0, 1)
bw.f(1, 1).su(1, 7).f(0, 1)           # mode deltas
# cdef damping 4, bits 2
bw.f(1, 2).f(2, 2)
for k in range(4):
    bw.f(k + 1, 4).f(k % 3, 2).f(k + 2, 4).f((k + 1) % 3, 2)
# lr types [switchable, wiener, none] -> remap [3,1,0]
bw.f(1, 2).f(2, 2).f(0, 2)
bw.f(1, 1)                            # lr_unit_shift (128 -> +1 = 2)
bw.f(1, 1)                            # lr_uv_shift
bw.f(1, 1)                            # tx_mode_select
bw.f(1, 1)                            # reduced_tx_set
# film grain
bw.f(1, 1).f(0x1234, 16)
bw.f(2, 4).f(10, 8).f(20, 8).f(100, 8).f(30, 8)
bw.f(0, 1)                            # chroma_scaling_from_luma
bw.f(1, 4).f(50, 8).f(60, 8)          # num_cb_points
bw.f(0, 4)                            # num_cr_points
bw.f(1, 2).f(2, 2)                    # grain_scaling, ar_coeff_lag
for k in range(12):
    bw.f(100 + k, 8)                  # ar_coeffs_y
for k in range(13):
    bw.f(90 + k, 8)                   # ar_coeffs_cb
bw.f(1, 2).f(2, 2)                    # ar_shift, grain_scale_shift
bw.f(200, 8).f(210, 8).f(300, 9)      # cb mult/luma/offset
bw.f(1, 1).f(0, 1)                    # overlap, clip
frame_hdr_a = bw.align().bytes()
# tile group : 6 tuiles, tile_size_bytes=3
tile_sizes = [10, 20, 30, 40, 50, 60]
tg = BW()
tg.f(1, 1).f(0, 3).f(5, 3)
tg_payload = tg.align().bytes()
for i, ts in enumerate(tile_sizes):
    if i < len(tile_sizes) - 1:
        tg_payload += (ts - 1).to_bytes(3, 'little')  # tile_size_minus_1
    tg_payload += bytes([0xA0 + i]) * ts
item_a = obu(1, seq_a) + obu(6, frame_hdr_a + tg_payload)
av1c_a = bytes([0x81, 5, 0x0D, 0]) + obu(1, seq_a)
save('syn_bitstream_cuisine.avif',
     build_container(item_a, w=1024, h=768, av1c=av1c_a),
     spot={'tile_cols': 3, 'tile_rows': 2, 'ctx_update_tile_id': 5,
           'tile_size_bytes': 3, 'frame_w': 745, 'render_w': 1000,
           'base_q': 80, 'seg_enabled': 1, 'apply_grain': 1,
           'superres_denom': 11, 'tiles_located': 6, 'use128': 1,
           'delta_q_present': 1, 'tx_mode': 2})

# --- synthetique B : non-reduit, timing/decoder model/frame id, lossless
bw = BW()
bw.f(2, 3).f(0, 1).f(0, 1)           # profile2, pas still, pas reduit
bw.f(1, 1)                            # timing_info_present
bw.f(1, 32).f(30, 32).f(0, 1)         # tick, time_scale, equal_interval=0
bw.f(1, 1)                            # decoder_model_info_present
bw.f(4, 5).f(1, 32).f(4, 5).f(4, 5)   # buffer_delay/removal/pres len-1
bw.f(1, 1)                            # initial_display_delay_present
bw.f(1, 5)                            # operating_points_cnt_minus_1
bw.f(0, 12).f(9, 5).f(1, 1)           # op0 idc, level9, tier1
bw.f(1, 1).f(10, 5).f(10, 5).f(0, 1)  # decoder model op0
bw.f(1, 1).f(2, 4)                    # initial display delay op0
bw.f(257, 12).f(4, 5)                 # op1 idc, level4 (pas de tier)
bw.f(0, 1)                            # decoder model op1 absent
bw.f(0, 1)                            # initial display delay op1 absent
bw.f(7, 4).f(7, 4)                    # frame bits 8/8
bw.f(199, 8).f(149, 8)                # max 200x150
bw.f(1, 1).f(2, 4).f(1, 3)            # frame_id present, delta-2, add-1
bw.f(0, 1).f(0, 1).f(0, 1)            # use128=0, filter, edge
bw.f(1, 1).f(0, 1).f(1, 1).f(1, 1)    # interintra, masked, warped, dual
bw.f(1, 1).f(1, 1).f(1, 1)            # order_hint, jnt, ref_mvs
bw.f(0, 1).f(1, 1)                    # choose_sct=0, force_sct=1
bw.f(0, 1).f(0, 1)                    # choose_imv=0, force_imv=0
bw.f(4, 3)                            # order_hint_bits_minus_1 -> 5
bw.f(0, 1).f(0, 1).f(0, 1)            # superres, cdef, restoration off
bw.f(1, 1).f(1, 1)                    # high_bitdepth, twelve_bit
bw.f(0, 1)                            # mono
bw.f(0, 1)                            # color description absent
bw.f(1, 1)                            # full_range
bw.f(1, 1).f(0, 1)                    # subsx=1 subsy=0 (422, 12 bits)
bw.f(0, 1)                            # separate_uv
bw.f(0, 1)                            # film grain absent
seq_b = bw.trailing().bytes()

bw = BW()
bw.f(0, 1)                            # show_existing
bw.f(0, 2)                            # frame_type KEY
bw.f(1, 1)                            # show_frame
bw.f(0, 5)                            # temporal_point_info
bw.f(1, 1)                            # disable_cdf_update
# allow_sct force, force_imv force
bw.f(3, 6)                            # current_frame_id (idLen=6)
bw.f(1, 1)                            # frame_size_override
bw.f(7, 5)                            # order_hint
bw.f(1, 1).f(0, 5)                    # buffer_removal present, op0 temps
# refresh all infere, frame_size override 200x150
bw.f(199, 8).f(149, 8)
bw.f(0, 1)                            # render same
bw.f(1, 1)                            # allow_intrabc
# tile_info uniforme : sbCols=4, sbRows=3 (sb64)
bw.f(1, 1)                            # uniform
bw.f(1, 1).f(0, 1)                    # cols_log2 0->1, stop
bw.f(0, 1)                            # rows_log2 reste 0
bw.f(1, 1)                            # context_update_tile_id (1 bit)
bw.f(0, 2)                            # tile_size_bytes = 1
bw.f(0, 8)                            # base_q 0
delta_q(bw, 0)
delta_q(bw, 0); delta_q(bw, 0)        # u_dc, u_ac (v copies)
bw.f(0, 1)                            # qmatrix off
bw.f(0, 1)                            # segmentation off
# delta_q absent (base 0), lossless : lf/cdef/lr/tx inferes
bw.f(0, 1)                            # reduced_tx_set
frame_hdr_b = bw.align().bytes()
tg = BW()
tg.f(1, 1).f(0, 1).f(1, 1)            # present, tg_start 0, tg_end 1
tg_payload_b = tg.align().bytes() + bytes([4]) + b'\xB0' * 5 + b'\xB1' * 7  # tile_size_minus_1
item_b = obu(1, seq_b) + obu(6, frame_hdr_b + tg_payload_b)
av1c_b = bytes([0x81, (2 << 5) | 9, 0xE8, 0]) + obu(1, seq_b)
save('syn_bitstream_timing_frameid.avif',
     build_container(item_b, w=200, h=150, av1c=av1c_b),
     spot={'depth': 12, 'chroma': 2, 'seq_profile': 2, 'reduced': 0,
           'frame_id_present': 1, 'order_hint': 7, 'allow_intrabc': 1,
           'tile_cols': 2, 'tile_rows': 1, 'ctx_update_tile_id': 1,
           'coded_lossless': 1, 'tiles_located': 2, 'frame_w': 200})

with open(os.path.join(CORPUS, 'manifest.json'), 'w') as fh:
    json.dump(manifest, fh, indent=1, sort_keys=True)
print('corpus :', len(manifest), 'fichiers')
