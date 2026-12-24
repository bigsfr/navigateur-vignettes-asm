#!/usr/bin/env python3
"""GRA Pi/JAST v39 : reference Python (spec mooncore/SuperSakura)
contre le PiDecode assembleur reel extrait de main.asm.

Couvre : les 5 nouveaux fichiers de Jerome + SB_009 reference,
dimensions variees (32x25, 128x32, 160x56, 480x296), palette
16 couleurs (nibble bas 0x0/0xF/duplique selon fichier), extension
256 couleurs (profondeur 8, palette 768 o, delta 8 bits, table
256x256), petites dimensions (w=1, 1x1...), repetitions loc0..4,
flux hostiles/mutes/troncatures (fuzz deterministe, canaris).

Le harnais extrait PiDecode de main.asm (entre "PiDecode:" et
"; AllocPixels"), l'assemble en elf64 et l'appelle via un wrapper
SysV->Win64. Aucun exe Windows produit.
Preuves PNG ecrites dans tests/gra/preuves/ (rendu depuis les
indices produits par l'assembleur, compare pixel-exact a la
reference ; planche de controle incluse).

Usage : python3 tests/gra/test_gra_v39.py
"""
import collections
import ctypes
import hashlib
import os
import random
import subprocess
import sys
import tempfile

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
PROJ = os.path.dirname(os.path.dirname(HERE))
# Corpus externe optionnel : NAV_CORPUS pointe le dossier des
# fichiers de reference (defaut relatif : tests/corpus-local).
ROOT = os.environ.get('NAV_WORKSPACE', os.path.join(os.path.dirname(os.path.abspath(__file__)), 'corpus-local'))
FILES = ['MARU1.GRA', 'SB_001.GRA', 'MS_CUR.GRA', 'M_DAT.GRA',
         'ST08.GRA', 'SB_009.GRA']

# ---------------------------------------------------------------- reference
def parse_gra(data):
    """En-tete Pi tel que l'assembleur le lit. Retourne dict ou None."""
    scan = min(len(data), 0x170)
    try:
        i = data.index(0x1A, 0, scan)
    except ValueError:
        return None
    j = i + 1
    while j < len(data) and data[j] != 0:
        j += 1
    hdr = j
    if hdr + 11 > len(data):
        return None
    depth = data[hdr + 4]
    if depth == 8:
        colors = 256
    elif depth in (4, 0xFF):
        colors = 16
    else:
        return None
    spec = int.from_bytes(data[hdr + 9:hdr + 11], 'big')
    off = hdr + 11 + spec
    if off + 4 > len(data):
        return None
    w = int.from_bytes(data[off:off + 2], 'big')
    h = int.from_bytes(data[off + 2:off + 4], 'big')
    if not (1 <= w <= 8192 and 1 <= h <= 8192):
        return None
    pal_off = off + 4
    stream_off = pal_off + colors * 3
    if stream_off >= len(data):
        return None
    return dict(hdr=hdr, mode=data[hdr + 1],
                aspect=(data[hdr + 2], data[hdr + 3]), depth=depth,
                sig=data[hdr + 5:hdr + 9], spec=spec, w=w, h=h,
                colors=colors, pal=data[pal_off:stream_off],
                stream=data[stream_off:], stream_off=stream_off)


