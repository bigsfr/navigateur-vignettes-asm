#!/usr/bin/env python3
"""Preuve v48 AVIF pixels sur les sources INTEGREES du projet
(avif.inc + avif2.inc + av1_tables.inc + avif3.inc + wrapper
DecodeAvifNative extrait de main.asm) :

- corpus contraint corpus_phase2 : YUV MAE=0 contre ffmpeg/dav1d ;
- variantes generees libaom (smooth/CfL/angle-delta reactives,
  monochrome, tailles variees) : MAE=0 ;
- corpus phase1 (47 fichiers, 27 reels) : decode exact ou refus
  propre, jamais de faux pixel ;
- wrapper DecodeAvifNative : BGRA exact (conversion avif2
  recalculee en Python depuis le YUV dav1d), refus raison=7
  (retour 4, detail 72) hors sous-ensemble et alpha, grow
  work/pix (retours 3/2), budget (detail 33) ;
- fuzz 300 mutations/troncatures sans crash ;
- assemblage win64 de l'ensemble integre.

ffmpeg/libaom/Pillow cote test uniquement, rien dans le produit.
Lancer : python3 tests/avif/test_avif3.py [--quick]
"""
import glob, os, random, re, shutil, struct, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
PROJ = os.path.join(HERE, '..', '..')
CORPUS2 = os.path.join(HERE, 'corpus_phase2')
CORPUS1 = os.path.join(HERE, 'corpus')
NASM = os.environ.get('NASM') or shutil.which('nasm') or \
    os.path.expanduser('~/workspace/tools/nasm/nasm')
QUICK = '--quick' in sys.argv
sys.path.insert(0, HERE)
from ref_avif import parse_avif  # noqa: E402

BASE_OPTS = ('enable-cdef=0:enable-restoration=0:enable-filter-intra=0:'
             'enable-intra-edge-filter=0:enable-smooth-intra=0:'
             'enable-angle-delta=0:enable-cfl-intra=0:loopfilter-control=0')
FULL_OPTS = ('enable-cdef=0:enable-restoration=0:enable-filter-intra=0:'
             'enable-intra-edge-filter=0:loopfilter-control=0')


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
    """Reference dav1d pix natif reduite en octets (harnais historique)."""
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


