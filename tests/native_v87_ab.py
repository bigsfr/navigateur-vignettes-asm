"""Actual Windows V85/V87 A/B. Creates only synthetic data in a new directory.
python tests/native_v87_ab.py OLD.exe NEW.exe C:/new/short/work [--rescan-only]
Use Python 3 + Pillow + NumPy solely for test data, never at runtime.
"""
from pathlib import Path
import collections, csv, ctypes as C, ctypes.wintypes as W, hashlib, io, os, re, shutil, statistics as stats, struct, subprocess, sys, time
from PIL import Image
import numpy as np
from native_iaf_rle import key

OLD,NEW,WORK=[Path(x).resolve() for x in sys.argv[1:4]]
RESCAN_ONLY='--rescan-only' in sys.argv[4:]
assert OLD.is_file() and NEW.is_file() and OLD!=NEW and len(str(WORK).encode('mbcs'))<160
WORK.mkdir()
u=C.WinDLL('user32');k=C.WinDLL('kernel32');CB=C.WINFUNCTYPE(W.BOOL,W.HWND,W.LPARAM)
u.GetWindowThreadProcessId.argtypes=[W.HWND,C.POINTER(W.DWORD)]
u.PostMessageW.argtypes=[W.HWND,W.UINT,W.WPARAM,W.LPARAM];u.EnumWindows.argtypes=[CB,W.LPARAM]
u.GetDlgItem.argtypes=[W.HWND,C.c_int];u.GetDlgItem.restype=W.HWND
u.GetWindowRect.argtypes=[W.HWND,C.POINTER(W.RECT)]
u.GetGuiResources.argtypes=[W.HANDLE,W.DWORD];u.GetGuiResources.restype=W.DWORD
class FT(C.Structure):_fields_=[('lo',W.DWORD),('hi',W.DWORD)]
k.GetProcessTimes.argtypes=[W.HANDLE,*([C.POINTER(FT)]*4)]
def find(pid):
    found=[]
    @CB
    def visit(h,_):
        p=W.DWORD();u.GetWindowThreadProcessId(h,C.byref(p))
        if p.value==pid and u.GetDlgItem(h,1002):found.append(h);return False
        return True
    u.EnumWindows(visit,0);return found[0] if found else 0
def close(p):
    if p.poll() is not None:raise RuntimeError('Unexpected exit')
    @CB
    def visit(h,_):
        pid=W.DWORD();u.GetWindowThreadProcessId(h,C.byref(pid))
        if pid.value==p.pid:u.PostMessageW(h,16,0,0)
        return True
    u.EnumWindows(visit,0)
    try:p.wait(8)
    except subprocess.TimeoutExpired:p.terminate();p.wait();raise RuntimeError('Forced closure: invalid test')
def logtext(site):
    fs=list(site.glob('navigateur-*.log'))
    return fs[0].read_text(encoding='latin1') if len(fs)==1 else ''
def wait(p,site,condition,sec=60):
    end=time.monotonic()+sec
    while time.monotonic()<end and p.poll() is None:
        text=logtext(site)
        if condition(text):return text
        time.sleep(.025)
    raise RuntimeError('No expected observation before timeout')
def start(exe,site,images,lanes=12):
    site.mkdir(exist_ok=True)
    local=site/'test.exe'
    if not local.exists():shutil.copyfile(exe,local)
    assert hashlib.sha256(local.read_bytes()).digest()==hashlib.sha256(exe.read_bytes()).digest()
    return subprocess.Popen([str(local)],cwd=site,env={**os.environ,'VIGNETTES_START':str(images),'VIGNETTES_WORKERS':str(lanes),'NAV_PROFILE':'1'})
def cache_contents(images,site):
    cache=site/'cache-vignettes';out={}
    for f in images.iterdir():
        b=(cache/key(f)).read_bytes();assert b[:4]==b'NV18'
        a,h=struct.unpack_from('<II',b,4);assert len(b)==32+a*h*4
        out[f.name]=hashlib.sha256(b[32:]).hexdigest()
    return out
def one(exe,site,images,phase):
    n=len(list(images.iterdir()));t=time.monotonic();p=start(exe,site,images)
    try:
        log=wait(p,site,lambda s:'bilan placeholders : total=0' in s and len(list((site/'cache-vignettes').glob('*.v18')))==n)
        elapsed=(time.monotonic()-t)*1000
        assert re.findall('scan dossier : ([^\r\n]+)',log)==[str(images)]
        m=re.search(r'perf : (\d+) vignettes decodees, (\d+) ms, .*?premier affichage (\d+) ms',log);assert m and int(m[1])==n
        x=re.search(r'hits=(\d+) miss=(\d+) stores=(\d+) storeFails=(\d+)\) decode=(\d+)',log)
        assert x and x[4]=='0' and int(x[1])==(n if phase=='warm' else 0)
        ft=[FT() for _ in range(4)]
        assert k.GetProcessTimes(int(p._handle),*[C.byref(q) for q in ft])
        cpu_ms=sum((q.hi<<32)+q.lo for q in ft[2:])/10000
        out=cache_contents(images,site)
    finally:close(p)
    logs=list(site.glob('navigateur-*.log'));assert len(logs)==1
    final=logs[0].read_text(encoding='latin1')
    assert 'profile request gen=1' in final and 'input_full_paint_us=' in final
    logs[0].rename(site/f'{phase}.log')
    return out,elapsed,int(m[2]),int(m[3]),int(x[5]),cpu_ms

