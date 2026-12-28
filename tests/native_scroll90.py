"""Exact native per-message scroll contract, A/B input-to-completed-paint.
Synthetic PNG/BMP only. User must run on Windows in an isolated new directory.
python tests/native_scroll90.py V89.exe V90.exe NEW_DIR
"""
from pathlib import Path
import ctypes as C, ctypes.wintypes as W, csv, hashlib, math, os, re, shutil, statistics as stats, struct, subprocess, sys,time
from PIL import Image
import numpy as np
old,new,root=map(lambda x:Path(x).resolve(),sys.argv[1:]);root.mkdir();images=root/'images';images.mkdir()
N=240
for i in range(N):
    if i%3==0:
        im=Image.new('RGBA',(72,48));im.putdata([((x*3+i*11)%256,(y*5+i*13)%256,(x+y+i*17)%256,(x*7+y*13)%256) for y in range(48) for x in range(72)])
        im.save(images/f'{i:04}.png')
    else:
        Image.new('RGB',(72,48),((i*11)%256,(i*13)%256,(i*17)%256)).save(images/f'{i:04}.bmp')
u=C.WinDLL('user32');g=C.WinDLL('gdi32');HW=W.HWND;CB=C.WINFUNCTYPE(W.BOOL,HW,W.LPARAM);PTR=C.c_size_t
u.EnumWindows.argtypes=[CB,W.LPARAM];u.GetWindowThreadProcessId.argtypes=[HW,C.POINTER(W.DWORD)]
u.GetDlgItem.argtypes=[HW,C.c_int];u.GetDlgItem.restype=HW
u.GetWindowRect.argtypes=[HW,C.POINTER(W.RECT)]
u.GetClientRect.argtypes=[HW,C.POINTER(W.RECT)]
u.SendMessageTimeoutW.argtypes=[HW,W.UINT,W.WPARAM,W.LPARAM,W.UINT,W.UINT,C.POINTER(PTR)];u.SendMessageTimeoutW.restype=PTR
u.PostMessageW.argtypes=[HW,W.UINT,W.WPARAM,W.LPARAM];u.PostMessageW.restype=W.BOOL
u.UpdateWindow.argtypes=[HW];u.UpdateWindow.restype=W.BOOL
u.WindowFromPoint.argtypes=[W.POINT];u.WindowFromPoint.restype=HW
u.SetWindowPos.argtypes=[HW,HW,C.c_int,C.c_int,C.c_int,C.c_int,W.UINT];u.SetWindowPos.restype=W.BOOL
class SI(C.Structure):
    _fields_=[('size',W.UINT),('mask',W.UINT),('lo',C.c_int),('hi',C.c_int),('page',W.UINT),('pos',C.c_int),('track',C.c_int)]
u.GetScrollInfo.argtypes=[HW,C.c_int,C.POINTER(SI)]
class GT(C.Structure):
    _fields_=[('size',W.DWORD),('flags',W.DWORD),('active',HW),('focus',HW),('capture',HW),('menu',HW),('move',HW),('caret',HW),('rect',W.RECT)]
u.GetGUIThreadInfo.argtypes=[W.DWORD,C.POINTER(GT)]
u.PrintWindow.argtypes=[HW,W.HDC,W.UINT];u.PrintWindow.restype=W.BOOL
g.CreateCompatibleDC.argtypes=[W.HDC];g.CreateCompatibleDC.restype=W.HDC
g.CreateDIBSection.argtypes=[W.HDC,C.c_void_p,W.UINT,C.POINTER(C.c_void_p),W.HANDLE,W.DWORD];g.CreateDIBSection.restype=W.HBITMAP
g.SelectObject.argtypes=[W.HDC,W.HGDIOBJ];g.SelectObject.restype=W.HGDIOBJ
g.DeleteObject.argtypes=[W.HGDIOBJ];g.DeleteDC.argtypes=[W.HDC]
def send(h,msg,w=0,l=0):
    r=PTR();assert u.SendMessageTimeoutW(h,msg,w,l,2,10000,C.byref(r)),f'message {msg:x} did not respond';return r.value
def info(h):
    s=SI(28,0x17,0,0,0,0,0);assert u.GetScrollInfo(h,1,C.byref(s))
    return (s.lo,s.hi,s.page,s.pos)
def maxpos(s):return max(s[0],s[1]-s[2]+1)
def focus(h):
    tid=u.GetWindowThreadProcessId(h,None);v=GT();v.size=C.sizeof(v);assert u.GetGUIThreadInfo(tid,C.byref(v))
    return (v.focus,v.capture)
def point(h):
    r=W.RECT();assert u.GetWindowRect(h,C.byref(r))
    x=(r.left+r.right)//2;y=(r.top+r.bottom)//2
    # WheelTarget uses its own control rectangles, not WindowFromPoint.
    # Send messages only to this test app HWND; actual desktop focus unchanged.
    return ((y&0xffff)<<16)|(x&0xffff)
