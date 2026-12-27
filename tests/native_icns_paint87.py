"""Actual Win32 PrintWindow verification, no screen capture outside the test app."""
from pathlib import Path
import ctypes as C, ctypes.wintypes as W, os, re, shutil, struct, subprocess, sys, time
import numpy as np
from test_icns_classic import insize,family
from native_iaf_rle import key

exe,root=map(lambda x:Path(x).resolve(),sys.argv[1:]);root.mkdir()
images=root/'images';images.mkdir()
for n in (32,128):
    for mode in ('raw','rle'):
        parts,im=insize(n,mode,True,1)
        a=images/f'{n}-{mode}.icns'
        a.write_bytes(family(parts))
        im.save(a.with_suffix('.png'))
run=root/'run';run.mkdir();local=run/'test.exe';shutil.copyfile(exe,local)
u=C.WinDLL('user32');g=C.WinDLL('gdi32');cb=C.WINFUNCTYPE(W.BOOL,W.HWND,W.LPARAM)
u.GetWindowThreadProcessId.argtypes=[W.HWND,C.POINTER(W.DWORD)]
u.PostMessageW.argtypes=[W.HWND,W.UINT,W.WPARAM,W.LPARAM]
u.EnumWindows.argtypes=[cb,W.LPARAM]
u.GetWindowRect.argtypes=[W.HWND,C.POINTER(W.RECT)]
u.GetDlgItem.argtypes=[W.HWND,C.c_int];u.GetDlgItem.restype=W.HWND
u.PrintWindow.argtypes=[W.HWND,W.HDC,W.UINT];u.PrintWindow.restype=W.BOOL
g.CreateCompatibleDC.argtypes=[W.HDC];g.CreateCompatibleDC.restype=W.HDC
g.CreateDIBSection.argtypes=[W.HDC,C.c_void_p,W.UINT,C.POINTER(C.c_void_p),W.HANDLE,W.DWORD];g.CreateDIBSection.restype=W.HBITMAP
g.SelectObject.argtypes=[W.HDC,W.HGDIOBJ];g.SelectObject.restype=W.HGDIOBJ
g.DeleteObject.argtypes=[W.HGDIOBJ];g.DeleteDC.argtypes=[W.HDC]
def hwnd(pid):
    found=[]
    @cb
    def visit(h,_):
        p=W.DWORD();u.GetWindowThreadProcessId(h,C.byref(p))
        if p.value==pid and u.GetDlgItem(h,1002):found.append(h);return False
        return True
    u.EnumWindows(visit,0);assert found;return found[0]
def capture(h):
    r=W.RECT();assert u.GetWindowRect(h,C.byref(r));w=r.right-r.left;v=r.bottom-r.top
    dc=g.CreateCompatibleDC(None);assert dc
    bmi=C.create_string_buffer(struct.pack('<IiiHHIIiiII',40,w,-v,1,32,0,w*v*4,0,0,0,0))
    data=C.c_void_p();bmp=g.CreateDIBSection(dc,bmi,0,C.byref(data),None,0);assert bmp
    old=g.SelectObject(dc,bmp);assert old
    try:
        assert u.PrintWindow(h,dc,0)
        return np.frombuffer(C.string_at(data,w*v*4),dtype=np.uint8).reshape(v,w,4)[:,:,:3].copy()
    finally:
        g.SelectObject(dc,old);g.DeleteObject(bmp);g.DeleteDC(dc)
def expected(f):
    cur=(run/'cache-vignettes'/key(f)).read_bytes()
    w,h=struct.unpack_from('<II',cur,4);assert len(cur)==32+4*w*h
    src=np.frombuffer(cur[32:],dtype=np.uint8).reshape(h,w,4).astype('int32')
    a=src[:,:,3:4];assert a.min()<32 and a.max()>223 and len(np.unique(a))>40
    y,x=np.indices((h,w))
    bg=(176+48*((x^y)>>3&1))[:,:,None]
    return ((src[:,:,:3]*a+bg*(255-a)+127)//255).astype('uint8'),cur
def match(img,ref):
    h,w,_=ref.shape
    ys,xs=np.where(np.all(img==ref[0,0],axis=2))
    hits=[]
    for y,x in zip(ys,xs):
        if y+h<=img.shape[0] and x+w<=img.shape[1] and np.array_equal(img[y:y+h,x:x+w],ref):
            hits.append((int(x),int(y)))
    return hits
for phase in ('cold','warm'):
    p=subprocess.Popen([str(local)],cwd=run,env={**os.environ,'VIGNETTES_START':str(images),'VIGNETTES_WORKERS':'6'})
    try:
        end=time.monotonic()+60
        while time.monotonic()<end and p.poll() is None:
            logs=list(run.glob('navigateur-*.log'));txt=logs[0].read_text(encoding='latin1') if len(logs)==1 else ''
            if 'peinture finale generation' in txt and len(list((run/'cache-vignettes').glob('*.v18')))==8:break
            time.sleep(.025)
        else:raise RuntimeError('No completed paint/cache')
        assert re.findall('scan dossier : ([^\\r\\n]+)',txt)==[str(images)]
        time.sleep(.25);img=capture(hwnd(p.pid))
        found=[]
        for a in sorted(images.glob('*.icns')):
            ref,a_cache=expected(a);ref_b,b_cache=expected(a.with_suffix('.png'))
            assert a_cache[32:]==b_cache[32:] and np.array_equal(ref,ref_b)
            hits=match(img,ref)
            if len(hits)!=4:raise AssertionError((a.name,ref.shape,len(hits)))
            found.extend(hits)
        # raw/rle in each size share the same pixels: each of the two test pairs
        # can appear twice more. Count unique visible regions, not pair claims.
        assert len(set(found))==8
        print(phase,'PrintWindow checkerboard pixel matched',len(set(found)),'regions',flush=True)
    finally:
        if p.poll() is None:
            u.PostMessageW(hwnd(p.pid),16,0,0)
            p.wait(8)
    logs[0].rename(run/f'{phase}.log')
