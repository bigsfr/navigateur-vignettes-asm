#!/usr/bin/env python3
"""SCT v55 fusion : MAE=0 vs ffmpeg/libdav1d pix natif + comptes
traces 18 (palette) / 19 (intrabc). Usage: test_sct.py fichier..."""
import os, struct, subprocess, sys, tempfile
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ref_avif import parse_avif

HERE = os.path.dirname(os.path.abspath(__file__))
PIX = {('420',8):'yuv420p',('420',10):'yuv420p10le',('420',12):'yuv420p12le',
 ('422',8):'yuv422p',('422',10):'yuv422p10le',('422',12):'yuv422p12le',
 ('444',8):'yuv444p',('444',10):'yuv444p10le',('444',12):'yuv444p12le',
 ('mono',8):'gray',('mono',10):'gray10le',('mono',12):'gray12le'}
CHROMA_OF = {0:'mono',1:'420',2:'422',3:'444',4:'440'}

def build(tmp):
    obj = os.path.join(tmp,'h.o'); exe = os.path.join(tmp,'h')
    subprocess.run(['nasm','-f','elf64','harness_avif3_v51.asm','-o',obj],
                   cwd=HERE, check=True)
    subprocess.run(['ld',obj,'-o',exe], check=True)
    return exe

def run(exe, path, tmp):
    out = os.path.join(tmp,'out.bin')
    r = subprocess.run([exe,path,out], capture_output=True, timeout=60)
    assert r.returncode == 0, (path, r.returncode, r.stderr[:200])
    d = open(out,'rb').read()
    code,w,h,tl,depth,subx,suby,mono = struct.unpack('<8I', d[:32])
    trace = [struct.unpack('<8i', d[len(d)-tl*32+i*32:len(d)-tl*32+(i+1)*32])
             for i in range(tl)] if tl else []
    body = d[32:len(d)-tl*32]
    samples = list(struct.unpack('<%dH'%(len(body)//2), body)) if code==0 else []
    return dict(code=code,w=w,h=h,depth=depth,subx=subx,suby=suby,
                mono=mono,samples=samples,trace=trace)

def ref_native(path, r):
    pix = ('gbrp' if r['depth']==8 else 'gbrp%dle'%r['depth']) if (r.get('mc')==0 and not r.get('mono')) else PIX[(CHROMA_OF[r['chroma']], r['depth'])]
    out = subprocess.run(['ffmpeg','-v','error','-filmgrain','1','-c:v','libdav1d','-i',path,
        '-frames:v','1','-f','rawvideo','-pix_fmt',pix,'-'],
        capture_output=True, check=True).stdout
    if pix.endswith('le'):
        return list(struct.unpack('<%dH'%(len(out)//2), out))
    return list(out)

def check(exe, path, tmp, expect_code=0):
    r = parse_avif(open(path,'rb').read())[0]
    got = run(exe, path, tmp)
    t18 = [t for t in got['trace'] if t[0]==18]
    t19 = [t for t in got['trace'] if t[0]==19]
    paly = sum(1 for t in t18 if t[4]>0); paluv = sum(1 for t in t18 if t[5]>0)
    info = (f"sct={r.get('allow_sct')} ibc={r.get('allow_intrabc')} "
            f"q={r['base_q']} ll={r['coded_lossless']} "
            f"palY={paly} palUV={paluv} ibcBlocs={len(t19)}")
    if expect_code != 0:
        print(f"{os.path.basename(path)}: code={got['code']} {info}")
        assert got['code']==expect_code, (path, got['code'])
        return r, got
    assert got['code']==0, (path, got['code'], info)
    ref = ref_native(path, r)
    assert len(got['samples'])==len(ref), (path, len(got['samples']), len(ref))
    diffs = [abs(a-b) for a,b in zip(got['samples'],ref)]
    mae = sum(diffs)/len(ref) if ref else 0; mx = max(diffs) if diffs else 0
    print(f"{os.path.basename(path)}: MAE={mae} max={mx} "
          f"{r['frame_w']}x{r['frame_h']} {CHROMA_OF[r['chroma']]} "
          f"{r['depth']}b {info}")
    assert mae==0 and mx==0, (path, mae, mx)
    return r, got

if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as tmp:
        exe = build(tmp)
        for p in sys.argv[1:]:
            check(exe, p, tmp)
    print('OK')
