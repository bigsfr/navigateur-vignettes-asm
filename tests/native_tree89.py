"""Native Win32 TreeView benchmark. Explicit temporary SUBST to synthetic C: only.
usage: python tests/native_tree89.py V88.exe V89.exe NEW-DIRECTORY --allow-subst
No paths outside the generated test tree are selected or expanded. Text is
queried only from the child process launched by this test, via its own TVITEM.
"""
from pathlib import Path
import ctypes as C, ctypes.wintypes as W, csv, os, re, shutil, statistics as stats, struct, subprocess, sys,time,math,hashlib
from PIL import Image
import numpy as np
old,new,root=map(lambda x:Path(x).resolve(),sys.argv[1:4])
assert sys.argv[4:]==['--allow-subst'] and root.drive.upper()=='C:' and not root.exists()
root.mkdir();mapped=root/'mapped';mapped.mkdir();start=root/'start';start.mkdir()
N=2000;names={f'child-{i:04d}' for i in range(N)}
for name in sorted(names):(mapped/name).mkdir()
(mapped/'child-0000'/'nested').mkdir()
for folder in (mapped,start,mapped/'child-0000',mapped/'child-0000'/'nested'):
    Image.new('RGB',(16,16),(200,10,40)).save(folder/'proof.bmp')
assert not any(f.is_symlink() for f in (mapped,start))
k=C.WinDLL('kernel32',use_last_error=True);u=C.WinDLL('user32',use_last_error=True);g=C.WinDLL('gdi32')
PTR=C.c_size_t;HANDLE=W.HANDLE;HW=W.HWND;CB=C.WINFUNCTYPE(W.BOOL,HW,W.LPARAM)
k.GetLogicalDrives.restype=W.DWORD;k.QueryDosDeviceW.argtypes=[W.LPCWSTR,W.LPWSTR,W.DWORD];k.QueryDosDeviceW.restype=W.DWORD
u.GetWindowThreadProcessId.argtypes=[HW,C.POINTER(W.DWORD)];u.EnumWindows.argtypes=[CB,W.LPARAM]
u.GetDlgItem.argtypes=[HW,C.c_int];u.GetDlgItem.restype=HW
u.PostMessageW.argtypes=[HW,W.UINT,W.WPARAM,W.LPARAM];u.PostMessageW.restype=W.BOOL
u.SendMessageTimeoutW.argtypes=[HW,W.UINT,W.WPARAM,W.LPARAM,W.UINT,W.UINT,C.POINTER(PTR)];u.SendMessageTimeoutW.restype=PTR
k.VirtualAllocEx.argtypes=[HANDLE,C.c_void_p,PTR,W.DWORD,W.DWORD];k.VirtualAllocEx.restype=C.c_void_p
k.VirtualFreeEx.argtypes=[HANDLE,C.c_void_p,PTR,W.DWORD];k.VirtualFreeEx.restype=W.BOOL
k.WriteProcessMemory.argtypes=[HANDLE,C.c_void_p,C.c_void_p,PTR,C.POINTER(PTR)];k.WriteProcessMemory.restype=W.BOOL
k.ReadProcessMemory.argtypes=[HANDLE,C.c_void_p,C.c_void_p,PTR,C.POINTER(PTR)];k.ReadProcessMemory.restype=W.BOOL
u.GetWindowRect.argtypes=[HW,C.POINTER(W.RECT)]
u.PrintWindow.argtypes=[HW,W.HDC,W.UINT];u.PrintWindow.restype=W.BOOL
g.CreateCompatibleDC.argtypes=[W.HDC];g.CreateCompatibleDC.restype=W.HDC
g.CreateDIBSection.argtypes=[W.HDC,C.c_void_p,W.UINT,C.POINTER(C.c_void_p),W.HANDLE,W.DWORD];g.CreateDIBSection.restype=W.HBITMAP
g.SelectObject.argtypes=[W.HDC,W.HGDIOBJ];g.SelectObject.restype=W.HGDIOBJ
g.DeleteObject.argtypes=[W.HGDIOBJ];g.DeleteDC.argtypes=[W.HDC]
def tree_paint(h):
    r=W.RECT();assert u.GetWindowRect(h,C.byref(r));w=r.right-r.left;v=r.bottom-r.top
    dc=g.CreateCompatibleDC(None);assert dc
    bmi=C.create_string_buffer(struct.pack('<IiiHHIIiiII',40,w,-v,1,32,0,w*v*4,0,0,0,0))
    data=C.c_void_p();bmp=g.CreateDIBSection(dc,bmi,0,C.byref(data),None,0);assert bmp
    old=g.SelectObject(dc,bmp);assert old
    try:
        assert u.PrintWindow(h,dc,0)
        a=np.frombuffer(C.string_at(data,w*v*4),dtype=np.uint8).reshape(v,w,4)[:,:,:3].copy()
        assert len(np.unique(a.reshape(-1,3),axis=0))>5,'TreeView paint blank'
        return hashlib.sha256(a.tobytes()).hexdigest()
    finally:g.SelectObject(dc,old);g.DeleteObject(bmp);g.DeleteDC(dc)