def wheel(h,pt,d,ctrl=False):
    return send(h,0x20a,((d&0xffff)<<16)|(8 if ctrl else 0),pt)
def rect(h):
    r=W.RECT();assert u.GetWindowRect(h,C.byref(r));return (r.left,r.top,r.right,r.bottom)
def paint(hwnd,grid):
    x,y,r,b=rect(hwnd);gx,gy,gr,gb=rect(grid);w=r-x;h=b-y
    dc=g.CreateCompatibleDC(None);assert dc
    bmi=C.create_string_buffer(struct.pack('<IiiHHIIiiII',40,w,-h,1,32,0,w*h*4,0,0,0,0))
    data=C.c_void_p();bmp=g.CreateDIBSection(dc,bmi,0,C.byref(data),None,0);assert bmp
    old=g.SelectObject(dc,bmp);assert old
    try:
        assert u.PrintWindow(hwnd,dc,0)
        a=np.frombuffer(C.string_at(data,w*h*4),dtype=np.uint8).reshape(h,w,4)[gy-y:gb-y,gx-x:gr-x,:3].copy()
        assert a.size and len(np.unique(a.reshape(-1,3),axis=0))>50
        return hashlib.sha256(a.tobytes()).hexdigest()
    finally:g.SelectObject(dc,old);g.DeleteObject(bmp);g.DeleteDC(dc)
def find(pid):
    found=[]
    @CB
    def visit(h,_):
        p=W.DWORD();u.GetWindowThreadProcessId(h,C.byref(p))
        if p.value==pid and u.GetDlgItem(h,1002) and u.GetDlgItem(h,1001):found.append(h);return False
        return True
    u.EnumWindows(visit,0);return next(iter(found),0)
def log(site):
    fs=list(site.glob('navigateur-*.log'));return fs[0].read_text(encoding='latin1') if len(fs)==1 else ''
def wait(p,fn,sec=60):
    end=time.monotonic()+sec
    while time.monotonic()<end and p.poll() is None:
        v=fn()
        if v:return v
        time.sleep(.005)
    raise RuntimeError('Test app failed to finish')
def close(p,hw):
    if p.poll() is not None:raise RuntimeError('App ended early')
    assert u.PostMessageW(hw,16,0,0)
    try:p.wait(8)
    except subprocess.TimeoutExpired:p.terminate();p.wait();raise RuntimeError('Forced closure')
    assert p.returncode==0
def initial(exe,site):
    site.mkdir(exist_ok=True);local=site/'test.exe'
    if not local.exists():shutil.copyfile(exe,local)
    p=subprocess.Popen([str(local)],cwd=site,env={**os.environ,'VIGNETTES_START':str(images),'VIGNETTES_WORKERS':'6'})
    hw=0
    try:
        hw=wait(p,lambda:find(p.pid));grid=u.GetDlgItem(hw,1002);tree=u.GetDlgItem(hw,1001)
        wait(p,lambda:'peinture finale generation' in log(site) and f'decodees {N} echecs 0' in log(site) and len(list((site/'cache-vignettes').glob('*.v18')))==N)
        assert re.findall('scan dossier : ([^\\r\\n]+)',log(site))==[str(images)]
        return p,hw,grid,tree
    except BaseException:
        if p.poll() is None:
            if hw:close(p,hw)
            else:p.terminate();p.wait()
        raise
def finish(site,tag):
    fs=list(site.glob('navigateur-*.log'));assert len(fs)==1
    assert 'EXCEPTION' not in log(site)
    fs[0].rename(site/f'{tag}.log')
def await_zoom(p,site,grid,mark):
    # V90 can attest a generation before scan publication. The V91/V92 journal
    # fix delays the attestation until actual paint. Wait independently for the
    # target generation's scan, decoded count and completed placeholder report.
    def complete():
        part=log(site)[mark:]
        m=re.search(r"zoom : inventaire reutilise, 240 fichiers \(generation (\d+)\)",part)
        if not m:return False
        gen=m.group(1); after=part[m.end():]
        return 'perf : 240 vignettes decodees' in after and 'bilan placeholders : total=0' in after and f'peinture finale generation {gen} :' in part
    wait(p,complete)
    u.UpdateWindow(grid)
    t=info(grid);time.sleep(.12);u.UpdateWindow(grid);assert info(grid)==t,'post-zoom scrollbar not stable'
