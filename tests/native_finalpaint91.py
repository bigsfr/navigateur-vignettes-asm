#!/usr/bin/env python3
"""Future Windows-only test for V91; never reads any personal folder.
Usage: python tests/native_finalpaint91.py C:/.../navigateur-vignettes-v91.exe C:/new-short-test-root
Creates a NEW directory of synthetic BMPs, uses VIGNETTES_START and only
messages to its own window. Run on Windows after approval; not cloud proof.
"""
from pathlib import Path
import ctypes as C, ctypes.wintypes as W, os, re, shutil, struct, subprocess, sys, time
if os.name!='nt':raise SystemExit('Windows native test only; not run on Linux')
exe,root=map(lambda p:Path(p).resolve(),sys.argv[1:])
assert exe.is_file() and not root.exists() and len(str(root).encode('mbcs'))<140
root.mkdir()
u=C.WinDLL('user32');HW=W.HWND;CB=C.WINFUNCTYPE(W.BOOL,HW,W.LPARAM);PTR=C.c_size_t
u.EnumWindows.argtypes=[CB,W.LPARAM]
u.GetWindowThreadProcessId.argtypes=[HW,C.POINTER(W.DWORD)]
u.GetDlgItem.argtypes=[HW,C.c_int];u.GetDlgItem.restype=HW
u.GetWindowRect.argtypes=[HW,C.POINTER(W.RECT)]
u.PostMessageW.argtypes=[HW,W.UINT,W.WPARAM,W.LPARAM];u.PostMessageW.restype=W.BOOL
u.SendMessageTimeoutW.argtypes=[HW,W.UINT,W.WPARAM,W.LPARAM,W.UINT,W.UINT,C.POINTER(PTR)];u.SendMessageTimeoutW.restype=PTR
u.UpdateWindow.argtypes=[HW];u.UpdateWindow.restype=W.BOOL
u.SetWindowPos.argtypes=[HW,HW,C.c_int,C.c_int,C.c_int,C.c_int,W.UINT];u.SetWindowPos.restype=W.BOOL
PAT=re.compile(r'peinture finale generation (\d+) : (\d+) peintures, visibles peintes (\d+)/(\d+) fenetre \(marges incluses\), decodees (\d+) echecs (\d+)')
GEN=re.compile(r'worker \d+ demarre generation (\d+)')
def bmp(path,i):
    w,h=32,24
    pixels=bytes(v for y in range(h) for x in range(w) for v in ((x*7+i*13)&255,(y*11+i*17)&255,(x+y+i*19)&255))
    path.write_bytes(struct.pack('<2sIHHI',b'BM',54+len(pixels),0,0,54)+struct.pack('<IiiHHIIiiII',40,w,h,1,24,0,len(pixels),0,0,0,0)+pixels)
def log(site):
    fs=list(site.glob('navigateur-*.log'))
    return fs[0].read_text(encoding='latin1') if len(fs)==1 else ''
def rows(text):return [tuple(map(int,m.groups())) for m in PAT.finditer(text)]
def assert_rows(text,small=False,expected=None):
    v=rows(text);assert v,'no final line'
    gens=[r[0] for r in v];assert len(gens)==len(set(gens)),('duplicate final generation',gens)
    assert all(r[2]<=r[3] and r[3]>0 for r in v)
    if small and expected is not None:
        # All final lines must be complete small inventories. Some legitimately
        # complete before the next queued F5; do not mislabel these as canceled.
        assert all(r[4]+r[5]>=expected for r in v),v
    return v
def find(pid):
    found=[]
    @CB
    def visit(h,_):
        p=W.DWORD();u.GetWindowThreadProcessId(h,C.byref(p))
        if p.value==pid and u.GetDlgItem(h,1002) and u.GetDlgItem(h,1001):found.append(h);return False
        return True
    u.EnumWindows(visit,0);return next(iter(found),0)
def wait(p,fn,sec=90):
    end=time.monotonic()+sec
    while time.monotonic()<end and p.poll() is None:
        a=fn()
        if a:return a
        time.sleep(.025)
    raise RuntimeError('Test process timeout/exit')