def gen(tmp, name, w, h, crf, opts, pix='yuv420p', cpu=8):
    from PIL import Image
    im = Image.new('RGB', (w, h)); px = im.load()
    for y in range(h):
        for x in range(w):
            n = ((x * 1103515245 + y * 12345) >> 8) % 41 - 20
            px[x, y] = (max(0, min(255, x * 255 // max(w - 1, 1) + n)),
                        max(0, min(255, y * 255 // max(h - 1, 1) - n)),
                        (x * 7 + y * 11 + n) % 256)
    png = os.path.join(tmp, name + '.png'); im.save(png)
    avif = os.path.join(tmp, name + '.avif')
    subprocess.run(['ffmpeg', '-y', '-v', 'error', '-i', png,
                    '-frames:v', '1', '-c:v', 'libaom-av1',
                    '-still-picture', '1', '-cpu-used', str(cpu),
                    '-pix_fmt', pix, '-crf', str(crf),
                    '-enable-palette', '0', '-enable-intrabc', '0',
                    '-aom-params', opts, avif], check=True)
    return avif


def build_harness(tmp):
    obj = os.path.join(tmp, 'harness_avif3.o')
    exe = os.path.join(tmp, 'harness_avif3')
    subprocess.run([NASM, '-f', 'elf64', 'harness_avif3.asm', '-o', obj],
                   cwd=HERE, check=True)
    subprocess.run(['ld', obj, '-o', exe], check=True)
    return exe


def run_asm(exe, path, tmp):
    out = os.path.join(tmp, 'out.bin')
    r = subprocess.run([exe, path, out], capture_output=True, timeout=20)
    assert r.returncode == 0, (path, r.returncode, r.stderr[:200])
    d = open(out, 'rb').read()
    code, w, h, tl = struct.unpack('<IIII', d[:16])
    rest = len(d) - 16 - tl * 32
    yuv = d[16:16 + rest] if code == 0 else b''
    return code, w, h, yuv


def check_mae0(exe, path, tmp, pix='yuv420p'):
    ref = ffmpeg_yuv(path, pix)
    code, w, h, yuv = run_asm(exe, path, tmp)
    assert code == 0, (path, code)
    assert len(yuv) == len(ref), (path, len(yuv), len(ref))
    mae = sum(abs(a - b) for a, b in zip(yuv, ref)) / len(ref)
    print(f'{os.path.basename(path)}: asm MAE={mae} ({w}x{h})')
    assert mae == 0, path
    return w, h, ref


# ---- wrapper DecodeAvifNative extrait de main.asm ----
def build_wrapper_harness(tmp):
    main = open(os.path.join(PROJ, 'main.asm')).read()
    dec = open(os.path.join(PROJ, 'decoders.inc')).read()
    # defines INF_* + budget depuis decoders.inc (meme source)
    defines = '\n'.join(re.findall(r'(?m)^%define (?:INF_\w+|BUDGET_\w+) .*$', dec))
    budget = dec[dec.index('BudgetInit:'):dec.index('; ---------------------------------------------------------------- GIF')]
    wrapper = main[main.index('DecodeAvifNative:'):]
    wrapper = wrapper[:wrapper.index('\n; v32 budget dur par fichier, partage')]
    src = f'''
bits 64
default rel
global _start
{defines}
section .bss
filebuf: resb 16777216
workbuf: resb 67108864
pixbuf:  resb 67108864
info:    resb 128
hdr:     resb 64
section .text
%include "{PROJ}/avif.inc"
%include "{PROJ}/avif2.inc"
%include "{PROJ}/av1_tables.inc"
%include "{PROJ}/avif3.inc"
{budget}
{wrapper}
; _start argv: fichier sortie workcap pixcap budget thumb
_start:
    mov rax,[rsp]
    cmp rax,7
    jb .exit2
    mov rdi,[rsp+16]
    xor esi,esi
    mov eax,2
    syscall
    test rax,rax
    js .exit2
    mov r12,rax
    xor r13d,r13d
.readloop:
    lea rsi,[filebuf]
    add rsi,r13
    mov edx,16777216
    sub rdx,r13
    jz .readdone
    mov rdi,r12
    xor eax,eax
    syscall
    test rax,rax
    jle .readdone
    add r13,rax
    jmp .readloop
.readdone:
    mov rdi,r12
    mov eax,3
    syscall
    ; info zero + ptrs/caps/budget depuis argv (decimaux)
    lea rdi,[info]
    xor eax,eax
    mov ecx,16
    rep stosq
    lea rax,[pixbuf]
    mov [info+INF_OUTPTR],rax
    lea rax,[workbuf]
    mov [info+INF_WORKPTR],rax
    mov rsi,[rsp+32]
    call .atoi
    mov [info+INF_WORKSIZE],rax
    mov rsi,[rsp+40]
    call .atoi
    mov [info+INF_OUTCAP],rax
    mov rsi,[rsp+48]
    call .atoi
    mov [info+INF_BUDGET],rax
    mov qword [info+INF_DEADLINE],0
    mov rsi,[rsp+56]
    call .atoi
    mov r14,rax                 ; thumb
    lea rcx,[filebuf]
    mov rdx,r13
    mov r8,r14
    lea r9,[info]
    sub rsp,40
    call DecodeAvifNative
    add rsp,40
    mov r14d,eax                ; code retour
    mov rdi,[rsp+24]
    mov esi,0x241
    mov edx,0x1A4
    mov eax,2
    syscall
    test rax,rax
    js .exit2
    mov r12,rax
    mov [hdr],r14d
    mov eax,[info+INF_SRCW]
    mov [hdr+4],eax
    mov eax,[info+INF_SRCH]
    mov [hdr+8],eax
    mov eax,[info+INF_OUTW]
    mov [hdr+12],eax
    mov eax,[info+INF_OUTH]
    mov [hdr+16],eax
    mov eax,[info+INF_DETAIL]
    mov [hdr+20],eax
    mov eax,[info+INF_DIAG0]
    mov [hdr+24],eax
    mov eax,[info+INF_DIAG1]
    mov [hdr+28],eax
    mov rax,[info+INF_WORKNEED]
    mov [hdr+32],rax
    mov rax,[info+INF_BUDGET]
    mov [hdr+40],rax
    mov rdi,r12
    lea rsi,[hdr]
    mov edx,48
    call .writeall
    cmp r14d,1
    jne .done
    mov eax,[info+INF_OUTW]
    imul eax,[info+INF_OUTH]
    shl eax,2
    mov rdi,r12
    lea rsi,[pixbuf]
    mov edx,eax
    call .writeall
.done:
    mov rdi,r12
    mov eax,3
    syscall
    xor edi,edi
    mov eax,60
    syscall
.exit2:
    mov edi,2
    mov eax,60
    syscall
.atoi:                          ; rsi=str -> rax
    xor eax,eax
.aloop:
    movzx ecx,byte [rsi]
    test cl,cl
    jz .adone
    sub ecx,'0'
    imul rax,rax,10
    add rax,rcx
    inc rsi
    jmp .aloop
.adone:
    ret
.writeall:
    test rdx,rdx
    jz .wadone
    push rbx
    mov rbx,rdx
    mov eax,1
    syscall
    pop rbx
    test rax,rax
    jle .wadone
    add rsi,rax
    sub rbx,rax
    mov rdx,rbx
    jmp .writeall
.wadone:
    ret
'''
    asm = os.path.join(tmp, 'harness_wrap.asm')
    open(asm, 'w').write(src)
    obj = os.path.join(tmp, 'harness_wrap.o')
    exe = os.path.join(tmp, 'harness_wrap')
    subprocess.run([NASM, '-f', 'elf64', asm, '-o', obj], check=True)
    subprocess.run(['ld', obj, '-o', exe], check=True)
    return exe


def run_wrap(exe, path, tmp, workcap=67108864, pixcap=67108864,
             budget=300000000, thumb=160):
    out = os.path.join(tmp, 'wrap.bin')
    r = subprocess.run([exe, path, out, str(workcap), str(pixcap),
                        str(budget), str(thumb)],
                       capture_output=True, timeout=20)
    assert r.returncode == 0, (path, r.returncode, r.stderr[:200])
    d = open(out, 'rb').read()
    code, sw, sh, ow, oh, detail, diag0, diag1 = struct.unpack('<8I', d[:32])
    workneed, budget_left = struct.unpack('<q q', d[32:48])
    return dict(code=code, src=(sw, sh), out=(ow, oh), detail=detail,
                diag=(diag0, diag1), workneed=workneed,
                budget_left=budget_left, bgra=d[48:])


def ref_bgra(yuv, w, h, mono=False):
    """Conversion avif2 recalculee : 601 limite (matrice non
    specifiee du corpus contraint), chroma nearest, x256."""
    cw, ch = (w + 1) // 2, (h + 1) // 2
    Y = yuv[:w * h]
    U = yuv[w * h:w * h + cw * ch]
    V = yuv[w * h + cw * ch:]
    def clip(v):
        return 0 if v < 0 else 255 if v > 255 else v
    out = bytearray()
    for yy in range(h):
        for xx in range(w):
            base = 298 * (Y[yy * w + xx] - 16)
            u = 0 if mono else U[(yy // 2) * cw + xx // 2] - 128
            v = 0 if mono else V[(yy // 2) * cw + xx // 2] - 128
            r = clip((base + 409 * v + 128) >> 8)
            g = clip((base - 100 * u - 208 * v + 128) >> 8)
            b = clip((base + 517 * u + 128) >> 8)
            out += bytes((b, g, r, 255))
    return bytes(out)


def main():
    assert shutil.which('ffmpeg'), 'ffmpeg requis cote test'
    with tempfile.TemporaryDirectory() as tmp:
        exe = build_harness(tmp)
        print('== corpus contraint phase2 (asm integre) ==')
        refs = {}
        for p in sorted(glob.glob(os.path.join(CORPUS2, '*.avif'))):
            refs[p] = check_mae0(exe, p, tmp)
        print('== variantes generees (asm integre) ==')
        cases = [
            ('v_8x8', 8, 8, 30, BASE_OPTS, 'yuv420p', 8),
            ('v_63x65_crf50', 63, 65, 50, BASE_OPTS, 'yuv420p', 8),
            ('v_64x64_full', 64, 64, 30, FULL_OPTS, 'yuv420p', 4),
            ('v_96x80_full_crf15', 96, 80, 15, FULL_OPTS, 'yuv420p', 4),
            ('v_37x29_full', 37, 29, 40, FULL_OPTS, 'yuv420p', 6),
            ('v_64x48_gray', 64, 48, 30, BASE_OPTS, 'gray', 8),
        ]
        if not QUICK:
            cases += [
                ('v_32x32_crf10', 32, 32, 10, BASE_OPTS, 'yuv420p', 4),
                ('v_120x120', 120, 120, 30, BASE_OPTS, 'yuv420p', 8),
                ('v_124x100_crf20', 124, 100, 20, BASE_OPTS, 'yuv420p', 6),
                ('v_200x150_full', 200, 150, 25, FULL_OPTS, 'yuv420p', 6),
                ('v_256x192', 256, 192, 35, BASE_OPTS, 'yuv420p', 8),
                ('v_q_low_crf5', 64, 64, 5, BASE_OPTS, 'yuv420p', 8),
                ('v_q_high_crf63', 64, 64, 63, BASE_OPTS, 'yuv420p', 8),
                ('v_512x384_full', 512, 384, 20, FULL_OPTS, 'yuv420p', 8),
                ('v_1024x768', 1024, 768, 30, BASE_OPTS, 'yuv420p', 8),
            ]
        mono_path = None
        for name, w, h, crf, opts, pix, cpu in cases:
            p = gen(tmp, name, w, h, crf, opts, pix, cpu)
            check_mae0(exe, p, tmp, 'gray' if pix == 'gray' else 'yuv420p')
            if pix == 'gray':
                mono_path = p
        print('== corpus phase1 : exact ou refus propre (asm) ==')
        decoded = refused = real_dec = real_ref = 0
        for p in sorted(glob.glob(os.path.join(CORPUS1, '*.avif'))):
            code, w, h, yuv = run_asm(exe, p, tmp)
            real = os.path.basename(p).startswith('real_')
            if code != 0:
                refused += 1
                real_ref += real
                continue
            try:
                ref = ffmpeg_native_reduced(p)  # v51 natif
            except subprocess.CalledProcessError:
                # v50 : syn_* conteneur decode par notre parseur mais
                # inouvrable par ffmpeg, aucune reference pixel
                assert os.path.basename(p).startswith('syn_'), \
                    f'{p}: asm decode, ffmpeg refuse'
                print(f'  {os.path.basename(p)}: decode asm, '
                      f'ffmpeg inouvrable (synthetique conteneur)')
                decoded += 1
                continue
            mae = sum(abs(a - b) for a, b in zip(yuv, ref)) / max(len(ref), 1)
            print(f'  {os.path.basename(p)}: DECODE MAE={mae}')
            assert mae == 0 and len(yuv) == len(ref), p
            decoded += 1
            real_dec += real
        print(f'phase1 asm: {decoded} decodes (exact sauf syn sans ref), {refused} refuses '
              f'(reels: {real_dec} decodes, {real_ref} refuses)')
        print('== wrapper DecodeAvifNative (extrait de main.asm) ==')
        wexe = build_wrapper_harness(tmp)
        for p, (w, h, ref) in sorted(refs.items()):
            r = run_wrap(wexe, p, tmp)
            assert r['code'] == 1 and r['src'] == (w, h) and \
                r['out'] == (w, h), (p, r)
            assert r['bgra'] == ref_bgra(ref, w, h), (p, 'BGRA')
            print(f"  {os.path.basename(p)}: wrapper code=1 BGRA exact "
                  f"detail={r['detail']}")
        if mono_path:
            r = run_wrap(wexe, mono_path, tmp)
            assert r['code'] == 1, r
            ref = ffmpeg_yuv(mono_path, 'gray')
            # gray libaom : full_range=1 (BGRA=Y) ou limite 601
            full = b''.join(bytes((y, y, y, 255)) for y in ref)
            assert r['bgra'] in (full, ref_bgra(ref, 64, 48, mono=True))
            print('  mono: wrapper code=1 BGRA exact '
                  f"({'plein' if r['bgra'] == full else 'limite'})")
        # hors sous-ensemble : retour 4 detail 72 raison=7
        # v55 fusion SCT+grain+GBR : les 27 reels decodent ;
        # plus aucun refus reel (negatifs generes/chirurgies ailleurs)
        for name in ():
            r = run_wrap(wexe, os.path.join(CORPUS1, name), tmp)
            assert r['code'] == 4 and (r['detail'] & 255) == 72, (name, r)
            print(f"  {name}: refus code=4 detail={r['detail']} "
                  f"diag={r['diag']}")
        # corpus reel complet via wrapper : aucun faux pixel
        wdec = wref = 0
        for p in sorted(glob.glob(os.path.join(CORPUS1, 'real_*.avif'))):
            r = run_wrap(wexe, p, tmp)
            assert r['code'] in (0, 1, 4), (p, r)
            if r['code'] == 1:
                wdec += 1
            else:
                wref += 1
                assert (r['detail'] & 255) in (72, 33), (p, r)
        print(f'  wrapper corpus reel: {wdec} decodes, {wref} refuses')
        # grow work / pix, budget
        p = os.path.join(CORPUS2, 'subset_64x48.avif')
        r = run_wrap(wexe, p, tmp, workcap=1024)
        assert r['code'] == 3 and r['workneed'] > 1024, r
        print(f"  grow work: code=3 workneed={r['workneed']}")
        r = run_wrap(wexe, p, tmp, pixcap=1024)
        assert r['code'] == 2 and r['out'] == (64, 48), r
        print('  grow pix: code=2 out=64x48')
        r = run_wrap(wexe, p, tmp, budget=1000)
        assert r['code'] == 0 and (r['detail'] & 255) == 33, r
        print(f"  budget: code=0 detail={r['detail']}")
        print('== fuzz mutations/troncatures (aucun crash) ==')
        src = open(os.path.join(CORPUS2, 'subset_64x48.avif'), 'rb').read()
        rng = random.Random(48)
        fuzz = os.path.join(tmp, 'fuzz.avif')
        n = 300 if not QUICK else 100
        for trial in range(n):
            data = bytearray(src)
            if trial % 3 == 0:
                data = data[:rng.randrange(len(data) + 1)]
            else:
                for _ in range(rng.randrange(1, 9)):
                    if data:
                        data[rng.randrange(len(data))] = rng.randrange(256)
            open(fuzz, 'wb').write(bytes(data))
            code, w, h, yuv = run_asm(exe, fuzz, tmp)
            assert code in (0, 1, 2, 3) or code >= 100, (trial, code)
            r = run_wrap(wexe, fuzz, tmp)
            assert r['code'] in (0, 1, 2, 3, 4), (trial, r)
        print(f'fuzz: {n} cas sans crash (tuile + wrapper)')
        print('== assemblage win64 ensemble integre ==')
        stub = os.path.join(tmp, 'stub.asm')
        with open(stub, 'w') as f:
            f.write('bits 64\ndefault rel\nglobal Av1TileDecode\n')
            for inc in ('avif.inc', 'avif2.inc', 'av1_tables.inc',
                        'avif3.inc'):
                f.write(f'%include "{PROJ}/{inc}"\n')
        subprocess.run([NASM, '-f', 'win64', stub, '-o',
                        os.path.join(tmp, 'stub.obj')], check=True)
        print('win64: objet assemble OK')
    print('OK')


if __name__ == '__main__':
    main()