def scenario(exe,site):
    p,hw,grid,tree=initial(exe,site);rows=[];hashes=[]
    try:
        pt=point(grid);before=focus(hw);s=info(grid);assert s[3]==0
        # Exact signed truncation and per-message clamp, including reversal
        # at y=10, top/bottom, and fractional/high-resolution deltas.
        rem=0
        for d in (-2,120,-120,15,30,-15,-30,1,2,-1,-2,120,-120):
            s0=info(grid);v=d*600+rem;q=math.trunc(v/120);rem=v-q*120
            expected=min(max(s0[0],s0[3]-q),maxpos(s0))
            wheel(grid,pt,d);u.UpdateWindow(grid);s=info(grid)
            assert s[:3]==s0[:3] and s[3]==expected,(d,s,expected)
            rows.append(s);assert focus(hw)==before
        send(grid,0x115,7,0);u.UpdateWindow(grid);s=info(grid);assert s[3]==maxpos(s);rows.append(s)
        for d in (-120,120,15,-30):
            s0=info(grid);v=d*600+rem;q=math.trunc(v/120);rem=v-q*120
            wheel(grid,pt,d);u.UpdateWindow(grid);s=info(grid);assert s[3]==min(max(s0[0],s0[3]-q),maxpos(s0));rows.append(s)
        for cmd in (6,1,1,2,3,7,0,6):
            send(grid,0x115,cmd,0);u.UpdateWindow(grid);rows.append(info(grid))
        # Route a wheel to tree from grid and to grid from tree, preserving focus.
        s=info(grid);wheel(grid,point(tree),-120);u.UpdateWindow(grid);assert info(grid)==s and focus(hw)==before
        # Queued messages are retargeted in the app's message pump; sending
        # synchronously to native TreeView bypasses that code.
        assert u.PostMessageW(tree,0x20a,((-120&0xffff)<<16),point(grid))
        wait(p,lambda:info(grid)[3]>s[3]);u.UpdateWindow(grid);assert focus(hw)==before;rows.append(info(grid))
        hashes.append(paint(hw,grid))
        # Resize and Ctrl fractional zoom. A final paint is required after the
        # generation change; compare scrollbar and actual grid between binaries.
        assert u.SetWindowPos(hw,None,0,0,1050,680,0x16)
        u.UpdateWindow(grid);pt=point(grid);rows.append(info(grid))
        mark=len(log(site))
        for d in (30,30,30):wheel(grid,pt,d,True);u.UpdateWindow(grid);rows.append(info(grid))
        wheel(grid,pt,30,True);u.UpdateWindow(grid)
        await_zoom(p,site,grid,mark);rows.append(info(grid))
        time.sleep(.1);hashes.append(paint(hw,grid))
        mark=len(log(site));wheel(grid,pt,-120,True);u.UpdateWindow(grid)
        await_zoom(p,site,grid,mark);rows.append(info(grid))
        send(grid,0x115,6,0);u.UpdateWindow(grid)
        # Actual selection and checkerboard on synthetic images.
        send(grid,0x201,1,(50<<16)|50);send(grid,0x202,0,(50<<16)|50);u.UpdateWindow(grid)
        time.sleep(.1);hashes.append(paint(hw,grid))
        assert not re.findall(r'EXCEPTION',log(site))
    finally:close(p,hw);finish(site,'scenario')
    return rows,hashes

def bench(exe,site,tag):
    p,hw,grid,tree=initial(exe,site);times=[]
    try:
        pt=point(grid)
        send(grid,0x115,6,0);wheel(grid,pt,-120);wheel(grid,pt,-120);u.UpdateWindow(grid)
        for d in [-15,-30,-120,15,30,120]*40:
            s0=info(grid);t=time.perf_counter_ns();wheel(grid,pt,d);assert u.UpdateWindow(grid);elapsed=(time.perf_counter_ns()-t)/1e6
            s=info(grid);assert s[3]!=s0[3],(d,s,s0)
            times.append(elapsed)
        n=len(times);p95=sorted(times)[math.ceil(.95*n)-1]
        return stats.median(times),p95,max(times),paint(hw,grid),len(times)
    finally:close(p,hw);finish(site,tag)
a=scenario(old,root/'scenario-old');b=scenario(new,root/'scenario-new')
assert a==b,('scroll/paint mismatch',a==b,a[1],b[1])
print('Contract PASS:',len(a[0]),'positions and three real grid captures exact; routing, focus, resize, Ctrl zoom, selection.',flush=True)
rows=[];ref=None
for pair in range(9):
    for tag,exe in ([('old',old),('new',new)] if pair%2==0 else [('new',new),('old',old)]):
        result=bench(exe,root/f'bench-{tag}',f'bench-{pair}')
        if ref is None:ref=result[3]
        assert result[3]==ref
        rows.append((pair,tag,*result));print(rows[-1],flush=True)
with (root/'scroll-native.csv').open('w',newline='') as f:
    c=csv.writer(f);c.writerow(('pair','version','median_ms','p95_ms','max_ms','paint_sha256','messages'));c.writerows(rows)
for field,i in [('median',2),('p95',3),('max',4)]:
    a,b=[[r[i] for r in rows if r[1]==v] for v in ('old','new')]
    print(field,'medians old/new',stats.median(a),stats.median(b),'wins',sum(x>y for x,y in zip(a,b)),'/9')
print('PASS: all per-message states and real paints matched.',flush=True)