def ref_decode(stream, w, h, colors):
    """Decodeur Pi de reference, d'apres la specification publiee
    (delta + move-to-front, repetitions loc0..4, longueur en paires).
    Gardes identiques a l'assembleur : bits 0 au-dela du flux,
    longueur bornee a la sortie, gamma borne a 24, ofs borne [1,pos]
    (loc3 w=1). Retourne (indices bytes, bits consommes)."""
    total = w * h
    bitpos = [0]

    def bit():
        p = bitpos[0]
        bitpos[0] += 1
        byte = stream[p // 8] if p // 8 < len(stream) else 0
        return (byte >> (7 - p % 8)) & 1

    def bits(n):
        v = 0
        for _ in range(n):
            v = (v << 1) | bit()
        return v

    dt = [[(a + colors - b) % colors for b in range(colors)]
          for a in range(colors)]
    out = bytearray()
    state = {'prev': 0, 'lasttype': 255, 'mode': 1}

    def delta():
        if len(out) >= total:
            return
        if bit():
            idx = bit()
        elif not bit():
            idx = bit() + 2
        elif not bit():
            idx = bits(2) + 4
        elif colors == 16:
            idx = bits(3) + 8
        elif not bit():
            idx = bits(3) + 8
        elif not bit():
            idx = bits(4) + 16
        elif not bit():
            idx = bits(5) + 32
        elif not bit():
            idx = bits(6) + 64
        else:
            idx = bits(7) + 128
        row = dt[state['prev']]
        val = row[idx]
        row.pop(idx)
        row.insert(0, val)
        out.append(val)
        state['prev'] = val

    def repetition(minus):
        t = (bit() << 1) | bit()
        if t == 3:
            t = bit() + 3
        if t == state['lasttype']:
            state['mode'] = 0
            if out:
                state['prev'] = out[-1]
            return
        state['lasttype'] = t
        gamma = 0
        while bit():
            gamma += 1
            if gamma >= 24:
                break
        length = min(((1 << gamma) + bits(gamma) - minus) * 2,
                     total - len(out))
        if length <= 0:
            return
        if t == 0:
            ofs = 4 if len(out) >= 4 and out[-1] != out[-2] else 2
        else:
            ofs = {1: w, 2: 2 * w, 3: w - 1, 4: w + 1}[t]
            if ofs > len(out):
                filln = min(ofs - len(out), length)
                a, c = out[0], out[1]
                if t >= 3:
                    a, c = c, a
                for k in range(filln):
                    out.append(a if k % 2 == 0 else c)
                length -= filln
                if length <= 0:
                    return
        ofs = max(1, min(ofs, len(out))) if out else 1
        for _ in range(length):
            out.append(out[-ofs])

    delta()
    delta()
    repetition(1)
    guard = total * 4 + 10000
    while len(out) < total:
        guard -= 1
        assert guard > 0, 'garde reference depassee'
        if state['mode']:
            repetition(0)
        else:
            delta()
            delta()
            if bit() == 0:
                state['mode'] = 1
                state['lasttype'] = 255
    return bytes(out), bitpos[0]


def render(indices, w, h, pal):
    def exp(v):
        return (v & 0xF0) | (v >> 4)
    img = Image.new('RGB', (w, h))
    px = img.load()
    for y in range(h):
        for x in range(w):
            idx = indices[y * w + x]
            px[x, y] = (exp(pal[idx * 3]), exp(pal[idx * 3 + 1]),
                        exp(pal[idx * 3 + 2]))
    return img

# ---------------------------------------------------------------- encodeur
class BitWriter:
    def __init__(self):
        self.bits = []

    def put(self, value, n):
        for k in range(n - 1, -1, -1):
            self.bits.append((value >> k) & 1)

    def putstr(self, s):
        for ch in s:
            self.bits.append(int(ch))

    def bytes(self):
        b = bytearray()
        for i in range(0, len(self.bits), 8):
            chunk = self.bits[i:i + 8]
            chunk += [0] * (8 - len(chunk))
            v = 0
            for bit in chunk:
                v = (v << 1) | bit
            b.append(v)
        return bytes(b)


DELTA_RANGES_16 = [(0, '1', 1), (2, '00', 1), (4, '010', 2),
                   (8, '011', 3)]
DELTA_RANGES_256 = [(0, '1', 1), (2, '00', 1), (4, '010', 2),
                    (8, '0110', 3), (16, '01110', 4), (32, '011110', 5),
                    (64, '0111110', 6), (128, '0111111', 7)]


def encode_delta_only(indices, colors):
    """Flux Pi valide n'utilisant que des codes delta (repetition
    loc0 de longueur 0 puis terminateur, paires de delta)."""
    ranges = DELTA_RANGES_16 if colors == 16 else DELTA_RANGES_256
    dt = [[(a + colors - b) % colors for b in range(colors)]
          for a in range(colors)]
    bw = BitWriter()
    prev = 0
    pos = 0
    total = len(indices)

    def emit_delta():
        nonlocal prev, pos
        if pos >= total:
            return
        val = indices[pos]
        row = dt[prev]
        idx = row.index(val)
        for base, prefix, n in reversed(ranges):
            if idx >= base:
                bw.putstr(prefix)
                bw.put(idx - base, n)
                break
        row.pop(idx)
        row.insert(0, val)
        prev = val
        pos += 1

    emit_delta()
    emit_delta()
    bw.putstr('00')   # repetition loc0
    bw.putstr('0')    # longueur (1-1)*2 = 0 (premiere repetition)
    bw.putstr('00')   # terminateur loc0 -> mode delta
    while pos < total:
        emit_delta()
        emit_delta()
        bw.putstr('1')  # encore des deltas
    return bw.bytes()

# ---------------------------------------------------------------- harnais asm
def build_harness(tmp):
    src = open(os.path.join(PROJ, 'main.asm')).read()
    start = src.index('\nPiDecode:\n') + 1
    end = src.index('\n; AllocPixels', start)
    asm = ('BITS 64\ndefault rel\nglobal PiDecode\nsection .text\n'
           + src[start:end]
           + '\nsection .note.GNU-stack noalloc noexec nowrite progbits\n')
    wrap = """BITS 64
default rel
global PiDecodeSysV
extern PiDecode
section .text
; SysV rdi=flux rsi=len rdx=w rcx=h r8=out r9=couleurs [rsp+8]=table
PiDecodeSysV:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov rax,[rbp+16]
    mov [rsp+48],rax
    mov [rsp+40],r9
    mov [rsp+32],r8
    mov r9,rcx
    mov r8,rdx
    mov rdx,rsi
    mov rcx,rdi
    call PiDecode wrt ..plt
    leave
    ret
section .note.GNU-stack noalloc noexec nowrite progbits
"""
    for name, text in (('pi', asm), ('wrap', wrap)):
        with open(os.path.join(tmp, name + '.asm'), 'w') as f:
            f.write(text)
        subprocess.check_call(
            ['nasm', '-f', 'elf64', os.path.join(tmp, name + '.asm'),
             '-o', os.path.join(tmp, name + '.o')])
    so = os.path.join(tmp, 'pi.so')
    subprocess.check_call(['gcc', '-shared', '-fPIC',
                           os.path.join(tmp, 'pi.o'),
                           os.path.join(tmp, 'wrap.o'), '-o', so])
    lib = ctypes.CDLL(so)
    fn = lib.PiDecodeSysV
    fn.restype = ctypes.c_int
    fn.argtypes = [ctypes.c_void_p, ctypes.c_long, ctypes.c_long,
                   ctypes.c_long, ctypes.c_void_p, ctypes.c_long,
                   ctypes.c_void_p]
    return fn


CANARY = 64


def asm_decode(fn, stream, w, h, colors):
    total = w * h
    sbuf = ctypes.create_string_buffer(stream, max(1, len(stream)))
    out = ctypes.create_string_buffer(total + CANARY)
    ctypes.memset(out, 0xA5, total + CANARY)
    table = ctypes.create_string_buffer(colors * colors + CANARY)
    ctypes.memset(table, 0xA5, colors * colors + CANARY)
    ret = fn(sbuf, len(stream), w, h, out, colors, table)
    assert out.raw[total:] == b'\xa5' * CANARY, 'canari sortie ecrase'
    assert table.raw[colors * colors:] == b'\xa5' * CANARY, \
        'canari table ecrase'
    return ret, out.raw[:total]


_libc = ctypes.CDLL(None, use_errno=True)
_libc.mmap.restype = ctypes.c_void_p
_libc.mmap.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_int,
                       ctypes.c_int, ctypes.c_int, ctypes.c_long]