def send(h,msg,w=0,l=0):
    r=PTR();assert u.SendMessageTimeoutW(h,msg,w,l,2,10000,C.byref(r)),f'message {msg:x} blocked';return r.value
def point(h):
    r=W.RECT();assert u.GetWindowRect(h,C.byref(r))
    return ((((r.top+r.bottom)//2)&0xffff)<<16)|(((r.left+r.right)//2)&0xffff)
def close(p,hw):
    if p.poll() is None:
        if hw:assert u.PostMessageW(hw,16,0,0)
        else:p.terminate()
        try:p.wait(8)
        except subprocess.TimeoutExpired:p.terminate();p.wait();raise RuntimeError('Forced closure: invalid test')
    assert p.returncode==0
def run(tag,n):
    images=root/(tag+'-images');images.mkdir()
    # Put invalid known-extension entries first: terminal refusal is legitimate.
    for i in range(2):(images/f'000-invalid-{i}.bmp').write_bytes(b'BM'+bytes(62))
    for i in range(n):bmp(images/f'{i+1:05d}.bmp',i)
    site=root/(tag+'-run');site.mkdir()
    local=site/'test.exe';shutil.copyfile(exe,local)
    p=subprocess.Popen([str(local)],cwd=site,env={**os.environ,'VIGNETTES_START':str(images),'VIGNETTES_WORKERS':'6'})
    hw=0
    try:
        hw=wait(p,lambda:find(p.pid));grid=u.GetDlgItem(hw,1002)
        assert u.SetWindowPos(hw,None,0,0,1050,680,0x16)
        u.UpdateWindow(grid)
        first=wait(p,lambda:next(iter(rows(log(site))),None))
        assert re.findall('scan dossier : ([^\r\n]+)',log(site))==[str(images)]
        if n<1024:
            assert first[4:]==(n,2),first
            # Explicit new file + burst of refreshes. Wait until the highest
            # worker generation seen has a complete final line.
            bmp(images/'999-extra.bmp',n+1)
            for _ in range(6):assert u.PostMessageW(grid,0x100,0x74,0)
            def complete_refresh():
                text=log(site);worker=[int(x) for x in GEN.findall(text)];rr=rows(text)
                return rr[-1] if rr and worker and rr[-1][0]>first[0] and rr[-1][0]==max(worker) and rr[-1][4:]==(n+1,2) else None
            changed=wait(p,complete_refresh);time.sleep(.6)
            changed=wait(p,complete_refresh)
            before=changed[0]
            send(grid,0x20a,((120&0xffff)<<16)|8,point(grid));u.UpdateWindow(grid)
            zoom=wait(p,lambda:next((r for r in reversed(rows(log(site))) if r[0]>before and r[4:]==(n+1,2)),None))
            text=log(site);assert 'inventaire reutilise' in text
            for r in assert_rows(text,True,n+2):
                assert r[4:] in [(n,2),(n+1,2)],r
            print('SMALL native PASS',first,changed,zoom,'complete generation, 2 refusals, F5 and zoom')
        else:
            assert first[4]+first[5]<n+2,('large folder should only prove window',first)
            assert first[3]>0 and first[2]<=first[3]
            # Test a scroll to end, then true F5: new generation should not
            # require all 2048+ items to remain decoded globally.
            send(grid,0x115,7,0);u.UpdateWindow(grid)
            before=first[0]
            assert u.PostMessageW(grid,0x100,0x74,0)
            later=wait(p,lambda:next((r for r in reversed(rows(log(site))) if r[0]>before),None))
            assert later[4]+later[5]<n+2,later
            assert_rows(log(site))
            print('LARGE native PASS',first,later,'bounded window, scroll & F5')
        assert 'EXCEPTION' not in log(site)
        assert set(re.findall('scan dossier : ([^\r\n]+)',log(site)))=={str(images)}
    finally:close(p,hw)
run('small',80)
run('large',2048)
print('Native final journal PASS. GDI-failure injection/PrintWindow A/B still separate tests.')
