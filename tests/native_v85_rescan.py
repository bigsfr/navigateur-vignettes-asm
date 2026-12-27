"""Actual Win32 checkbox + F5. Synthetic temporary root only. python tests/native_v85_rescan.py candidate.exe"""
from pathlib import Path
import tempfile, os, shutil, subprocess, re, ctypes as C,time,sys
from ctypes import wintypes as W
src=Path(sys.argv[1]).resolve();U=C.WinDLL('user32');HW=W.HWND
U.GetWindowThreadProcessId.argtypes=[HW,C.POINTER(W.DWORD)]
U.GetDlgItem.argtypes=[HW,C.c_int];U.GetDlgItem.restype=HW
U.PostMessageW.argtypes=[HW,W.UINT,W.WPARAM,W.LPARAM]
CB=C.WINFUNCTYPE(W.BOOL,HW,W.LPARAM);U.EnumWindows.argtypes=[CB,W.LPARAM]
def window(pid):
    found=[]
    @CB
    def cb(h,_):
        p=W.DWORD();U.GetWindowThreadProcessId(h,C.byref(p))
        if p.value==pid and U.GetDlgItem(h,1002):found.append(h);return False
        return True
    U.EnumWindows(cb,0);return next(iter(found),0)
def wait(fn):
    stop=time.monotonic()+15
    while time.monotonic()<stop:
        val=fn()
        if val:return val
        time.sleep(.015)
    raise RuntimeError('timeout: '+str(log()[-900:]))
svg=b'<svg xmlns="http://www.w3.org/2000/svg" width="2" height="2"><rect width="2" height="2"/></svg>'
html=b'<html><body>not a drawing</body></html>'.ljust(len(svg),b' ')
with tempfile.TemporaryDirectory() as d:
    p=Path(d);images=p/'fixtures'; images.mkdir(); layer=images/'sub';layer.mkdir()
    for folder,count in ((images,192),(layer,128)):
        for i in range(count):(folder/f'{i:04}.svg').write_bytes(svg if i%2 else html)
    local=p/src.name;shutil.copyfile(src,local)
    def log():
        fs=list(p.glob('navigateur-*.log'));return fs[0].read_bytes().decode('latin1') if len(fs)==1 else ''
    def latest(num,files):
        s=log();scans=re.findall(r'scan termine : (\d+) reconnus, (\d+) fichiers vus',s)
        assert not re.findall(r'EXCEPTION',s)
        return len(scans)>=num and scans[-1][0]==str(files)
    proc=subprocess.Popen([str(local)],cwd=p,env=dict(os.environ,VIGNETTES_START=str(images),VIGNETTES_WORKERS='4',NAV_PROFILE='1'));hw=0
    try:
        hw=wait(lambda:window(proc.pid));grid=wait(lambda:U.GetDlgItem(hw,1002));recurse=wait(lambda:U.GetDlgItem(hw,1006))
        wait(lambda:latest(1,96)); first=(images/'0000.svg');mt=first.stat().st_mtime_ns
        first.write_bytes(svg);os.utime(first,ns=(mt,mt))
        assert U.PostMessageW(grid,0x100,0x74,0);wait(lambda:latest(2,97))
        assert U.PostMessageW(recurse,0xf5,0,0); wait(lambda:latest(3,161))
        # Interrupt several generations without changing the source folder.
        for _ in range(10):assert U.PostMessageW(grid,0x100,0x74,0)
        wait(lambda:latest(4,161));assert U.PostMessageW(recurse,0xf5,0,0);wait(lambda:latest(5,97))
        assert all(x==str(images) for x in re.findall(r'scan dossier : ([^\r\n]+)',log()))
    finally:
        if hw:U.PostMessageW(hw,16,0,0)
        try:proc.wait(8)
        except subprocess.TimeoutExpired:proc.terminate();proc.wait();raise
print('PASS: 96 -> 97 same-size/same-time edit -> 161 recursive -> 97 flat; F5 burst.')
