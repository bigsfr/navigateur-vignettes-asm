#!/usr/bin/env python3
"""Cas supplementaires JP2 construits par transformation de codestreams
du corpus (oracle PIL/OpenJPEG sur le fichier transforme) :
- QCD style 1 (scalaire derive) vs style 2 equivalent
- POC insere (segment couvrant tout, meme progression)
- COC/QCC inseres (dupliquent COD/QCD pour le composant 0)
- RGN insere : refus propre rc=4 attendu
- PPM/PPT : en-tetes de paquets deplaces (voir build_ppm_ppt)
Usage : python3 test_extra.py
"""
import io, os, random, shutil, struct, subprocess, sys
from PIL import Image
import ref_jp2 as R

HERE = os.path.dirname(os.path.abspath(__file__))
CORPUS = os.path.join(HERE, 'corpus')

def markers(cs):
    """[(marker, start, end)] en-tete principal, end = apres segment."""
    out = []
    pos = 0
    while pos + 2 <= len(cs):
        m = struct.unpack('>H', cs[pos:pos+2])[0]
        if m == 0xFF4F:
            out.append((m, pos, pos + 2)); pos += 2; continue
        if m == 0xFF90:
            break
        ln = struct.unpack('>H', cs[pos+2:pos+4])[0]
        out.append((m, pos, pos + 2 + ln)); pos += 2 + ln
    return out, pos

def run_asm(data, thumb=10000):
    inp = '/tmp/jp2_extra_in.j2k'; outp = '/tmp/jp2_extra_out.bin'
    open(inp, 'wb').write(data)
    outcap, workcap = 4 << 20, 16 << 20
    for _ in range(7):
        r = subprocess.run([os.path.join(HERE, 'harness_jp2'), inp, outp,
                            str(thumb), str(outcap), str(workcap), 'guard'],
                           capture_output=True, timeout=30)
        d = open(outp, 'rb').read()
        rc = struct.unpack('<q', d[:8])[0]
        info = struct.unpack('<16q', d[8:136])
        # info: srcW,srcH,outW,outH,scale,fmt,outcap,workneed,detail,...
        if rc == 2:
            outcap = info[2] * info[3] * 4
        elif rc == 3:
            workcap = info[7]
        else:
            return rc, info, d[160:]
    return rc, info, d[160:]

def mae_vs_pil(data, bgra, w, h):
    px = Image.open(io.BytesIO(data)).convert('RGBA').tobytes()
    mae = sum(abs(bgra[i*4+(2-ch)] - px[i*4+ch])
              for i in range(w*h) for ch in range(3)) / (w*h*3)
    mx = max(abs(bgra[i*4+(2-ch)] - px[i*4+ch])
             for i in range(w*h) for ch in range(3))
    return mae, mx

def check(name, data, w, h, tol=1.0):
    rc, info, bgra = run_asm(data)
    if rc != 1:
        print('FAIL %s rc=%d detail=%d' % (name, rc, info[8] & 0xFF))
        return False
    mae, mx = mae_vs_pil(data, bgra, w, h)
    ok = mae <= tol and mx <= 3
    print('%s %s MAE=%.4f max=%d' % ('ok  ' if ok else 'FAIL', name, mae, mx))
    return ok

