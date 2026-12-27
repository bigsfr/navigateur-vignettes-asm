"""Windows GIF first-frame/canvas and cache-version check. Synthetic only.
usage: python tests/native_gif_canvas88.py V87.exe V88.exe NEW-DIRECTORY
"""
from pathlib import Path
import ctypes as C, ctypes.wintypes as W, itertools, os, re, random, shutil, struct, subprocess, sys,time
from test_gif_canvas import make,oracle
from native_iaf_rle import key
old,new,root=map(lambda x:Path(x).resolve(),sys.argv[1:]);root.mkdir()
images=root/'images';images.mkdir();pairs=[]
r=random.Random(327);count=0
shapes=[(7,6,3,3,2,1),(15,11,2,7,13,4),(5,8,4,1,1,7),(8,7,8,7,0,0),(7,7,1,1,0,0),(9,9,5,6,0,3)]
for shape in shapes:
    w,h,fw,fh,l,t=shape;pixels=[r.randrange(4) for _ in range(fw*fh)]
    for bg,tr,local,interlace,gct in itertools.product((0,2),(None,0,3),(False,True),(False,True),(False,True)):
        if not gct and not local:continue
        if count%16==0:
            a=images/f'{count:03}.gif';b=a.with_suffix('.png')
            a.write_bytes(make(*shape,pixels,bg,tr,local,interlace,gct));oracle(*shape,pixels,bg,tr,local,gct).save(b)
            pairs.append((a,b))
        count+=1
assert len(pairs)==14
run=root/'run';run.mkdir();shutil.copyfile(old,run/'old.exe');shutil.copyfile(new,run/'new.exe')
u=C.WinDLL('user32');cb=C.WINFUNCTYPE(W.BOOL,W.HWND,W.LPARAM)
u.GetWindowThreadProcessId.argtypes=[W.HWND,C.POINTER(W.DWORD)]
u.EnumWindows.argtypes=[cb,W.LPARAM];u.PostMessageW.argtypes=[W.HWND,W.UINT,W.WPARAM,W.LPARAM]
cache=run/'cache-vignettes';n=2*len(pairs)
previous=None
for name,version,hits in [('old',67,0),('old',67,n),('new',68,0),('new',68,n)]:
    p=subprocess.Popen([str(run/(name+'.exe'))],cwd=run,env={**os.environ,'VIGNETTES_START':str(images),'VIGNETTES_WORKERS':'6'})
    try:
        end=time.monotonic()+60
        while time.monotonic()<end and p.poll() is None:
            logs=list(run.glob('navigateur-*.log'));txt=logs[0].read_text(encoding='latin1') if len(logs)==1 else ''
            files_now=list(cache.glob('*.v18'))
            # Existing cache names remain identical across versions. Wait for
            # the async writer to finish replacing every v67 header by v68.
            try:ready=len(files_now)==n and all(struct.unpack_from('<I',f.read_bytes(),16)[0]==version for f in files_now)
            except (OSError,struct.error):ready=False
            if 'peinture finale generation' in txt and ready and f'decodees {n} echecs 0' in txt:break
            time.sleep(.025)
        else:raise RuntimeError('No completed paint/cache')
        assert re.findall('scan dossier : ([^\r\n]+)',txt)==[str(images)] and 'EXCEPTION' not in txt
        m=re.search(r'hits=(\d+) miss=(\d+) stores=(\d+) storeFails=(\d+)',txt)
        assert m and int(m[1])==hits and m[4]=='0',(name,hits,m and m.groups())
    finally:
        @cb
        def visit(h,_):
            pid=W.DWORD();u.GetWindowThreadProcessId(h,C.byref(pid))
            if pid.value==p.pid:u.PostMessageW(h,16,0,0)
            return True
        if p.poll() is None:u.EnumWindows(visit,0);p.wait(8)
    files={f.name:f.read_bytes() for f in cache.glob('*.v18')}
    assert len(files)==n
    for data in files.values():assert data[:4]==b'NV18' and struct.unpack_from('<I',data,16)[0]==version
    equal=0
    for a,b in pairs:
        x,y=files[key(a)],files[key(b)]
        if x[4:16]==y[4:16] and x[32:]==y[32:]:equal+=1
    if name=='new':assert equal==len(pairs)
    else:assert equal<len(pairs)
    if hits:assert files==previous
    previous=files
    logs[0].rename(run/f'{name}-{hits}.log')
    print(name,'cache version',version,'hits',hits,'exact canvas/PNG pairs',equal,'of',len(pairs),flush=True)
print('PASS: logical screen corrected; old crops rejected, new cache warm identical.')
