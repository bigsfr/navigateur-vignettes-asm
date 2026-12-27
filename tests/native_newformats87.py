"""Actual Windows native verification of V87 new formats; only generated files.
python tests/native_newformats87.py V87.exe C:/new/short/work
"""
from pathlib import Path
import ctypes as C, ctypes.wintypes as W, hashlib, os, re, shutil, struct, subprocess, sys, time
from PIL import Image
import numpy as np
from test_iaf_rle_entry import fixture
from native_iaf_rle import key
from test_icns_classic import insize,family

def verify(exe,site,pairs,bad,images):
    site.mkdir();local=site/'test.exe';shutil.copyfile(exe,local)
    u=C.WinDLL('user32');cb_type=C.WINFUNCTYPE(W.BOOL,W.HWND,W.LPARAM)
    u.GetWindowThreadProcessId.argtypes=[W.HWND,C.POINTER(W.DWORD)]
    u.PostMessageW.argtypes=[W.HWND,W.UINT,W.WPARAM,W.LPARAM]
    u.EnumWindows.argtypes=[cb_type,W.LPARAM]
    prev=None;n=2*len(pairs)
    for phase in ('cold','warm'):
        p=subprocess.Popen([str(local)],cwd=site,env={**os.environ,'VIGNETTES_START':str(images),'VIGNETTES_WORKERS':'6'})
        try:
            end=time.monotonic()+60
            while time.monotonic()<end and p.poll() is None:
                logs=list(site.glob('navigateur-*.log'));text=logs[0].read_text(encoding='latin1') if len(logs)==1 else ''
                if ('peinture finale generation' in text and f'bilan placeholders : total={len(bad)}' in text and f'decodees {n} echecs {len(bad)}' in text and len(list((site/'cache-vignettes').glob('*.v18')))==n):break
                time.sleep(.025)
            else:raise RuntimeError('No completed paint/cache before timeout')
            assert re.findall('scan dossier : ([^\r\n]+)',text)==[str(images)]
            assert f'bilan placeholders : total={len(bad)}' in text and f'decodees {n} echecs {len(bad)}' in text
            m=re.search(r'hits=(\d+) miss=(\d+) stores=(\d+) storeFails=(\d+)',text)
            assert m and m[4]=='0' and int(m[1])==(n if phase=='warm' else 0)
        finally:
            @cb_type
            def close(h,_):
                pid=W.DWORD();u.GetWindowThreadProcessId(h,C.byref(pid))
                if pid.value==p.pid:u.PostMessageW(h,16,0,0)
                return True
            if p.poll() is None:
                u.EnumWindows(close,0)
                try:p.wait(8)
                except subprocess.TimeoutExpired:p.terminate();p.wait();raise RuntimeError('Forced closure: invalid test')
        files={f.name:f.read_bytes() for f in (site/'cache-vignettes').glob('*.v18')}
        assert len(files)==n
        for a,b in pairs:
            x,y=files[key(a)],files[key(b)]
            assert x[:4]==y[:4]==b'NV18' and x[4:16]==y[4:16] and x[32:]==y[32:],a.name
        if prev is not None:assert files==prev
        prev=files
        logs[0].rename(site/f'{phase}.log')
        print(site.name,phase,f'{n}/{n} native render; {len(pairs)} pixel-identical pairs; {len(bad)} expected refusals',flush=True)

def main():
    exe,work=map(lambda x:Path(x).resolve(),sys.argv[1:]);assert exe.is_file() and len(str(work).encode('mbcs'))<160
    work.mkdir()
    images=work/'iaf';pairs,bad=fixture(images);verify(exe,work/'run-iaf',pairs,bad,images)
    images=work/'gif';images.mkdir();pairs=[]
    for i,(w,h) in enumerate(((16,16),(1024,1024),(1025,1025),(1537,769),(1920,1080))):
        x=np.arange(w,dtype=np.uint16)[None,:];y=np.arange(h,dtype=np.uint16)[:,None]
        im=Image.fromarray(((x//3+y//4+(x^y)%11)%256).astype('uint8'),'P')
        im.putpalette([x for k in range(256) for x in (k,k*7%256,255-k)])
        a=images/f'{i}-{w}x{h}.gif';b=a.with_suffix('.png')
        im.save(a,optimize=False,interlace=True,**({'transparency':0} if i%2 else {}));Image.open(a).convert('RGBA').save(b);pairs.append((a,b))
    verify(exe,work/'run-gif',pairs,[],images)
    images=work/'icns';images.mkdir();pairs=[]
    for n in (16,32,48,128):
        for mode in ('raw','rle'):
            parts,im=insize(n,mode,True,1);a=images/f'{n}-{mode}.icns';b=a.with_suffix('.png');a.write_bytes(family(parts));im.save(b);pairs.append((a,b))
    verify(exe,work/'run-icns',pairs,[],images)
    print('PASS 38/38 valid native images per phase; 19 exact pairs; all synthetic only.')
if __name__=='__main__':main()
