"""Native SVG/SVGZ regression: V90/V94, synthetic fixtures, no personal data."""
from pathlib import Path
import gzip,sys
import ctypes as C, ctypes.wintypes as W, os, re, shutil, subprocess, time
from native_iaf_rle import key
old,new,root=map(lambda x:Path(x).resolve(),sys.argv[1:]);assert old.is_file() and new.is_file() and not root.exists();root.mkdir();images=root/'images';images.mkdir();pairs=[]
for i,level in enumerate((0,1,9)):
 svg=(f'<svg xmlns="http://www.w3.org/2000/svg" width="{128+i*4}" height="96"><rect x="11" y="7" width="80" height="50" fill="red" fill-opacity="0.5"/><ellipse cx="60" cy="40" rx="25" ry="18" fill="blue"/><path d="M5 5 L20 85 L95 70" fill="none" stroke="green" stroke-width="3"/></svg>').encode('ascii')
 a=images/f'{i}.svg';b=a.with_suffix('.svgz');a.write_bytes(svg);b.write_bytes(gzip.compress(svg,compresslevel=level,mtime=0));pairs.append((a,b))
def verify(exe,site,pairs,images):
    site.mkdir();local=site/'test.exe';shutil.copyfile(exe,local)
    u=C.WinDLL('user32');cb_type=C.WINFUNCTYPE(W.BOOL,W.HWND,W.LPARAM)
    u.GetWindowThreadProcessId.argtypes=[W.HWND,C.POINTER(W.DWORD)];u.PostMessageW.argtypes=[W.HWND,W.UINT,W.WPARAM,W.LPARAM];u.EnumWindows.argtypes=[cb_type,W.LPARAM]
    prev=None;n=2*len(pairs)
    for phase in ('cold','warm'):
        proc=subprocess.Popen([str(local)],cwd=site,env={**os.environ,'VIGNETTES_START':str(images),'VIGNETTES_WORKERS':'6'})
        try:
            end=time.monotonic()+20
            # Compare cache and completed decoding, not the known premature V90 paint marker.
            while time.monotonic()<end and proc.poll() is None:
                logs=list(site.glob('navigateur-*.log'));text=logs[0].read_text(encoding='latin1') if len(logs)==1 else ''
                if 'peinture finale generation' in text and 'bilan placeholders : total=0' in text and f'perf : {n} vignettes decodees' in text and len(list((site/'cache-vignettes').glob('*.v18')))==n:break
                time.sleep(.025)
            else:raise RuntimeError('No completed decode/cache')
            assert re.findall('scan dossier : ([^\r\n]+)',text)==[str(images)] and 'EXCEPTION' not in text
            counts=re.search(r'hits=(\d+) miss=(\d+) stores=(\d+) storeFails=(\d+)',text);assert counts and counts[4]=='0' and int(counts[1])==(n if phase=='warm' else 0)
        finally:
            @cb_type
            def close(h,_):
                pid=W.DWORD();u.GetWindowThreadProcessId(h,C.byref(pid))
                if pid.value==proc.pid:u.PostMessageW(h,16,0,0)
                return True
            if proc.poll() is None:
                u.EnumWindows(close,0)
                try:proc.wait(8)
                except subprocess.TimeoutExpired:proc.terminate();proc.wait();raise RuntimeError('Forced closure')
            assert proc.returncode==0
        files={f.name:f.read_bytes() for f in (site/'cache-vignettes').glob('*.v18')};assert len(files)==n
        for x,y in pairs:
            assert files[key(x)]==files[key(y)] and files[key(x)][:4]==b'NV18'
        if prev is not None:assert files==prev
        prev=files;logs[0].rename(site/f'{phase}.log');print(site.name,phase,n,'raw/gzip cache exact',flush=True)
for exe,tag in ((old,'old'),(new,'new')):verify(exe,root/tag,pairs,images)
def payload(tag):return {p.name:p.read_bytes() for p in (root/tag/'cache-vignettes').glob('*.v18')}
assert payload('old')==payload('new') and len(payload('new'))==6
print('PASS: 6 SVG/SVGZ common caches identical V90/V94, both cold/warm, gzip levels 0/1/9.')