def mapping(letter):
    s=C.create_unicode_buffer(32768)
    if k.QueryDosDeviceW(letter,s,len(s)):return s.value
    return None

def mask(letter):return k.GetLogicalDrives()&(1<<('ABCDEFGHIJKLMNOPQRSTUVWXYZ'.index(letter[0])))
letter=next((x+':' for x in 'VWXZT' if not mask(x+':') and mapping(x+':') is None),None)
assert letter, 'No free test drive letter'
expected='\\??\\'+str(mapped)
subst=Path(os.environ['SystemRoot'])/'System32'/'subst.exe'
def own_mapping():return mapping(letter) is not None and mapping(letter).casefold()==expected.casefold() and bool(mask(letter))
def send(h,msg,w=0,l=0):
    r=PTR();ok=u.SendMessageTimeoutW(h,msg,w,l,2,20000,C.byref(r))
    if not ok:raise RuntimeError('Test window did not respond')
    return r.value

def wait(test,p,seconds=40):
    until=time.monotonic()+seconds
    while time.monotonic()<until and p.poll() is None:
        v=test()
        if v:return v
        time.sleep(.005)
    raise RuntimeError('Expected window/log did not complete')

def find(pid):
    found=[]
    @CB
    def visit(h,_):
        n=W.DWORD();u.GetWindowThreadProcessId(h,C.byref(n))
        if n.value==pid and u.GetDlgItem(h,1001) and u.GetDlgItem(h,1002):found.append(h);return False
        return True
    u.EnumWindows(visit,0);return next(iter(found),0)

class TextReader:
    """One temporary buffer, strictly inside the launched synthetic-test process."""
    def __init__(self,p,tree):
        self.proc=int(p._handle);self.tree=tree
        self.ptr=k.VirtualAllocEx(self.proc,None,1024,0x3000,4);assert self.ptr
    def __enter__(self):return self
    def __exit__(self,*_):assert k.VirtualFreeEx(self.proc,self.ptr,0,0x8000)
    def text(self,item):
        data=C.create_string_buffer(struct.pack('<I4xQIIQiiiiQ',1,item,0,0,self.ptr+128,256,0,0,0,0));n=PTR()
        assert k.WriteProcessMemory(self.proc,self.ptr,data,len(data),C.byref(n)) and n.value==len(data)
        assert send(self.tree,0x110c,0,self.ptr)
        buf=C.create_string_buffer(256)
        assert k.ReadProcessMemory(self.proc,self.ptr+128,buf,256,C.byref(n)) and n.value==256
        return buf.value.decode('mbcs')
    def siblings(self,item):
        seen=set()
        while item:
            assert item not in seen;seen.add(item);yield item
            item=send(self.tree,0x110a,1,item)
    def root_item(self):
        matches=[h for h in self.siblings(send(self.tree,0x110a,0,0)) if self.text(h)==letter+'\\']
        assert len(matches)==1;return matches[0]
    def children(self,item):
        out={}
        for h in self.siblings(send(self.tree,0x110a,4,item)):
            name=self.text(h);assert name not in out;out[name]=h
        return out