def _guard_alloc(n):
    """Buffer de n octets se terminant exactement sur une page
    PROT_NONE : tout acces hors bornes en avant segfaulte."""
    page = 4096
    pages = max(1, (n + page - 1) // page)
    size = (pages + 1) * page
    base = _libc.mmap(None, size, 3, 0x22, -1, 0)  # RW, PRIVATE|ANON
    assert base not in (None, ctypes.c_void_p(-1).value), 'mmap'
    assert _libc.mprotect(ctypes.c_void_p(base + pages * page),
                          page, 0) == 0, 'mprotect'
    return base, size, base + pages * page - n


def asm_decode_guard(fn, stream, w, h, colors):
    total = w * h
    allocs = []
    try:
        sb, ss, sptr = _guard_alloc(max(1, len(stream)))
        allocs.append((sb, ss))
        if stream:
            ctypes.memmove(sptr, stream, len(stream))
        ob, osz, optr = _guard_alloc(total)
        allocs.append((ob, osz))
        tb, tsz, tptr = _guard_alloc(colors * colors)
        allocs.append((tb, tsz))
        ret = fn(ctypes.c_void_p(sptr), len(stream), w, h,
                 ctypes.c_void_p(optr), colors, ctypes.c_void_p(tptr))
        return ret, ctypes.string_at(optr, total)
    finally:
        for base, size in allocs:
            _libc.munmap(ctypes.c_void_p(base), size)

# ---------------------------------------------------------------- tests
def check_static():
    src = open(os.path.join(PROJ, 'main.asm')).read()
    gra = src[src.index('\n.gra:\n'):src.index('\n.ti:\n')]
    assert 'mov rdx,[rbp-144]' in gra, 'taille VirtualAlloc != total+table'
    assert 'mov rdx,rax\n    mov r8,MEM_COMMIT' not in gra, \
        'regression v32 : VirtualAlloc(1) toujours present'
    assert 'cmp eax,8' in gra and 'mov qword [rbp-160],256' in gra
    assert 'lea rcx,[rcx+rcx*2]' in gra, 'palette couleurs*3 absent'
    assert 'mov [rsp+40],rax' in gra and 'mov [rsp+48],rax' in gra
    assert '0x5453414A' in src and '.gra_sig1a:' in src, \
        'scan JAST offset variable absent'
    fmt = open(os.path.join(PROJ, 'formats.inc')).read()
    assert 'db "pi",0\n    db "N"' in fmt, 'route .pi != N'
    print('statique appelant .gra : OK (alloc total+couleurs^2, '
          'palette couleurs*3, .pi route N, JAST offset variable)')


def main():
    check_static()
    tmp = tempfile.mkdtemp(prefix='gra_v39_')
    fn = build_harness(tmp)
    preuves = os.path.join(HERE, 'preuves')
    os.makedirs(preuves, exist_ok=True)
    planche = []

    for name in FILES:
        path = os.path.join(ROOT, 'user/files', name)
        data = open(path, 'rb').read()
        info = parse_gra(data)
        assert info, name
        ref_idx, bits_used = ref_decode(info['stream'], info['w'],
                                         info['h'], info['colors'])
        ret, asm_idx = asm_decode(fn, info['stream'], info['w'],
                                   info['h'], info['colors'])
        assert ret == 1 and asm_idx == ref_idx, name
        img_asm = render(asm_idx, info['w'], info['h'], info['pal'])
        img_ref = render(ref_idx, info['w'], info['h'], info['pal'])
        assert img_asm.tobytes() == img_ref.tobytes(), name
        out_png = os.path.join(preuves, name.replace('.GRA', '.png'))
        img_asm.save(out_png)
        # Dernier pixel atteint avant la fin du flux : l'encodeur
        # laisse <16 bits de bourrage/terminaison, puis 4 octets 00.
        trailing = data[info['stream_off'] + (bits_used + 7) // 8:]
        slack_bits = (len(info['stream']) - 4) * 8 - bits_used
        cols = collections.Counter(img_asm.getdata())
        print(f"{name}: {info['w']}x{info['h']} hdr@{info['hdr']} "
              f"mode={info['mode']} aspect={info['aspect']} "
              f"depth={info['depth']} sig={info['sig']!r} "
              f"spec={info['spec']} flux={len(info['stream'])}o "
              f"bits={bits_used} reste={trailing.hex() or '-'} "
              f"bourrage={slack_bits}bits "
              f"indices={sorted(set(asm_idx))} "
              f"rgb_uniques={len(cols)} "
              f"sha_idx={hashlib.sha256(asm_idx).hexdigest()[:16]} "
              f"sha_rgb={hashlib.sha256(img_asm.tobytes()).hexdigest()[:16]} "
              f"asm==ref OK -> preuves/{os.path.basename(out_png)}")
        assert data[-4:] == b'\x00\x00\x00\x00', (name, data[-4:])
        assert 0 <= slack_bits < 16, (name, slack_bits)
        scale = max(1, 320 // info['w']) if info['w'] < 320 else 1
        thumb = img_asm.resize((info['w'] * scale, info['h'] * scale),
                               Image.NEAREST) if scale > 1 else \
            img_asm.resize((320, info['h'] * 320 // info['w']),
                           Image.NEAREST)
        planche.append((name, thumb))

    # SB_009 contre la preuve PNG historique
    hist = os.path.join(ROOT, 'your_files/SB_009-gra-preuve.png')
    if os.path.exists(hist):
        a = Image.open(os.path.join(preuves, 'SB_009.png')).convert('RGB')
        b = Image.open(hist).convert('RGB')
        print(f"SB_009 vs preuve historique {b.size}: "
              f"identique={a.size == b.size and a.tobytes() == b.tobytes()}")

    # planche de controle
    pw = max(t.width for _, t in planche) + 8
    ph = sum(t.height + 18 for _, t in planche) + 8
    sheet = Image.new('RGB', (pw, ph), (255, 255, 255))
    draw = ImageDraw.Draw(sheet)
    y = 4
    for name, t in planche:
        draw.text((4, y), name, fill=(0, 0, 0))
        sheet.paste(t, (4, y + 14))
        y += t.height + 18
    sheet.save(os.path.join(preuves, 'planche.png'))
    print('planche : preuves/planche.png', sheet.size)

    rng = random.Random(20261224)

    # synthétique delta-seul : 16 et 256 couleurs, petites dimensions
    cases = []
    for colors in (16, 256):
        for (w, h) in [(1, 1), (1, 2), (2, 1), (1, 17), (17, 1),
                       (3, 3), (32, 25), (37, 23), (64, 37)]:
            idx = bytes(rng.randrange(colors) for _ in range(w * h))
            cases.append((f'delta {colors}c {w}x{h}', idx, w, h, colors))
    # toutes les plages delta 256 (indices de code 0..255)
    seq = [0, 1, 2, 3, 4, 7, 8, 15, 16, 31, 32, 63, 64, 127, 128,
           255, 200, 100, 50, 20, 10, 5, 1, 0] * 8
    dt = [[(a + 256 - b) % 256 for b in range(256)] for a in range(256)]
    idx = bytearray()
    prev = 0
    for code in seq:
        val = dt[prev][code]
        dt[prev].pop(code)
        dt[prev].insert(0, val)
        idx.append(val)
        prev = val
    cases.append(('delta 256c toutes plages 24x8', bytes(idx), 24, 8, 256))
    cases.append(('delta 16c 8192x1',
                  bytes(rng.randrange(16) for _ in range(8192)),
                  8192, 1, 16))
    cases.append(('delta 256c 1x8192',
                  bytes(rng.randrange(256) for _ in range(8192)),
                  1, 8192, 256))
    for label, idx, w, h, colors in cases:
        stream = encode_delta_only(idx, colors)
        ref_idx, _ = ref_decode(stream, w, h, colors)
        assert ref_idx == idx, label + ' (encodeur/reference)'
        ret, asm_idx = asm_decode(fn, stream, w, h, colors)
        assert ret == 1 and asm_idx == idx, label
    print(f'synthetique delta-seul : {len(cases)} cas OK '
          '(16/256 couleurs, 1x1..8192x1, toutes plages delta 256)')

    # en-tete synthetique 256 couleurs + specifique + profondeur ff
    for depth, colors, spec_len in [(8, 256, 0), (8, 256, 5),
                                    (0xFF, 16, 0), (4, 16, 3)]:
        w, h = 40, 30
        idx = bytes(rng.randrange(colors) for _ in range(w * h))
        pal = bytes(rng.randrange(256) for _ in range(colors * 3))
        stream = encode_delta_only(idx, colors)
        data = (b'\x00' * 10 + b'\x1a' + b'\xff' * 4
                + bytes([0, 0, 0, 0, depth]) + b'JAST'
                + spec_len.to_bytes(2, 'big') + b'\x99' * spec_len
                + w.to_bytes(2, 'big') + h.to_bytes(2, 'big')
                + pal + stream + b'\x00\x00\x00\x00')
        info = parse_gra(data)
        assert info and info['colors'] == colors and info['w'] == w
        ret, asm_idx = asm_decode(fn, info['stream'], w, h, colors)
        assert ret == 1 and asm_idx == idx, (depth, spec_len)
    print('en-tetes synthetiques : profondeur 8/ff/4, specifique '
          '0/3/5 octets OK')

    # parametres invalides
    for (w, h, colors) in [(0, 10, 16), (10, 0, 16), (8193, 10, 16),
                           (10, 8193, 16), (10, 10, 0), (10, 10, 2),
                           (10, 10, 15), (10, 10, 17), (10, 10, 255)]:
        total = max(1, min(w, 8192) * min(h, 8192))
        out = ctypes.create_string_buffer(total)
        table = ctypes.create_string_buffer(65536)
        sbuf = ctypes.create_string_buffer(b'\x00' * 16, 16)
        ret = fn(sbuf, 16, w, h, out, colors, table)
        assert ret == 0, (w, h, colors, ret)
    print('parametres invalides : 9 cas rejetes (ret=0)')

    # fuzz flux aleatoires / motifs, asm == reference, canaris
    n_fuzz = 3000
    for i in range(n_fuzz):
        colors = rng.choice([16, 256])
        w = rng.choice([1, 2, 3, 4, 5, 8, 16, 17, 32, 33, 64, 128])
        h = rng.choice([1, 2, 3, 5, 8, 16, 25, 32])
        kind = rng.randrange(4)
        ln = rng.randrange(0, 220)
        if kind == 0:
            stream = bytes(rng.randrange(256) for _ in range(ln))
        elif kind == 1:
            stream = b'\x00' * ln
        elif kind == 2:
            stream = b'\xff' * ln
        else:
            stream = bytes([rng.choice([0, 0xFF, 0xAA, 0x55, 0x80])]
                           * ln)
        ref_idx, _ = ref_decode(stream, w, h, colors)
        ret, asm_idx = asm_decode(fn, stream, w, h, colors)
        assert ret == 1 and asm_idx == ref_idx, (i, w, h, colors, ln)
    print(f'fuzz flux : {n_fuzz} cas asm==reference, canaris intacts')

    # fuzz mutations/troncatures des fichiers reels
    n_mut = 0
    for name in FILES:
        data = open(os.path.join(ROOT, 'user/files', name), 'rb').read()
        info = parse_gra(data)
        stream = info['stream']
        variants = [stream[:k] for k in
                    (0, 1, 2, 5, len(stream) // 3, len(stream) // 2,
                     len(stream) - 1)]
        for _ in range(60):
            s = bytearray(stream)
            for _ in range(rng.randrange(1, 8)):
                s[rng.randrange(len(s))] = rng.randrange(256)
            variants.append(bytes(s))
        for s in variants:
            ref_idx, _ = ref_decode(s, info['w'], info['h'],
                                     info['colors'])
            ret, asm_idx = asm_decode(fn, s, info['w'], info['h'],
                                       info['colors'])
            assert ret == 1 and asm_idx == ref_idx, name
            n_mut += 1
    print(f'fuzz mutations/troncatures reels : {n_mut} cas '
          'asm==reference, canaris intacts')

    # pages de garde PROT_NONE : sortie, table et flux colles a la
    # garde (tout acces en avant hors bornes segfaulterait)
    n_guard = 0
    for name in FILES:
        data = open(os.path.join(ROOT, 'user/files', name), 'rb').read()
        info = parse_gra(data)
        ref_idx, _ = ref_decode(info['stream'], info['w'], info['h'],
                                 info['colors'])
        ret, asm_idx = asm_decode_guard(fn, info['stream'], info['w'],
                                         info['h'], info['colors'])
        assert ret == 1 and asm_idx == ref_idx, name
        n_guard += 1
    for i in range(300):
        colors = rng.choice([16, 256])
        w = rng.choice([1, 2, 3, 7, 16, 33, 64, 128, 480])
        h = rng.choice([1, 2, 5, 16, 32, 64])
        stream = bytes(rng.randrange(256)
                       for _ in range(rng.randrange(0, 400)))
        ref_idx, _ = ref_decode(stream, w, h, colors)
        ret, asm_idx = asm_decode_guard(fn, stream, w, h, colors)
        assert ret == 1 and asm_idx == ref_idx, (i, w, h, colors)
        n_guard += 1
    print(f'pages de garde PROT_NONE : {n_guard} cas '
          '(6 reels + 300 fuzz), aucun acces hors bornes')
    print('TOUT OK')
    return 0


if __name__ == '__main__':
    sys.exit(main())
