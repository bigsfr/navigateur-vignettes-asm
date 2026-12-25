#!/usr/bin/env python3
"""Corpus + preuves du chantier JXL conteneur (jxl_container.inc, v55).

Aucune librairie JPEG XL dans le decodeur livre : ffmpeg/libjxl ne sert
ici que d'encodeur de corpus et d'oracle pixel (references BGRA, MAE),
exactement comme ffmpeg/libdav1d pour l'AVIF. Le conteneur, le parseur
de reference Python ci-dessous et le harnais sont ecrits pour ce projet.

Usage :
  python3 gen_corpus.py              genere corpus/ + manifest.json
  python3 gen_corpus.py --selftest   corpus deja genere : harnais ASM
                                     (pages guard) vs reference Python
                                     sur tout le corpus, fuzz conteneur
                                     seede, assemblage+lien win64 PE
  python3 gen_corpus.py --mae A.bgra B.bgra
                                     MAE/max/differents entre 2 BGRA
  python3 gen_corpus.py --sample [chemin]
                                     mesure un .jxl reel (defaut :
                                     ~/workspace/user/files/sample.jxl)

Le corpus est reproductible a versions ffmpeg/libjxl egales (sources
deterministes, effort fixe) ; manifest.json enregistre les SHA-256 pour
detecter tout ecart d'environnement. Les references .bgra sont la
premiere frame decodee par ffmpeg (pour une animation, ffmpeg/libjxl
ne rend qu'une frame par cette voie : c'est precisement la vignette).
"""
import ctypes
import hashlib
import json
import mmap
import os
import random
import struct
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
CORPUS = os.path.join(HERE, 'corpus')
SIG = bytes.fromhex('0000000c4a584c200d0a870a')

# --- constantes miroir de jxl_container.inc (verifiees par le harnais) ---
STRUCT_SIZE = 1152
MAX_SEGMENTS = 64
F = dict(CONTAINER=1, NAKED=2, ANIMATED=4, PREVIEW=8, INTRINSIC=16,
         EXIF=32, XML=64, JUMB=128, UUID=256, JBRD=512, JXLI=1024,
         BROB=2048, LEVEL10=4096, ALL_DEFAULT=8192, EXTRA=16384,
         TIMECODE=32768, UNKNOWN_BOX=65536, MINOR1=131072,
         SMALL_HDR=262144, NEEDS_L10=524288, ORIENT=1048576, JXLP=2097152)
B = dict(SIG=1, FTYP=2, JXLL=4, JXLC=8, JXLP=16, BROB=32, EXIF=64,
         XML=128, JUMB=256, UUID=512, JBRD=1024, JXLI=2048, UNKNOWN=4096)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def mae(a, b):
    """(MAE par octet, ecart max, octets differents) ou None si tailles !=."""
    if len(a) != len(b) or not a:
        return None
    total = 0
    mx = 0
    diff = 0
    for x, y in zip(a, b):
        d = abs(x - y)
        total += d
        if d > mx:
            mx = d
        if d:
            diff += 1
    return (total / len(a), mx, diff)


# =====================================================================
# Parseur de reference Python : memes regles documentees que
# jxl_container.inc, ecrit independamment du code ASM (la comparaison
# harnais/reference est la preuve ; un desaccord = bug a trancher).
# =====================================================================
class RefError(Exception):
    def __init__(self, code, off=0):
        self.code = code
        self.off = off


RATIOS = [None, (1, 1), (12, 10), (4, 3), (3, 2), (16, 9), (5, 4), (2, 1)]
DIST_SIZE = [(9, 1), (13, 1), (18, 1), (30, 1)]
DIST_PREV8 = [(None, 16), (None, 32), (5, 1), (9, 33)]
DIST_PREV = [(6, 1), (8, 65), (10, 321), (12, 1345)]
DIST_TPS_NUM = [(None, 100), (None, 1000), (10, 1), (30, 1)]
DIST_TPS_DEN = [(None, 1), (None, 1001), (8, 1), (10, 1)]
DIST_LOOPS = [(None, 0), (3, 0), (16, 0), (32, 0)]