def log(site):
    fs=list(site.glob('navigateur-*.log'));return fs[0].read_text(encoding='latin1') if len(fs)==1 else ''

def verify_logs(site,allow_selection=False):
    txt=log(site);assert 'EXCEPTION' not in txt
    paths=re.findall(r'scan dossier : ([^\r\n]+)',txt)
    permitted={str(start)}
    if allow_selection:permitted.update((letter+'\\',letter+'\\child-0000'))
    assert paths and all(x in permitted for x in paths),paths

def stop(p,hw):
    if p.poll() is not None:raise RuntimeError('App ended early')
    assert u.PostMessageW(hw,16,0,0)
    try:p.wait(8)
    except subprocess.TimeoutExpired:
        p.terminate();p.wait(5);raise RuntimeError('Test process required termination')
    assert p.returncode==0

def start_app(exe,site):
    assert own_mapping();site.mkdir();local=site/'test.exe';shutil.copyfile(exe,local)
    p=subprocess.Popen([str(local)],cwd=site,env={**os.environ,'VIGNETTES_START':str(start),'VIGNETTES_WORKERS':'6'})
    try:
        hw=wait(lambda:find(p.pid),p);tree=u.GetDlgItem(hw,1001);assert tree
        wait(lambda:'peinture finale generation' in log(site),p)
        return p,hw,tree
    except BaseException:
        if p.poll() is None:
            hw=find(p.pid)
            if hw:u.PostMessageW(hw,16,0,0)
            try:p.wait(8)
            except subprocess.TimeoutExpired:p.terminate();p.wait(5)
        raise

def completed(p,site,mark=0,probe=None,count=N):
    token=f'arbre expansion : {letter}\\ -> {count} sous-dossiers'
    samples=[]
    def check():
        if token in log(site)[mark:]:return True
        if probe:
            before=time.perf_counter();send(probe,0);samples.append((time.perf_counter()-before)*1000)
        return False
    wait(check,p)
    return samples

def key_toggle(tree,parent):
    # TreeView programmatic TVM_EXPAND can suppress notifications after
    # TVIS_EXPANDEDONCE. Exercise normal keyboard handling for a selected item.
    assert send(tree,0x110b,9,parent)
    send(tree,0x100,0x25,0)
    assert not (send(tree,0x1127,parent,0x20)&0x20)
    mark=None
    return mark