if not RESCAN_ONLY:
    # Six 1080p images: several smooth, textured and alpha variants; synthetic only.
    images=WORK/'webp';images.mkdir()
    rng=np.random.default_rng(20261227)
    x=np.arange(1920,dtype=np.uint16)[None,:];y=np.arange(1080,dtype=np.uint16)[:,None]
    for i in range(6):
        a=np.stack(np.broadcast_arrays((x*3+y*2+i*19)%256,(x+3*y)%256,(x//3+y//2+i*11)%256),axis=2).astype('uint8')
        a^=rng.integers(0,8,(1080,1920,1),dtype=np.uint8)
        im=Image.fromarray(a)
        if i%3==1:im.putalpha(Image.fromarray(((x+y)%256).astype('uint8')))
        im.save(images/f'{i:02}.webp',quality=[25,65,90][i%3],method=2)
    rows=[];reference=None
    for pair in range(7):
        for version in (['old','new'] if pair%2==0 else ['new','old']):
            for phase in ('cold','warm'):
                r=one(OLD if version=='old' else NEW,WORK/f'{pair}-{version}',images,phase)
                if reference is None:reference=r[0]
                assert reference==r[0]
                rows.append((pair,version,phase,*r[1:]))
                print(rows[-1],flush=True)
    with (WORK/'webp-native.csv').open('w',newline='') as f:
        c=csv.writer(f);c.writerow(('pair','version','phase','elapsed_ms','app_ms','first_ms','decode_mean_us','process_cpu_ms'));c.writerows(rows)
    for field,i in [('elapsed',3),('app perf',4),('mean decode',6),('CPU',7)]:
        a,b=[[r[i] for r in rows if r[1]==v and r[2]=='cold'] for v in ('old','new')]
        print(field,'medians old/new',stats.median(a),stats.median(b),'wins',sum(x>y for x,y in zip(a,b)),'/7',flush=True)

# Folder reset + zoom smoke on isolated, modest 600-image collection.
folder=WORK/'rescan';folder.mkdir()
im=Image.new('RGB',(16,16),(200,10,40));buf=io.BytesIO();im.save(buf,'BMP');payload=buf.getvalue()
for i in range(600):(folder/f'{i:04}.bmp').write_bytes(payload)
for exe,v in ((OLD,'old'),(NEW,'new')):
    site=WORK/f'rescan-{v}';p=start(exe,site,folder,6)
    try:
        cache=site/'cache-vignettes'
        s=wait(p,site,lambda t:'scan termine : 600 reconnus' in t and 'perf : 600 vignettes decodees' in t and 'bilan placeholders : total=0' in t)
        hw=find(p.pid);assert hw
        grid=u.GetDlgItem(hw,1002);assert grid
        gdi0=u.GetGuiResources(int(p._handle),0)
        for i in range(4):
            new=folder/f'extra-{i}.bmp';new.write_bytes(payload)
            mark=len(logtext(site));u.PostMessageW(grid,0x100,0x74,0)
            s=wait(p,site,lambda t:f'scan termine : {601+i} reconnus' in t[mark:] and f'perf : {601+i} vignettes decodees' in t[mark:] and 'bilan placeholders : total=0' in t[mark:])
        # Zoom reuses inventory rather than invoking a fresh scan.
        rect=W.RECT();assert u.GetWindowRect(grid,C.byref(rect))
        pos=((rect.top+rect.bottom)//2&0xffff)<<16|((rect.left+rect.right)//2&0xffff)
        mark=len(logtext(site));u.PostMessageW(grid,0x20a,((120&0xffff)<<16)|8,pos)
        # Cache writes can be intentionally dropped on queue saturation.
        # Require inventory reuse and completed decoding, not cache cardinality.
        s=wait(p,site,lambda t:'inventaire reutilise, 604 fichiers' in t[mark:] and 'perf : 604 vignettes decodees' in t[mark:] and 'bilan placeholders : total=0' in t[mark:])
        assert 'scan dossier :' not in s[mark:]
        gdi1=u.GetGuiResources(int(p._handle),0);assert abs(int(gdi1)-int(gdi0))<600
        print(v,'4 F5 resets, zoom reuses inventory, GDI count',gdi0,gdi1,flush=True)
    finally:
        close(p)
        for i in range(4):
            f=folder/f'extra-{i}.bmp'
            if f.exists():f.unlink()
print('PASS: true F5 + zoom completed.' if RESCAN_ONLY else 'PASS: identical pixels/caches; native A/B and true F5 + zoom completed.')