class BitReader:
    """Bits LSB-first sur le codestream reassemble (bytes)."""

    def __init__(self, cs):
        self.cs = cs
        self.pos = 0

    def bits(self, n):
        v = 0
        for i in range(n):
            if self.pos // 8 >= len(self.cs):
                raise RefError(2)
            v |= ((self.cs[self.pos // 8] >> (self.pos % 8)) & 1) << i
            self.pos += 1
        return v

    def u32(self, dist):
        n, base = dist[self.bits(2)]
        return base if n is None else self.bits(n) + base

    def size(self, preview=False):
        div8 = self.bits(1)
        if preview:
            dist = DIST_PREV8 if div8 else DIST_PREV
            h = self.u32(dist)
            if div8:
                h *= 8
        elif div8:
            h = (self.bits(5) + 1) * 8
        else:
            h = self.u32(DIST_SIZE)
        ratio = self.bits(3)
        if ratio == 0:
            if preview:
                w = self.u32(dist)
                if div8:
                    w *= 8
            elif div8:
                w = (self.bits(5) + 1) * 8
            else:
                w = self.u32(DIST_SIZE)
        else:
            num, den = RATIOS[ratio]
            w = h * num // den
        return w, h, div8


def ref_parse(data):
    """-> dict struct (memes champs que l'ASM) ; leve RefError(code, off)
    avec le dict partiel attache a .partial, comme l'ASM remplit la struct
    jusqu'au point d'echec."""
    out = dict(cs_len=0, cs_ptr_off=None, width=0, height=0, intr_w=0,
               intr_h=0, prev_w=0, prev_h=0, flags=0, level=5,
               orientation=1, tps_num=0, tps_den=0, num_loops=0,
               n_segments=0, n_boxes=0, n_brob=0, n_jxlp=0,
               first_cs_off=0, hdr_bits=0, box_mask=0, brob_inner=0,
               error_off=0, segments=[])
    try:
        _ref_parse(data, out)
    except RefError as e:
        out['error_off'] = e.off
        e.partial = out
        raise
    return out


def _add_segment(out, off, length, pos):
    if length == 0:
        return
    if out['n_segments'] >= MAX_SEGMENTS:
        raise RefError(5, pos)
    out['segments'].append((off, length))
    out['n_segments'] += 1
    out['cs_len'] += length


def _box_header(data, pos):
    """-> (totale, payload_off, payload_len, type) ; reste >= 8 garanti."""
    size32 = struct.unpack('>I', data[pos:pos + 4])[0]
    typ = data[pos + 4:pos + 8]
    if size32 == 1:
        if len(data) - pos < 16:
            raise RefError(2, pos)
        total = struct.unpack('>Q', data[pos + 8:pos + 16])[0]
        if total < 16:
            raise RefError(3, pos)
        hdr = 16
    elif size32 == 0:
        total = len(data) - pos
        hdr = 8
    else:
        if size32 < 8:
            raise RefError(3, pos)
        total = size32
        hdr = 8
    if total > len(data) - pos:
        raise RefError(2, pos)
    return total, pos + hdr, total - hdr, typ


def _ref_parse(data, out):
    n = len(data)
    if n == 0:
        raise RefError(2, 0)
    if n >= 2 and data[:2] == b'\xff\x0a':
        out['flags'] |= F['NAKED']
        out['cs_len'] = n
        out['cs_ptr_off'] = 0
        out['n_segments'] = 1
        out['segments'] = [(0, n)]
        out['first_cs_off'] = 0
        _ref_head(data, out, n)
        return
    if n < 12:
        if data[0] == 0xFF or SIG[:n] == data:
            raise RefError(2, 0)
        raise RefError(1, 0)
    if data[:12] != SIG:
        raise RefError(1, 0)
    out['flags'] |= F['CONTAINER']
    out['box_mask'] |= B['SIG']
    out['n_boxes'] = 1
    pos = 12
    state = 0            # 0 aucun, 1 jxlc, 2 jxlp ouvert, 3 jxlp termine
    expected = 0
    seen_jxll = False
    # ftyp obligatoire
    if n - pos < 8:
        raise RefError(2, pos)
    total, poff, plen, typ = _box_header(data, pos)
    if typ != b'ftyp' or total < 20 or total % 4:
        raise RefError(3, pos)
    if data[poff:poff + 4] != b'jxl ':
        raise RefError(3, pos)
    minor = struct.unpack('>I', data[poff + 4:poff + 8])[0]
    if minor > 1:
        raise RefError(3, pos)
    if minor == 1:
        out['flags'] |= F['MINOR1']
    brands = [data[poff + 8 + i:poff + 12 + i]
              for i in range(0, plen - 8, 4)]
    if b'jxl ' not in brands:
        raise RefError(3, pos)
    out['box_mask'] |= B['FTYP']
    out['n_boxes'] += 1
    pos += total
    meta = {b'Exif': ('EXIF', 'EXIF'), b'xml ': ('XML', 'XML'),
            b'jumb': ('JUMB', 'JUMB'), b'uuid': ('UUID', 'UUID'),
            b'jbrd': ('JBRD', 'JBRD'), b'jxli': ('JXLI', 'JXLI')}
    while pos < n:
        if n - pos < 8:
            raise RefError(3, pos)
        total, poff, plen, typ = _box_header(data, pos)
        out['n_boxes'] += 1
        if typ == b'jxlc':
            if state != 0:
                raise RefError(3, pos)
            state = 1
            out['box_mask'] |= B['JXLC']
            out['first_cs_off'] = poff
            out['cs_ptr_off'] = poff
            _add_segment(out, poff, plen, pos)
        elif typ == b'jxlp':
            if state in (1, 3) or plen < 4:
                raise RefError(3, pos)
            index = struct.unpack('>I', data[poff:poff + 4])[0]
            if index & 0x7FFFFFFF != expected:
                raise RefError(3, pos)
            expected += 1
            out['n_jxlp'] += 1
            out['flags'] |= F['JXLP']
            out['box_mask'] |= B['JXLP']
            state = 3 if index & 0x80000000 else 2
            if plen > 4:
                if out['cs_len'] == 0:
                    out['first_cs_off'] = poff + 4
                _add_segment(out, poff + 4, plen - 4, pos)
        elif typ == b'jxll':
            if seen_jxll or state != 0 or plen != 1:
                raise RefError(3, pos)
            val = data[poff]
            if val not in (5, 10):
                raise RefError(3, pos)
            if val == 10:
                out['flags'] |= F['LEVEL10']
            out['level'] = val
            seen_jxll = True
            out['box_mask'] |= B['JXLL']
        elif typ == b'brob':
            out['n_brob'] += 1
            out['flags'] |= F['BROB']
            out['box_mask'] |= B['BROB']
            if plen < 4:
                raise RefError(3, pos)
            inner = data[poff:poff + 4]
            if out['n_brob'] == 1:
                out['brob_inner'] = struct.unpack('<I', inner)[0]
            if inner[:3] in (b'jxl', b'JXL') or inner in (b'jbrd', b'ftyp'):
                raise RefError(3, pos)
            if inner in meta and inner not in (b'jbrd', b'jxli'):
                fname, bname = meta[inner]
                out['flags'] |= F[fname]
                out['box_mask'] |= B[bname]
            else:
                out['flags'] |= F['UNKNOWN_BOX']
                out['box_mask'] |= B['UNKNOWN']
        elif typ in meta:
            if typ == b'uuid' and plen < 16:
                raise RefError(3, pos)
            fname, bname = meta[typ]
            out['flags'] |= F[fname]
            out['box_mask'] |= B[bname]
        elif typ in (b'JXL ', b'ftyp'):
            raise RefError(3, pos)
        else:
            out['flags'] |= F['UNKNOWN_BOX']
            out['box_mask'] |= B['UNKNOWN']
        pos += total
    if state == 0 or state == 2:
        raise RefError(3, n)
    cs = b''.join(data[o:o + l] for o, l in out['segments'])
    _ref_head(cs, out, n)


def _ref_head(cs, out, file_len):
    if len(cs) < 2 or cs[:2] != b'\xff\x0a':
        raise RefError(6, out['first_cs_off'])
    br = BitReader(cs)
    try:
        br.bits(16)
        w, h, small = br.size()
        out['width'], out['height'] = w, h
        if small:
            out['flags'] |= F['SMALL_HDR']
        if w == 0 or h == 0:
            raise RefError(6, out['first_cs_off'])
        if w > 262144 or h > 262144 or w * h > 268435456:
            out['flags'] |= F['NEEDS_L10']
        if br.bits(1):
            out['flags'] |= F['ALL_DEFAULT']
        elif br.bits(1):
            out['flags'] |= F['EXTRA']
            out['orientation'] = br.bits(3) + 1
            if out['orientation'] != 1:
                out['flags'] |= F['ORIENT']
            if br.bits(1):
                out['flags'] |= F['INTRINSIC']
                out['intr_w'], out['intr_h'], _ = br.size()
            if br.bits(1):
                out['flags'] |= F['PREVIEW']
                out['prev_w'], out['prev_h'], _ = br.size(preview=True)
            if br.bits(1):
                out['flags'] |= F['ANIMATED']
                out['tps_num'] = br.u32(DIST_TPS_NUM)
                out['tps_den'] = br.u32(DIST_TPS_DEN)
                out['num_loops'] = br.u32(DIST_LOOPS)
                if br.bits(1):
                    out['flags'] |= F['TIMECODE']
    except RefError as e:
        if e.code == 2:
            e.off = file_len  # comme l'ASM : fin du fichier
        raise
    out['hdr_bits'] = br.pos - 16

# =====================================================================
# Generation du corpus
# =====================================================================
def pattern_rgb(w, h, seed=1):
    """Source deterministe : degrade + damier + bruit seede (photo-ish)."""
    rnd = random.Random(seed)
    buf = bytearray()
    for y in range(h):
        for x in range(w):
            r = (x * 255 // max(w - 1, 1) + (40 if (x // 8 + y // 8) % 2 else 0)) % 256
            g = (y * 255 // max(h - 1, 1)) % 256
            b = ((x + y) * 3 + rnd.randrange(24)) % 256
            buf += bytes([r, g, b])
    return bytes(buf)


def source_raw(fmt, w, h, frames=1, seed=1):
    """-> (raw, bgra premiere frame ou None si >8 bits)."""
    raws = []
    bgra = None
    for fr in range(frames):
        rgb = pattern_rgb(w, h, seed + fr)
        if fmt == 'rgb24':
            raw = rgb
            if fr == 0:
                bgra = bytearray()
                for i in range(0, len(rgb), 3):
                    bgra += bytes([rgb[i + 2], rgb[i + 1], rgb[i], 255])
        elif fmt == 'rgba':
            raw = bytearray()
            if fr == 0:
                bgra = bytearray()
            for i in range(w * h):
                a = (i * 37 + fr * 60) % 256
                raw += rgb[i * 3:i * 3 + 3] + bytes([a])
                if fr == 0:
                    bgra += bytes([rgb[i * 3 + 2], rgb[i * 3 + 1],
                                   rgb[i * 3], a])
            raw = bytes(raw)
        elif fmt == 'gray':
            raw = bytes(rgb[i * 3] for i in range(w * h))
            if fr == 0:
                bgra = bytearray()
                for v in raw:
                    bgra += bytes([v, v, v, 255])
        elif fmt == 'ya8':
            raw = bytearray()
            if fr == 0:
                bgra = bytearray()
            for i in range(w * h):
                v, a = rgb[i * 3], (200 - i % 100) % 256
                raw += bytes([v, a])
                if fr == 0:
                    bgra += bytes([v, v, v, a])
            raw = bytes(raw)
        elif fmt == 'gray16le':
            raw = b''.join(struct.pack('<H', (i * 977 + fr) % 65536)
                           for i in range(w * h))
        elif fmt == 'rgb48le':
            raw = bytearray()
            for i in range(w * h):
                raw += struct.pack('<HHH', rgb[i * 3] * 257,
                                   rgb[i * 3 + 1] * 257, rgb[i * 3 + 2] * 257)
            raw = bytes(raw)
        elif fmt == 'rgba64le':
            raw = bytearray()
            for i in range(w * h):
                raw += struct.pack('<HHHH', rgb[i * 3] * 257,
                                   rgb[i * 3 + 1] * 257, rgb[i * 3 + 2] * 257,
                                   (i * 37 % 256) * 257)
            raw = bytes(raw)
        else:
            raise ValueError(fmt)
        raws.append(raw)
    return b''.join(raws), (bytes(bgra) if bgra is not None else None)


def run(cmd):
    return subprocess.run(cmd, capture_output=True, text=True)


def ffmpeg_ref_bgra(path):
    """Premiere frame BGRA via ffmpeg/libjxl (oracle), ou None."""
    r = subprocess.run(['ffmpeg', '-hide_banner', '-v', 'error', '-i', path,
                        '-frames:v', '1', '-f', 'rawvideo',
                        '-pix_fmt', 'bgra', '-'],
                       capture_output=True)
    return r.stdout if r.returncode == 0 and r.stdout else None


def box(typ, payload, largesize=False, size0=False):
    if size0:
        return struct.pack('>I', 0) + typ + payload
    if largesize:
        return struct.pack('>I', 1) + typ + struct.pack('>Q', 16 + len(payload)) + payload
    return struct.pack('>I', 8 + len(payload)) + typ + payload


def ftyp(minor=0, brands=(b'jxl ',)):
    return box(b'ftyp', b'jxl ' + struct.pack('>I', minor) + b''.join(brands))


def jxlp(index, payload, last=False):
    return box(b'jxlp', struct.pack('>I', index | (0x80000000 if last else 0)) + payload)


# name, fmt, w, h, frames, codec, opts, lossless8 (MAE source attendue 0)
ENCODE_CASES = [
    ('ll_gray_1x1', 'gray', 1, 1, 1, 'libjxl', ['-distance', '0', '-modular', '1'], True),
    ('ll_gray_17x13', 'gray', 17, 13, 1, 'libjxl', ['-distance', '0', '-modular', '1'], True),
    ('ll_gray_320x200', 'gray', 320, 200, 1, 'libjxl', ['-distance', '0', '-modular', '1'], True),
    ('ll_ya_64x48', 'ya8', 64, 48, 1, 'libjxl', ['-distance', '0', '-modular', '1'], True),
    ('ll_rgb_1x1', 'rgb24', 1, 1, 1, 'libjxl', ['-distance', '0', '-modular', '1'], True),
    ('ll_rgb_8x8', 'rgb24', 8, 8, 1, 'libjxl', ['-distance', '0', '-modular', '1'], True),
    ('ll_rgb_17x13', 'rgb24', 17, 13, 1, 'libjxl', ['-distance', '0', '-modular', '1'], True),
    ('ll_rgb_64x48', 'rgb24', 64, 48, 1, 'libjxl', ['-distance', '0', '-modular', '1'], True),
    ('ll_rgb_256x256', 'rgb24', 256, 256, 1, 'libjxl', ['-distance', '0', '-modular', '1'], True),
    ('ll_rgb_320x200', 'rgb24', 320, 200, 1, 'libjxl', ['-distance', '0', '-modular', '1'], True),
    ('ll_rgb_200x1', 'rgb24', 200, 1, 1, 'libjxl', ['-distance', '0', '-modular', '1'], True),
    ('ll_rgb_1x200', 'rgb24', 1, 200, 1, 'libjxl', ['-distance', '0', '-modular', '1'], True),
    ('ll_rgba_1x1', 'rgba', 1, 1, 1, 'libjxl', ['-distance', '0', '-modular', '1'], True),
    ('ll_rgba_17x13', 'rgba', 17, 13, 1, 'libjxl', ['-distance', '0', '-modular', '1'], True),
    ('ll_rgba_64x48', 'rgba', 64, 48, 1, 'libjxl', ['-distance', '0', '-modular', '1'], True),
    ('ll_gray16_17x13', 'gray16le', 17, 13, 1, 'libjxl', ['-distance', '0', '-modular', '1'], False),
    ('ll_rgb48_17x13', 'rgb48le', 17, 13, 1, 'libjxl', ['-distance', '0', '-modular', '1'], False),
    ('ll_rgba64_17x13', 'rgba64le', 17, 13, 1, 'libjxl', ['-distance', '0', '-modular', '1'], False),
    ('vardct_xyb_rgb_64x48', 'rgb24', 64, 48, 1, 'libjxl', ['-distance', '1.0', '-modular', '0', '-xyb', '1'], False),
    ('vardct_xyb_rgb_320x200', 'rgb24', 320, 200, 1, 'libjxl', ['-distance', '1.0', '-modular', '0', '-xyb', '1'], False),
    ('vardct_xyb_rgba_64x48', 'rgba', 64, 48, 1, 'libjxl', ['-distance', '1.0', '-modular', '0', '-xyb', '1'], False),
    ('vardct_xyb_gray_64x48', 'gray', 64, 48, 1, 'libjxl', ['-distance', '1.0', '-modular', '0', '-xyb', '1'], False),
    ('lossy_modular_noxyb_rgb_64x48', 'rgb24', 64, 48, 1, 'libjxl', ['-distance', '1.0', '-modular', '1', '-xyb', '0'], False),
    ('anim_rgb_32x32_4f', 'rgb24', 32, 32, 4, 'libjxl_anim', ['-distance', '0', '-modular', '1'], True),
    ('anim_rgba_32x32_3f', 'rgba', 32, 32, 3, 'libjxl_anim', ['-distance', '0', '-modular', '1'], True),
    ('anim_vardct_rgb_64x48_3f', 'rgb24', 64, 48, 3, 'libjxl_anim', ['-distance', '1.0', '-modular', '0', '-xyb', '1'], False),
]


def generate():
    os.makedirs(CORPUS, exist_ok=True)
    for old in os.listdir(CORPUS):
        p = os.path.join(CORPUS, old)
        shutil.rmtree(p) if os.path.isdir(p) else os.remove(p)
    manifest = {'generator': 'tests/jxl/gen_corpus.py',
                'ffmpeg': run(['ffmpeg', '-version']).stdout.splitlines()[0],
                'files': {}}
    naked = {}          # name -> codestream nu (pour les conteneurs)
    ref_bgra = {}

    def record(name, data, kind, expect=0, twin=None, source_bgra=None,
               lossless=False, note=''):
        path = os.path.join(CORPUS, name + '.jxl')
        with open(path, 'wb') as fh:
            fh.write(data)
        entry = {'kind': kind, 'expect_code': expect, 'size': len(data),
                 'sha256': sha(data), 'note': note}
        try:
            ref = ref_parse(data)
            code = 0
        except RefError as e:
            ref, code = e.partial, e.code
        assert code == expect, f'{name}: reference code {code} != attendu {expect}'
        entry['ref'] = {k: ref[k] for k in
                        ('cs_len', 'width', 'height', 'flags', 'level',
                         'orientation', 'tps_num', 'tps_den', 'num_loops',
                         'n_segments', 'n_boxes', 'n_brob', 'n_jxlp',
                         'hdr_bits', 'box_mask', 'error_off')}
        entry['flag_names'] = [k for k, v in F.items() if ref['flags'] & v]
        if expect == 0:
            bgra = ffmpeg_ref_bgra(path)
            entry['ffmpeg_bgra'] = bool(bgra)
            if bgra:
                with open(os.path.join(CORPUS, name + '.bgra'), 'wb') as fh:
                    fh.write(bgra)
                ref_bgra[name] = bgra
                entry['bgra_sha256'] = sha(bgra)
                entry['bgra_size'] = len(bgra)
                assert len(bgra) == ref['width'] * ref['height'] * 4, name
            if source_bgra is not None and bgra:
                m = mae(bgra, source_bgra)
                entry['mae_vs_source'] = m[0]
                entry['max_vs_source'] = m[1]
                if lossless:
                    assert m[0] == 0 and m[1] == 0, f'{name}: lossless MAE {m}'
            if twin and bgra and twin in ref_bgra:
                m = mae(bgra, ref_bgra[twin])
                entry['mae_vs_twin'] = m[0] if m else None
                assert m and m[0] == 0, f'{name}: twin {twin} MAE {m}'
        manifest['files'][name + '.jxl'] = entry
        print(f"{name}.jxl {len(data)} o code={expect} "
              f"{ref['width']}x{ref['height']} flags={entry['flag_names']}")
        return entry

    # --- encodes ffmpeg/libjxl (oracle d'encodage, jamais livre) ---
    for (name, fmt, w, h, frames, codec, opts, lossless) in ENCODE_CASES:
        raw, src_bgra = source_raw(fmt, w, h, frames, seed=len(name))
        tmp_in = os.path.join(CORPUS, '_src.raw')
        tmp_out = os.path.join(CORPUS, '_enc.jxl')
        with open(tmp_in, 'wb') as fh:
            fh.write(raw)
        cmd = ['ffmpeg', '-hide_banner', '-v', 'error', '-y',
               '-f', 'rawvideo', '-pix_fmt', fmt, '-s', f'{w}x{h}',
               '-r', '10', '-i', tmp_in,
               '-c:v', codec, '-effort', '3'] + opts
        if frames > 1:
            # image2 refuse le 2e paquet libjxl_anim (fichier tronque a
            # la 1re frame, rc=234) ; image2pipe ecrit l'animation entiere
            cmd += ['-f', 'image2pipe']
        cmd += [tmp_out]
        r = run(cmd)
        assert r.returncode == 0, f'{name}: ffmpeg {r.stderr[-400:]}'
        data = open(tmp_out, 'rb').read()
        record(name, data, 'ffmpeg-' + codec, source_bgra=src_bgra,
               lossless=lossless,
               note=f'{fmt} {w}x{h} x{frames} ' + ' '.join(opts))
        if data[:2] == b'\xff\x0a':
            naked[name] = data
        else:
            # conteneur produit par libjxl (16 bits) : extraire le cs nu
            ref = ref_parse(data)
            naked[name] = b''.join(data[o:o + l] for o, l in ref['segments'])
    os.remove(os.path.join(CORPUS, '_src.raw'))
    os.remove(os.path.join(CORPUS, '_enc.jxl'))

    # --- conteneurs synthetiques autour de codestreams reels ---
    cs = naked['ll_rgb_64x48']
    anim = naked['anim_rgb_32x32_4f']
    exif = struct.pack('>I', 0) + b'II*\x00\x08\x00\x00\x00\x00\x00\x00\x00'
    meta_boxes = (box(b'Exif', exif) + box(b'xml ', b'<x:xmpmeta/>') +
                  box(b'uuid', bytes(range(16)) + b'payload') +
                  box(b'jumb', b'\x00' * 20) + box(b'jbrd', b'\x00' * 12) +
                  box(b'jxli', b'\x00' * 8))
    cont = [
        ('cont_jxlc', SIG + ftyp() + box(b'jxlc', cs), 'll_rgb_64x48'),
        ('cont_jxlc_largesize', SIG + ftyp() + box(b'jxlc', cs, largesize=True), 'll_rgb_64x48'),
        ('cont_jxlc_size0', SIG + ftyp() + box(b'jxlc', cs, size0=True), 'll_rgb_64x48'),
        ('cont_jxll5_jxlc', SIG + ftyp() + box(b'jxll', b'\x05') + box(b'jxlc', cs), 'll_rgb_64x48'),
        ('cont_jxll10_jxlc', SIG + ftyp() + box(b'jxll', b'\x0a') + box(b'jxlc', cs), 'll_rgb_64x48'),
        ('cont_meta_jxlc', SIG + ftyp() + meta_boxes + box(b'jxlc', cs), 'll_rgb_64x48'),
        ('cont_meta_after_jxlc', SIG + ftyp() + box(b'jxlc', cs) + box(b'xml ', b'<x/>'), 'll_rgb_64x48'),
        ('cont_unknown_box', SIG + ftyp() + box(b'abcd', b'12345678') + box(b'jxlc', cs), 'll_rgb_64x48'),
        ('cont_ftyp_minor1', SIG + ftyp(minor=1, brands=(b'jxl ', b'isom')) + box(b'jxlc', cs), 'll_rgb_64x48'),
        ('cont_jxlp_2', SIG + ftyp() + jxlp(0, cs[:100]) + jxlp(1, cs[100:], last=True), 'll_rgb_64x48'),
        ('cont_jxlp_1byte_head', SIG + ftyp() + jxlp(0, cs[:1]) + jxlp(1, cs[1:2]) + jxlp(2, cs[2:], last=True), 'll_rgb_64x48'),
        ('cont_jxlp_meta_between', SIG + ftyp() + jxlp(0, cs[:50]) + box(b'xml ', b'<x/>') + jxlp(1, cs[50:], last=True), 'll_rgb_64x48'),
        ('cont_jxlp_empty_piece', SIG + ftyp() + jxlp(0, b'') + jxlp(1, cs, last=True), 'll_rgb_64x48'),
        ('cont_anim_jxlp', SIG + ftyp() + jxlp(0, anim[:10]) + jxlp(1, anim[10:], last=True), 'anim_rgb_32x32_4f'),
    ]
    # 64 pieces exactement (limite de la struct)
    step = (len(cs) + 63) // 64
    pieces = [cs[i * step:(i + 1) * step] for i in range(64)]
    cont.append(('cont_jxlp_64pieces',
                 SIG + ftyp() + b''.join(
                     jxlp(i, p, last=(i == 63)) for i, p in enumerate(pieces)),
                 'll_rgb_64x48'))
    for name, data, twin in cont:
        record(name, data, 'container-synthetic', twin=twin)
    # brob de metadonnees : contenu Brotli factice, ffmpeg peut refuser de
    # decoder (il decompresse) ; notre extract doit accepter et ignorer.
    brob = (SIG + ftyp() + box(b'brob', b'Exif' + b'\x1b\x00\x00') +
            box(b'brob', b'xml ' + b'\x1b\x00\x00') + box(b'jxlc', cs))
    e = record('cont_brob_meta_jxlc', brob, 'container-synthetic',
               note='brob Exif/xml factices : ignores, pixels = jxlc')
    if e.get('mae_vs_twin') is None and 'cont_brob_meta_jxlc' in ref_bgra:
        m = mae(ref_bgra['cont_brob_meta_jxlc'], ref_bgra['ll_rgb_64x48'])
        e['mae_vs_twin'] = m[0] if m else None

    # --- cas negatifs : refus propres attendus, jamais de crash ---
    neg = [
        ('neg_not_jxl', b'\x89PNG\r\n\x1a\n' + b'\x00' * 32, 1),
        ('neg_empty', b'', 2),
        ('neg_ff_only', b'\xff', 2),
        ('neg_sig_prefix', SIG[:7], 2),
        ('neg_sig_only', SIG, 2),
        ('neg_ftyp_missing', SIG + box(b'jxlc', cs), 3),
        ('neg_ftyp_brand', SIG + box(b'ftyp', b'avif' + struct.pack('>I', 0) + b'jxl ') + box(b'jxlc', cs), 3),
        ('neg_ftyp_minor2', SIG + ftyp(minor=2) + box(b'jxlc', cs), 3),
        ('neg_ftyp_no_compat', SIG + ftyp(brands=(b'isom',)) + box(b'jxlc', cs), 3),
        ('neg_ftyp_short', SIG + box(b'ftyp', b'jxl ' + struct.pack('>I', 0)) + box(b'jxlc', cs), 3),
        ('neg_jxlc_jxlp_mix', SIG + ftyp() + box(b'jxlc', cs) + jxlp(0, cs, last=True), 3),
        ('neg_jxlc_double', SIG + ftyp() + box(b'jxlc', cs) + box(b'jxlc', cs), 3),
        ('neg_jxlp_gap', SIG + ftyp() + jxlp(0, cs[:10]) + jxlp(2, cs[10:], last=True), 3),
        ('neg_jxlp_no_last', SIG + ftyp() + jxlp(0, cs[:10]) + jxlp(1, cs[10:]), 3),
        ('neg_jxlp_after_last', SIG + ftyp() + jxlp(0, cs, last=True) + jxlp(1, b'x', last=True), 3),
        ('neg_jxlp_short', SIG + ftyp() + box(b'jxlp', b'\x00\x00'), 3),
        ('neg_jxll_bad_value', SIG + ftyp() + box(b'jxll', b'\x07') + box(b'jxlc', cs), 3),
        ('neg_jxll_double', SIG + ftyp() + box(b'jxll', b'\x05') + box(b'jxll', b'\x05') + box(b'jxlc', cs), 3),
        ('neg_jxll_after_cs', SIG + ftyp() + box(b'jxlc', cs) + box(b'jxll', b'\x05'), 3),
        ('neg_jxll_size2', SIG + ftyp() + box(b'jxll', b'\x05\x05') + box(b'jxlc', cs), 3),
        ('neg_brob_jxlc', SIG + ftyp() + box(b'brob', b'jxlc' + b'\x1b\x00') + box(b'jxlc', cs), 3),
        ('neg_brob_short', SIG + ftyp() + box(b'brob', b'Ex') + box(b'jxlc', cs), 3),
        ('neg_uuid_short', SIG + ftyp() + box(b'uuid', b'\x00' * 8) + box(b'jxlc', cs), 3),
        ('neg_box_truncated', SIG + ftyp() + struct.pack('>I', 9999) + b'jxlc' + cs, 2),
        ('neg_box_size_small', SIG + ftyp() + struct.pack('>I', 4) + b'jxlc' + cs, 3),
        ('neg_largesize_small', SIG + ftyp() + struct.pack('>I', 1) + b'jxlc' + struct.pack('>Q', 12) + cs, 3),
        ('neg_trailing_3', SIG + ftyp() + box(b'jxlc', cs) + b'abc', 3),
        ('neg_no_cs', SIG + ftyp() + box(b'xml ', b'<x/>'), 3),
        ('neg_jxlc_bad_head', SIG + ftyp() + box(b'jxlc', b'\x00\x01\x02\x03'), 6),
        ('neg_jxlc_empty', SIG + ftyp() + box(b'jxlc', b''), 6),
        ('neg_head_truncated', SIG + ftyp() + box(b'jxlc', b'\xff\x0a'), 2),
        ('neg_ftyp_repeated', SIG + ftyp() + ftyp() + box(b'jxlc', cs), 3),
        ('neg_sig_repeated', SIG + ftyp() + SIG + box(b'jxlc', cs), 3),
    ]
    step65 = (len(cs) + 64) // 65
    pieces65 = [cs[i * step65:(i + 1) * step65] for i in range(65)]
    neg.append(('neg_jxlp_65pieces',
                SIG + ftyp() + b''.join(
                    jxlp(i, p, last=(i == 64)) for i, p in enumerate(pieces65)), 5))
    for name, data, code in neg:
        record(name, data, 'negative', expect=code)


    # --- en-tetes synthetiques : chemins que ffmpeg ne produit pas
    # (orientation, intrinseque, preview, timecodes, dims niveau 10).
    # Codestream = FF 0A + bits d'en-tete + bourrage : Extract doit
    # identifier, ffmpeg ne peut pas decoder (pas de frame) et c'est
    # attendu : ces fichiers ne prouvent que l'identification.
    class BW:
        def __init__(self):
            self.bits = []
        def put(self, v, n):
            for i in range(n):
                self.bits.append((v >> i) & 1)
            return self
        def u32(self, dist, sel, raw=0):
            self.put(sel, 2)
            n, base = dist[sel]
            if n is not None:
                self.put(raw, n)
            return self
        def bytes(self):
            out = bytearray((len(self.bits) + 7) // 8)
            for i, b in enumerate(self.bits):
                out[i // 8] |= b << (i % 8)
            return bytes(out)
    def size_bits(bw, w, h):
        # forme non-small, ratio 0, selecteur 18 bits (dims <= 262144)
        # ou 30 bits au-dela
        sel = 2 if max(w, h) <= 262144 else 3
        n = DIST_SIZE[sel][0]
        bw.put(0, 1).u32(DIST_SIZE, sel, h - 1).put(0, 3).u32(DIST_SIZE, sel, w - 1)
        return bw
    def head_case(name, build, note):
        bw = BW()
        build(bw)
        record(name, b'\xff\x0a' + bw.bytes() + b'\x00' * 16,
               'synthetic-head', note=note)
    def b_orient(bw):
        size_bits(bw, 64, 48)
        bw.put(0, 1).put(1, 1).put(5, 3)          # extra, orientation 6
        bw.put(1, 1); size_bits(bw, 32, 24)        # intrinseque
        bw.put(1, 1)                               # preview div8 16x8
        bw.put(1, 1).u32(DIST_PREV8, 2, 3).put(0, 3).u32(DIST_PREV8, 2, 7)
        bw.put(1, 1)                               # animation 10/1
        bw.u32(DIST_TPS_NUM, 2, 9).u32(DIST_TPS_DEN, 0)
        bw.u32(DIST_LOOPS, 1, 2).put(0, 1)         # loops=2, pas timecode
    head_case('head_orient_intrinsic_preview_anim', b_orient,
              'orientation 6, intrinseque 32x24, preview 64x32, anim 10/1 loops 2')
    def b_timecode(bw):
        size_bits(bw, 17, 13)
        bw.put(0, 1).put(1, 1).put(0, 3).put(0, 1).put(0, 1).put(1, 1)
        bw.u32(DIST_TPS_NUM, 3, 29999).u32(DIST_TPS_DEN, 1)
        bw.u32(DIST_LOOPS, 2, 3).put(1, 1)         # 30000/1001, loops 3, tc
    head_case('head_anim_timecodes', b_timecode, 'anim 30000/1001 loops 3 timecodes')
    def b_huge(bw):
        size_bits(bw, 300000, 10)
        bw.put(1, 1)                               # all_default
    head_case('head_huge_dims', b_huge, '300000x10 : NEEDS_L10 signale, pas refuse')
    def b_ratio(bw):
        bw.put(0, 1).u32(DIST_SIZE, 0, 89).put(5, 3)  # h=90 ratio 16:9
        bw.put(1, 1)
    head_case('head_ratio_16_9', b_ratio, 'h=90 ratio 16:9 -> w=160')
    def b_preview_raw(bw):
        size_bits(bw, 64, 48)
        bw.put(0, 1).put(1, 1).put(0, 3).put(0, 1).put(1, 1)
        bw.put(0, 1).u32(DIST_PREV, 1, 0).put(0, 3).u32(DIST_PREV, 0, 63)
        bw.put(0, 1)                               # pas d'animation
    head_case('head_preview_raw', b_preview_raw, 'preview brut 64x65')

    with open(os.path.join(CORPUS, 'manifest.json'), 'w') as fh:
        json.dump(manifest, fh, indent=1, sort_keys=True)
    n = len(manifest['files'])
    print(f'corpus : {n} fichiers, manifest.json ecrit')
    return manifest

# =====================================================================
# Harnais ASM : shim SysV -> Win64 pour execution Linux sous pages guard,
# + harnais win64 PE (assemblage NASM win64 + lien mingw, execute si wine).
# Les sources ASM du harnais sont generees ici pour ne pas multiplier les
# fichiers du chantier ; jxl_container.inc est la seule source livree.
# =====================================================================
SHIM_ASM = r'''
BITS 64
default rel
global JxlExtractSysV
global JxlCopySysV
global JxlIsJxlSysV
global JxlContainerExtract
global JxlContainerCopy
global JxlContainerIsJxl
section .text
%include "jxl_container.inc"
; SysV (rdi,rsi,rdx) -> Win64 (rcx,rdx,r8), sentinelles callee-saved :
; retour eax = code | 0x100 si un registre preserve a ete ecrase.
JxlExtractSysV:
    push rbx
    push r12
    push r13
    push r14
    push r15
    push rdi
    push rsi
    mov r8,rdx
    mov rdx,rsi
    mov rcx,rdi
    mov rbx,0x1122334455667788
    mov r12,0x2233445566778899
    mov r13,0x33445566778899AA
    mov r14,0x445566778899AABB
    mov r15,0x5566778899AABBCC
    mov rdi,0x66778899AABBCCDD
    mov rsi,0x778899AABBCCDDEE
    call JxlContainerExtract
    mov r10,0x1122334455667788
    cmp rbx,r10
    jne .clobbered
    mov r10,0x2233445566778899
    cmp r12,r10
    jne .clobbered
    mov r10,0x33445566778899AA
    cmp r13,r10
    jne .clobbered
    mov r10,0x445566778899AABB
    cmp r14,r10
    jne .clobbered
    mov r10,0x5566778899AABBCC
    cmp r15,r10
    jne .clobbered
    mov r10,0x66778899AABBCCDD
    cmp rdi,r10
    jne .clobbered
    mov r10,0x778899AABBCCDDEE
    cmp rsi,r10
    jne .clobbered
    jmp .done
.clobbered:
    or eax,0x100
.done:
    pop rsi
    pop rdi
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    ret
; SysV (rdi=buf,rsi=out,rdx=dst,rcx=cap) -> Win64 (rcx,rdx,r8,r9)
JxlCopySysV:
    mov r9,rcx
    mov r8,rdx
    mov rdx,rsi
    mov rcx,rdi
    jmp JxlContainerCopy
JxlIsJxlSysV:
    mov rdx,rsi
    mov rcx,rdi
    jmp JxlContainerIsJxl
'''


def guard_buffer(data):
    """Copie data de facon a ce qu'elle se termine exactement sur une
    page PROT_NONE : toute lecture/ecriture hors bornes = SIGSEGV.
    Retourne (adresse, mmap a garder vivant)."""
    page = mmap.PAGESIZE
    total = ((len(data) + page - 1) // page + 1) * page
    mm = mmap.mmap(-1, total, prot=mmap.PROT_READ | mmap.PROT_WRITE)
    base = ctypes.addressof(ctypes.c_char.from_buffer(mm))
    libc = ctypes.CDLL('libc.so.6', use_errno=True)
    libc.mprotect.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_int]
    libc.mprotect.restype = ctypes.c_int
    if libc.mprotect(base + total - page, page, 0) != 0:  # PROT_NONE
        raise OSError('mprotect guard')
    addr = base + total - page - len(data)
    ctypes.memmove(addr, data, len(data))
    return addr, mm


def build_shim(work):
    src = os.path.join(work, 'harness_jxl_shim.asm')
    with open(src, 'w') as fh:
        fh.write(SHIM_ASM)
    obj = os.path.join(work, 'harness_jxl_shim.o')
    so = os.path.join(work, 'harness_jxl.so')
    r = run(['nasm', '-f', 'elf64', '-i', ROOT + '/', src, '-o', obj])
    assert r.returncode == 0, r.stderr
    r = run(['ld', '-shared', obj, '-o', so])
    assert r.returncode == 0, r.stderr
    lib = ctypes.CDLL(so)
    for fn in ('JxlExtractSysV', 'JxlCopySysV', 'JxlIsJxlSysV'):
        f = getattr(lib, fn)
        f.restype = ctypes.c_int
        f.argtypes = [ctypes.c_void_p, ctypes.c_uint64,
                      ctypes.c_void_p, ctypes.c_uint64]
    return lib


def asm_extract(lib, data):
    """Extract sous guard (entree + struct), copie reassemblee sous guard.
    -> (code, dict struct, codestream reassemble ou None)."""
    in_addr, in_mm = guard_buffer(data)
    out_addr, out_mm = guard_buffer(bytes(STRUCT_SIZE))
    code = lib.JxlExtractSysV(in_addr, len(data), out_addr, 0)
    raw = ctypes.string_at(out_addr, STRUCT_SIZE)
    q = lambda off: struct.unpack_from('<Q', raw, off)[0]
    d = lambda off: struct.unpack_from('<I', raw, off)[0]
    st = dict(cs_len=q(0), cs_ptr=q(8), width=d(16), height=d(20),
              intr_w=d(24), intr_h=d(28), prev_w=d(32), prev_h=d(36),
              flags=d(40), level=d(44), orientation=d(48), tps_num=d(52),
              tps_den=d(56), num_loops=d(60), n_segments=d(64),
              n_boxes=d(68), n_brob=d(72), n_jxlp=d(76),
              first_cs_off=q(80), hdr_bits=q(88), box_mask=q(96),
              brob_inner=d(104), error_off=q(112),
              segments=[(q(128 + i * 16), q(128 + i * 16 + 8))
                        for i in range(min(d(64), MAX_SEGMENTS))])
    st['cs_ptr_off'] = (st['cs_ptr'] - in_addr) if st['cs_ptr'] else None
    cs = None
    if code == 0:
        # cap insuffisant d'un octet : refus 2, rien ecrit (verifie par 0xA5)
        if st['cs_len'] > 0:
            dst_addr, dst_mm = guard_buffer(b'\xa5' * st['cs_len'])
            rc = lib.JxlCopySysV(in_addr, out_addr, dst_addr,
                                 st['cs_len'] - 1)
            assert rc == 2, f'copy cap-1 rc={rc}'
            assert ctypes.string_at(dst_addr, st['cs_len']) == \
                b'\xa5' * st['cs_len'], 'copy cap-1 a ecrit'
        dst_addr, dst_mm = guard_buffer(bytes(st['cs_len']))
        rc = lib.JxlCopySysV(in_addr, out_addr, dst_addr, st['cs_len'])
        assert rc == 0, f'copy rc={rc}'
        cs = ctypes.string_at(dst_addr, st['cs_len'])
    return code, st, cs


COMPARE_FIELDS = ('cs_len', 'cs_ptr_off', 'width', 'height', 'intr_w',
                  'intr_h', 'prev_w', 'prev_h', 'flags', 'level',
                  'orientation', 'tps_num', 'tps_den', 'num_loops',
                  'n_segments', 'n_boxes', 'n_brob', 'n_jxlp',
                  'first_cs_off', 'hdr_bits', 'box_mask', 'brob_inner',
                  'error_off', 'segments')


def check_one(lib, data, label):
    """ASM vs reference Python : code, tous les champs, reassemblage."""
    try:
        ref = ref_parse(data)
        ref_code = 0
    except RefError as e:
        ref, ref_code = e.partial, e.code
    code, st, cs = asm_extract(lib, data)
    assert not (code & 0x100), f'{label}: registre callee-saved ecrase'
    assert code == ref_code, f'{label}: ASM code {code} != ref {ref_code}'
    for field in COMPARE_FIELDS:
        assert st[field] == ref[field], \
            f"{label}: champ {field} ASM {st[field]} != ref {ref[field]}"
    if code == 0:
        expect_cs = b''.join(data[o:o + l] for o, l in ref['segments'])
        assert cs == expect_cs, f'{label}: reassemblage different'
        assert cs[:2] == b'\xff\x0a'
    # IsJxl coherent avec la tete
    in_addr, _mm = guard_buffer(data[:32])
    isjxl = lib.JxlIsJxlSysV(in_addr, min(len(data), 32), 0, 0)
    expect = 1 if data[:2] == b'\xff\x0a' else \
        (2 if data[:12] == SIG else 0)
    assert isjxl == expect, f'{label}: IsJxl {isjxl} != {expect}'
    return code


def fuzz(lib, seeds, rounds=4000, seed=20261225):
    rnd = random.Random(seed)
    codes = {}
    for i in range(rounds):
        data = bytearray(rnd.choice(seeds))
        mode = rnd.randrange(5)
        if mode == 0 and data:                    # troncature
            data = data[:rnd.randrange(len(data) + 1)]
        elif mode == 1:                           # flips d'octets
            for _ in range(rnd.randrange(1, 9)):
                if data:
                    data[rnd.randrange(len(data))] = rnd.randrange(256)
        elif mode == 2:                           # champs taille/type boxes
            for _ in range(rnd.randrange(1, 5)):
                if len(data) >= 8:
                    off = rnd.randrange(len(data) - 7)
                    data[off:off + 4] = struct.pack(
                        '>I', rnd.choice([0, 1, 4, 8, 12, 20, 9999,
                                          0xFFFFFFFF, rnd.randrange(2**32)]))
        elif mode == 3:                           # insertion/suppression
            if data:
                off = rnd.randrange(len(data))
                if rnd.random() < 0.5:
                    del data[off:off + rnd.randrange(1, 40)]
                else:
                    data[off:off] = bytes(rnd.randrange(256)
                                           for _ in range(rnd.randrange(40)))
        else:                                     # garbage pur
            data = bytearray(rnd.randrange(256)
                             for _ in range(rnd.randrange(0, 200)))
            if rnd.random() < 0.5 and len(data) >= 12:
                data[:12] = SIG
            if rnd.random() < 0.3 and len(data) >= 2:
                data[:2] = b'\xff\x0a'
        code = check_one(lib, bytes(data), f'fuzz#{i} mode{mode}')
        codes[code] = codes.get(code, 0) + 1
    # toutes les troncatures des graines, octet par octet
    trunc = 0
    for s in seeds:
        for cut in range(len(s) + 1):
            check_one(lib, s[:cut], f'trunc {cut}/{len(s)}')
            trunc += 1
    print(f'fuzz : {rounds} mutations + {trunc} troncatures, '
          f'codes {dict(sorted(codes.items()))}, aucun crash (guard)')
    return codes


def win64_harness(work, cs_small):
    """Harnais Win64 reel : NASM -f win64 + lien PE mingw (kernel32).
    Vecteurs embarques : nu OK, conteneur jxlp en 3 pieces + copy,
    index jxlp faux -> code 3. Exit code = nombre d'echecs.
    Execute seulement si wine est present ; sinon preuve = assemblage
    et lien, execution a faire sur le PC Windows de Jerome."""
    def db(data):
        return ','.join(str(b) for b in data)
    cont = (SIG + ftyp() + jxlp(0, cs_small[:1]) + jxlp(1, cs_small[1:5]) +
            jxlp(2, cs_small[5:], last=True))
    bad = SIG + ftyp() + jxlp(1, cs_small, last=True)
    src = f'''
BITS 64
default rel
global _start
extern ExitProcess
section .data
align 8
naked: db {db(cs_small)}
naked_len equ $-naked
cont: db {db(cont)}
cont_len equ $-cont
bad: db {db(bad)}
bad_len equ $-bad
section .bss
alignb 8
outbuf resb 1152
dstbuf resb 4096
section .text
%include "jxl_container.inc"
_start:
    sub rsp,40                  ; shadow space Win64 + alignement
    xor ebx,ebx                 ; echecs
    lea rcx,[naked]
    mov edx,naked_len
    lea r8,[outbuf]
    call JxlContainerExtract
    test eax,eax
    jz .t1ok
    inc ebx
.t1ok:
    cmp dword [outbuf+16],1     ; width 1x1
    je .t2ok
    inc ebx
.t2ok:
    lea rcx,[cont]
    mov edx,cont_len
    lea r8,[outbuf]
    call JxlContainerExtract
    test eax,eax
    jz .t3ok
    inc ebx
.t3ok:
    cmp dword [outbuf+64],3     ; 3 segments jxlp
    je .t4ok
    inc ebx
.t4ok:
    lea rcx,[cont]
    lea rdx,[outbuf]
    lea r8,[dstbuf]
    mov r9,4096
    call JxlContainerCopy
    test eax,eax
    jz .t5ok
    inc ebx
.t5ok:
    lea rsi,[naked]
    lea rdi,[dstbuf]
    mov ecx,naked_len
    repe cmpsb
    je .t6ok
    inc ebx
.t6ok:
    lea rcx,[bad]
    mov edx,bad_len
    lea r8,[outbuf]
    call JxlContainerExtract
    cmp eax,3                   ; index jxlp hors sequence
    je .t7ok
    inc ebx
.t7ok:
    mov ecx,ebx
    call ExitProcess
'''
    asm = os.path.join(work, 'harness_jxl_win64.asm')
    with open(asm, 'w') as fh:
        fh.write(src)
    obj = os.path.join(work, 'harness_jxl_win64.obj')
    exe = os.path.join(work, 'harness_jxl_win64.exe')
    r = run(['nasm', '-f', 'win64', '-i', ROOT + '/', asm, '-o', obj])
    assert r.returncode == 0, f'nasm win64: {r.stderr}'
    r = run(['x86_64-w64-mingw32-ld', '-e', '_start', obj,
             '-o', exe, '-lkernel32'])
    assert r.returncode == 0, f'lien PE: {r.stderr}'
    print(f'win64 : NASM -f win64 + lien PE OK, exe {os.path.getsize(exe)} o')
    wine = run(['which', 'wine64']).stdout.strip() or \
        run(['which', 'wine']).stdout.strip()
    if wine:
        r = subprocess.run([wine, exe], capture_output=True, timeout=60)
        print(f'win64 : execution wine, exit={r.returncode} (0 attendu)')
        assert r.returncode == 0
    else:
        print('win64 : wine absent, exe non execute ici '
              '(a lancer sur Windows, exit 0 attendu)')


def selftest(fuzz_rounds=4000):
    manifest = json.load(open(os.path.join(CORPUS, 'manifest.json')))
    work = os.path.join(CORPUS, '_work')
    os.makedirs(work, exist_ok=True)
    lib = build_shim(work)
    seeds = []
    checked = 0
    for name, entry in sorted(manifest['files'].items()):
        data = open(os.path.join(CORPUS, name), 'rb').read()
        code = check_one(lib, data, name)
        assert code == entry['expect_code'], name
        checked += 1
        if name in ('ll_rgb_64x48.jxl', 'cont_jxlp_meta_between.jxl',
                    'anim_rgb_32x32_4f.jxl', 'cont_meta_jxlc.jxl'):
            seeds.append(data)
    print(f'corpus : {checked} fichiers ASM == reference Python '
          f'(code, champs, segments, reassemblage, guard)')
    # arguments nuls
    out_addr, _mm = guard_buffer(bytes(STRUCT_SIZE))
    assert lib.JxlExtractSysV(0, 10, out_addr, 0) == 7
    in_addr, _mm2 = guard_buffer(b'\xff\x0a\x00')
    assert lib.JxlExtractSysV(in_addr, 3, 0, 0) == 7
    print('arguments nuls : code 7')
    fuzz(lib, seeds, rounds=fuzz_rounds)
    cs_small = open(os.path.join(CORPUS, 'll_rgb_1x1.jxl'), 'rb').read()
    win64_harness(work, cs_small)
    print('SELFTEST OK')


def sample(path):
    data = open(path, 'rb').read()
    print(f'{path} : {len(data)} o, sha256 {sha(data)}')
    try:
        ref = ref_parse(data)
        code = 0
    except RefError as e:
        ref, code = e.partial, e.code
    print(f'extract code={code} {ref}')
    bgra = ffmpeg_ref_bgra(path)
    if bgra:
        print(f'ffmpeg BGRA premiere frame : {len(bgra)} o '
              f'({ref["width"]}x{ref["height"]}x4='
              f'{ref["width"] * ref["height"] * 4}), sha256 {sha(bgra)}, '
              f'alpha min={min(bgra[3::4])} max={max(bgra[3::4])}')
    else:
        print('ffmpeg : pas de reference BGRA')


def main(argv):
    if '--mae' in argv:
        i = argv.index('--mae')
        a = open(argv[i + 1], 'rb').read()
        b = open(argv[i + 2], 'rb').read()
        m = mae(a, b)
        if m is None:
            print(f'tailles differentes ou vides : {len(a)} vs {len(b)}')
            return 1
        print(f'MAE={m[0]:.6f}/255 max={m[1]} octets differents='
              f'{m[2]}/{len(a)}')
        return 0
    if '--sample' in argv:
        i = argv.index('--sample')
        path = argv[i + 1] if i + 1 < len(argv) else os.path.expanduser(
            '~/workspace/user/files/sample.jxl')
        sample(path)
        return 0
    if '--selftest' in argv:
        rounds = 4000
        if '--fuzz' in argv:
            rounds = int(argv[argv.index('--fuzz') + 1])
        selftest(rounds)
        return 0
    generate()
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
