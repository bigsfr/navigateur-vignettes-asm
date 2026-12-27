"""Actual Win32 EXE, isolated synthetic directory, cold/warm.
python tests/native_iaf_rle.py C:/path/to/candidate.exe C:/new/short/test-folder
No file from the user's default directory is accessed.
"""
from pathlib import Path
import ctypes as C, ctypes.wintypes as W, hashlib, os, re, shutil, struct, subprocess, sys, time
from test_iaf_rle_entry import fixture

def key(f):
    st=f.stat();ft=st.st_mtime_ns//100+116444736000000000
    h=14695981039346656037
    for byte in str(f).encode('mbcs').lower()+struct.pack('<QQI',st.st_size,ft,160):
        h=((h^byte)*1099511628211)&0xffffffffffffffff
    return f'{h:016X}.v18'

def main():
    exe,work=map(lambda x:Path(x).resolve(),sys.argv[1:3])
    assert len(str(work).encode('mbcs'))<180 and exe.is_file()
    work.mkdir();pairs,bad=fixture(work/'images');run=work/'run';run.mkdir()
    candidate=run/'test.exe';shutil.copyfile(exe,candidate)
    u=C.WinDLL('user32');cb_type=C.WINFUNCTYPE(W.BOOL,W.HWND,W.LPARAM)
    u.GetWindowThreadProcessId.argtypes=[W.HWND,C.POINTER(W.DWORD)]
    u.PostMessageW.argtypes=[W.HWND,W.UINT,W.WPARAM,W.LPARAM]
    u.EnumWindows.argtypes=[cb_type,W.LPARAM]
    saved=None
    for phase in ('cold','warm'):
        p=subprocess.Popen([str(candidate)],cwd=run,env={**os.environ,'VIGNETTES_START':str(work/'images'),'VIGNETTES_WORKERS':'6'})
        try:
            end=time.monotonic()+45
            while time.monotonic()<end and p.poll() is None:
                logs=list(run.glob('navigateur-*.log'));text=logs[0].read_text(encoding='latin1') if len(logs)==1 else ''
                if 'peinture finale generation' in text:break
                time.sleep(.025)
            else:raise RuntimeError('No completed paint before timeout')
            assert re.findall('scan dossier : ([^\r\n]+)',text)==[str(work/'images')]
            assert 'bilan placeholders : total=1' in text and 'decodees 12 echecs 1' in text
            m=re.search(r'hits=(\d+) miss=(\d+) stores=(\d+) storeFails=(\d+)',text)
            assert m and m[4]=='0' and int(m[1])==(12 if phase=='warm' else 0)
            time.sleep(2)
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
        files={f.name:f.read_bytes() for f in (run/'cache-vignettes').glob('*.v18')}
        assert len(files)==12
        for a,b in pairs:
            x,y=files[key(a)],files[key(b)]
            assert x[:4]==y[:4]==b'NV18' and x[4:16]==y[4:16]
            assert x[32:]==y[32:]
        if saved is not None:assert files==saved
        saved=files
        logs[0].rename(run/f'{phase}.log')
        print(phase,'12/12 native decode, 6 raster pairs exact, unrelated input refused; expected cache hits',m[1],flush=True)

if __name__=='__main__':main()