def main():
    # assemble le harnais via test_jp2 (importe ses fonctions)
    sys.path.insert(0, HERE)
    import test_jp2
    test_jp2.build()
    fails = 0
    raw = open(os.path.join(CORPUS, 'raw_lossy.j2k'), 'rb').read()
    mm, main_end = markers(raw)
    qcd = [x for x in mm if x[0] == 0xFF5C][0]
    cod = [x for x in mm if x[0] == 0xFF52][0]
    siz = [x for x in mm if x[0] == 0xFF51][0]
    # parametres : NL=5, couches=1, prog=0, csiz=3, 128x96
    nl, layers, prog, csiz, w, h = 5, 1, 0, 3, 128, 96

    # --- QCD style 1 : exp0/mant0 du LL, et style 2 equivalent derive
    payload = raw[qcd[1]+4:qcd[2]]
    guard = payload[0] >> 5
    v0 = struct.unpack('>H', payload[1:3])[0]
    exp0, mant0 = v0 >> 11, v0 & 0x7FF
    # style1
    seg1 = b'\xff\x5c' + struct.pack('>H', 5) + bytes([(guard << 5) | 1]) \
        + struct.pack('>H', v0)
    data1 = raw[:qcd[1]] + seg1 + raw[qcd[2]:]
    if not check('qcd_style1', data1, w, h):
        fails += 1
    # style2 equivalent : eps_b = exp0-(r-1), mu=mant0
    vals = []
    for r in range(nl + 1):
        e = exp0 if r == 0 else exp0 - (r - 1)
        for _ in range(1 if r == 0 else 3):
            vals.append(struct.pack('>H', (e << 11) | mant0))
    seg2 = b'\xff\x5c' + struct.pack('>H', 3 + 2 * len(vals)) \
        + bytes([(guard << 5) | 2]) + b''.join(vals)
    data2 = raw[:qcd[1]] + seg2 + raw[qcd[2]:]
    if not check('qcd_style2_equiv', data2, w, h):
        fails += 1
    # les deux decodages ASM doivent etre identiques
    rc1, _, b1 = run_asm(data1); rc2, _, b2 = run_asm(data2)
    same = (rc1 == rc2 == 1 and b1 == b2)
    print('%s qcd_style1==style2_equiv' % ('ok  ' if same else 'FAIL'))
    if not same:
        fails += 1

    # --- POC couvrant tout, meme progression, insere avant SOT
    poc_payload = bytes([0, 0]) + struct.pack('>H', layers) \
        + bytes([nl + 1, csiz, prog])
    poc = b'\xff\x5f' + struct.pack('>H', 2 + len(poc_payload)) + poc_payload
    if not check('poc_insert', raw[:main_end] + poc + raw[main_end:], w, h):
        fails += 1
    # POC en 2 segments (resolutions 0..2 puis 3..) meme progression :
    # l'ordre des paquets change (segment 1 d'abord) -> le flux doit etre
    # reordonne, on ne teste donc pas ce cas ici (voir README-tests).

    # --- COC/QCC dupliquant COD/QCD pour composant 0
    cod_payload = raw[cod[1]+4:cod[2]]      # Scod,prog,layers,mct,SPcod
    coc_payload = bytes([0, cod_payload[0]]) + cod_payload[5:]
    coc = b'\xff\x53' + struct.pack('>H', 2 + len(coc_payload)) + coc_payload
    qcc_payload = bytes([0]) + payload
    qcc = b'\xff\x5d' + struct.pack('>H', 2 + len(qcc_payload)) + qcc_payload
    if not check('coc_qcc_insert',
                 raw[:main_end] + coc + qcc + raw[main_end:], w, h):
        fails += 1

    # --- RGN insere : refus propre rc=4
    rgn_payload = bytes([0, 0, 5])          # comp0, style0, shift5
    rgn = b'\xff\x5e' + struct.pack('>H', 2 + len(rgn_payload)) + rgn_payload
    rc, info, _ = run_asm(raw[:main_end] + rgn + raw[main_end:])
    ok = (rc == 4)
    print('%s rgn_refus rc=%d detail=%d' % ('ok  ' if ok else 'FAIL', rc,
                                           info[8] & 0xFF))
    if not ok:
        fails += 1

    # --- TLM/PLM inseres (a sauter) : valeurs quelconques coherentes
    # TLM : Ztlm=0, Stlm=0x50 (ST=1 index tuile 8 bits, SP=1 Psot 32 bits)
    tlm = b'\xff\x55' + struct.pack('>H', 2 + 2 + 5) + bytes([0, 0x50]) \
        + struct.pack('>BI', 0, len(raw) - main_end - 2)
    if not check('tlm_skip', raw[:main_end] + tlm + raw[main_end:], w, h):
        fails += 1

    # --- PPM / PPT : en-tetes de paquets deplaces hors du flux tuile
    spans = []
    R.decode(raw, spans=spans)
    headers = b''.join(raw[a:a+hl] for a, hl, e in spans)
    bodies = b''.join(raw[a+hl:e] for a, hl, e in spans)
    sot = bytearray(raw[main_end:main_end+12])
    # PPM dans l'en-tete principal : Zppm=0, Nppm, Ippm
    ppm_payload = bytes([0]) + struct.pack('>I', len(headers)) + headers
    ppm = b'\xff\x60' + struct.pack('>H', 2 + len(ppm_payload)) + ppm_payload
    sot_ppm = bytearray(sot)
    struct.pack_into('>I', sot_ppm, 6, 12 + 2 + len(bodies))
    data_ppm = raw[:main_end] + ppm + bytes(sot_ppm) + b'\xff\x93' \
        + bodies + b'\xff\xd9'
    if not check('ppm_packed_headers', data_ppm, w, h):
        fails += 1
    # PPT dans l'en-tete de tuile : Zppt=0, Ippt
    ppt_payload = bytes([0]) + headers
    ppt = b'\xff\x61' + struct.pack('>H', 2 + len(ppt_payload)) + ppt_payload
    sot_ppt = bytearray(sot)
    struct.pack_into('>I', sot_ppt, 6, 12 + len(ppt) + 2 + len(bodies))
    data_ppt = raw[:main_end] + bytes(sot_ppt) + ppt + b'\xff\x93' \
        + bodies + b'\xff\xd9'
    if not check('ppt_packed_headers', data_ppt, w, h):
        fails += 1

    # --- palette pclr/cmap : refus propre rc=4 (boites inserees en jp2h)
    jp2 = open(os.path.join(CORPUS, 'll_rgb_128x96.jp2'), 'rb').read() \
        if os.path.exists(os.path.join(CORPUS, 'll_rgb_128x96.jp2')) else None
    if jp2 is None:
        import glob
        jp2 = open(sorted(glob.glob(os.path.join(CORPUS, '*.jp2')))[0],
                   'rb').read()
    # insere une boite pclr dans jp2h (avant sa fin, longueur ajustee)
    j = jp2.find(b'jp2h') - 4
    jp2h_len = struct.unpack('>I', jp2[j:j+4])[0]
    pclr = struct.pack('>I', 8 + 4) + b'pclr' + b'\x00\x02\x01\x07'
    jp2 = jp2[:j] + struct.pack('>I', jp2h_len + len(pclr)) \
        + jp2[j+4:j+jp2h_len] + pclr + jp2[j+jp2h_len:]
    rc, info, _ = run_asm(jp2)
    ok = (rc == 4)
    print('%s palette_refus rc=%d detail=%d' % ('ok  ' if ok else 'FAIL', rc,
                                               info[8] & 0xFF))
    if not ok:
        fails += 1

    # --- cas ffmpeg (si present) : sous-echantillonnage sYCC, SOP/EPH
    if shutil.which('ffmpeg'):
        rnd = random.Random(7)
        src = Image.frombytes('RGB', (128, 96), bytes(
            rnd.randrange(256) for _ in range(128 * 96 * 3)))
        src.save('/tmp/jp2_extra_src.png')
        for name, args, tol in [
                ('ffmpeg_yuv420_sycc',
                 ['-c:v', 'libopenjpeg', '-pix_fmt', 'yuv420p'], 1.0),
                ('ffmpeg_sop_eph_53',
                 ['-c:v', 'jpeg2000', '-format', 'j2k', '-pred', 'dwt53',
                  '-sop', '1', '-eph', '1'], 0.0)]:
            out = '/tmp/jp2_extra_ff.jp2'
            r = subprocess.run(['ffmpeg', '-y', '-v', 'error', '-i',
                                '/tmp/jp2_extra_src.png'] + args + [out],
                               capture_output=True, timeout=60)
            if r.returncode != 0:
                print('skip %s (ffmpeg rc=%d)' % (name, r.returncode))
                continue
            if not check(name, open(out, 'rb').read(), w, h, tol=tol):
                fails += 1
    else:
        print('skip ffmpeg (absent)')

    print('== extra : %d echec(s)' % fails)
    return 1 if fails else 0

if __name__ == '__main__':
    sys.exit(main())