def test(exe,site,mode):
    p,hw,tree=start_app(exe,site)
    try:
        with TextReader(p,tree) as tr:
            parent=tr.root_item();assert tr.text(parent)==letter+'\\'
            t=time.perf_counter();assert send(tree,0x1102,2,parent);dt=(time.perf_counter()-t)*1000
            # Collapse and supersede while async batches still arrive.
            if mode=='cancel':
                key_toggle(tree,parent);mark=len(log(site));send(tree,0x100,0x27,0)
                samples=completed(p,site,mark,hw);time.sleep(.12)
            elif mode=='close':
                # Leave the reader scope before closing its process.
                verify_logs(site);return dt,None,None,None,None
            else:samples=completed(p,site,0,hw)
            full=(time.perf_counter()-t)*1000
            children=tr.children(parent);assert set(children)==names,(len(children),len(names))
            if mode=='reopen':
                key_toggle(tree,parent)
                extra=mapped/'child-extra';assert extra.parent.resolve()==mapped.resolve() and not extra.exists();extra.mkdir()
                try:
                    mark=len(log(site));t2=time.perf_counter();send(tree,0x100,0x27,0);dt2=(time.perf_counter()-t2)*1000
                    completed(p,site,mark,hw,N+1);children=tr.children(parent);assert set(children)==names|{'child-extra'}
                    print(site.name,'reopen response ms',dt2,'full ms',(time.perf_counter()-t2)*1000,'new synthetic folder observed',flush=True)
                finally:extra.rmdir()
            # Normalize TreeView viewport: the synchronous implementation can
            # auto-scroll the parent to the top, while progressive insertion
            # preserves the user's previous scroll. Compare the same content.
            send(tree,0x1114,0,parent);send(tree,0x110b,5,parent)
            assert send(tree,0x110a,5,0)==parent
            time.sleep(.03);paint=tree_paint(tree)
            # Select and expand exactly one verified synthetic folder.
            first=children['child-0000'];assert tr.text(first)=='child-0000'
            mark=len(log(site));assert send(tree,0x110b,9,first)
            wait(lambda:f'scan dossier : {letter}\\child-0000' in log(site)[mark:] and 'peinture finale generation' in log(site)[mark:],p)
            mark=len(log(site));assert send(tree,0x1102,2,first)
            wait(lambda:f'arbre expansion : {letter}\\child-0000 -> 1 sous-dossiers' in log(site)[mark:],p)
            assert set(tr.children(first))=={'nested'}
            verify_logs(site,True);assert own_mapping()
            p95=sorted(samples)[math.ceil(len(samples)*.95)-1] if samples else 0
            return dt,full,p95,max(samples,default=0),paint
    finally:stop(p,hw)

created=False
try:
    assert not mask(letter) and mapping(letter) is None
    subprocess.run([str(subst),letter,str(mapped)],check=True);created=True
    assert own_mapping(), 'SUBST target differs'
    rows=[]
    for i in range(5):
        for name,exe in ([('old',old),('new',new)] if i%2==0 else [('new',new),('old',old)]):
            dt,full,p95,maxui,paint=test(exe,root/f'{i}-{name}','normal');rows.append((i,name,dt,full,p95,maxui,paint));print(rows[-1],flush=True)
    test(old,root/'old-reopen','reopen')
    for mode in ('cancel','reopen','close'):
        dt,full,p95,maxui,paint=test(new,root/mode,mode);print(mode,dt,full,p95,maxui,'PASS',flush=True)
    with (root/'tree-native.csv').open('w',newline='') as f:
        writer=csv.writer(f);writer.writerow(('pair','version','expand_return_ms','full_children_log_ms','ui_probe_p95_ms','ui_probe_max_ms','tree_paint_sha256'));writer.writerows(rows)
    a,b=[[r[2] for r in rows if r[1]==v] for v in ('old','new')];print('Tree expand response median',stats.median(a),stats.median(b),'wins',sum(x>y for x,y in zip(a,b)), '/5')
    a,b=[[r[3] for r in rows if r[1]==v] for v in ('old','new')];print('Tree complete median',stats.median(a),stats.median(b),'wins',sum(x>y for x,y in zip(a,b)), '/5')
    print('New UI probe p95 median',stats.median(r[4] for r in rows if r[1]=='new'),'max',max(r[5] for r in rows if r[1]=='new'))
    paints=sum(rows[[r[0]==i and r[1]=='old' for r in rows].index(True)][6]==rows[[r[0]==i and r[1]=='new' for r in rows].index(True)][6] for i in range(5))
    print('Tree paint A/B hash matched after viewport alignment',paints,'/5');assert paints==5
finally:
    if created:
        assert own_mapping(), 'Mapping changed unexpectedly: will not remove it'
        subprocess.run([str(subst),letter,'/d'],check=True)
        assert not mask(letter) and mapping(letter) is None,'Temporary drive not removed'
        print('Temporary test drive released and verified.',flush=True)
