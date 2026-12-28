#!/usr/bin/env python3
"""Future Windows-only EMF/EMZ application test; no files outside new test root.
Usage: python tests/native_emf94.py V94.exe C:/new-short-test-root
Python stdlib only, synthetic EMF fixtures. The physical Windows test has NOT been executed in cloud.
"""
from pathlib import Path
import ctypes as C, ctypes.wintypes as W, hashlib, os, re, shutil, struct, subprocess, sys, time,gzip,io
from emf94.fixtures import classic,bad_cases
if os.name!='nt':raise SystemExit('Windows native test only; not run in cloud')
exe,root=map(lambda x:Path(x).resolve(),sys.argv[1:]);assert exe.is_file() and not root.exists();str(root).encode('ascii');assert len(str(root).encode('mbcs'))<140;root.mkdir()
u=C.WinDLL('user32');HW=W.HWND;CB=C.WINFUNCTYPE(W.BOOL,HW,W.LPARAM);u.EnumWindows.argtypes=[CB,W.LPARAM];u.GetWindowThreadProcessId.argtypes=[HW,C.POINTER(W.DWORD)];u.GetDlgItem.argtypes=[HW,C.c_int];u.GetDlgItem.restype=HW;u.PostMessageW.argtypes=[HW,W.UINT,W.WPARAM,W.LPARAM];u.PostMessageW.restype=W.BOOL

def key(f):
 st=f.stat();h=14695981039346656037;ft=st.st_mtime_ns//100+116444736000000000
 for v in str(f).encode('mbcs').lower()+struct.pack('<QQI',st.st_size,ft,160):h=((h^v)*1099511628211)&0xffffffffffffffff
 return f'{h:016X}.v18'
def find(pid):
 result=[]
 @CB
 def visit(h,_):
  p=W.DWORD();u.GetWindowThreadProcessId(h,C.byref(p))
  if p.value==pid and u.GetDlgItem(h,1002):result.append(h);return False
  return True
 u.EnumWindows(visit,0);return next(iter(result),0)
def close(p):
 if p.poll() is not None:raise RuntimeError('Test process exited early')
 h=find(p.pid)
 if h:assert u.PostMessageW(h,16,0,0)
 else:p.terminate()
 try:p.wait(8)
 except subprocess.TimeoutExpired:p.terminate();p.wait();raise RuntimeError('Forced closure: invalid test')
 assert p.returncode==0
images=root/'images';images.mkdir();site=root/'run';site.mkdir();local=site/'test.exe';shutil.copyfile(exe,local);assert hashlib.sha256(exe.read_bytes()).digest()==hashlib.sha256(local.read_bytes()).digest()
groups=[]
for name,b in [('classic',classic()),('dual',classic(dual=True)),('minimal88',classic(headsize=88,extended=False)),('tall',classic(w=160,h=800,textvalue='TEST',extended=False)),('unicode',classic(textvalue='Élan ☃ 😀'))]:
 g=[];p=images/(name+'.EMF');p.write_bytes(b);g.append(p)
 for level in (0,1,9):
  p=images/f'{name}-{level}.EMZ';p.write_bytes(gzip.compress(b,compresslevel=level,mtime=0));g.append(p)
 groups.append(g)
n=sum(map(len,groups));previous=None
for phase in ('cold','warm'):
 p=subprocess.Popen([str(local)],cwd=site,env={**os.environ,'VIGNETTES_START':str(images),'VIGNETTES_WORKERS':'6'});start=time.monotonic()
 try:
  while p.poll() is None and time.monotonic()-start<90:
   logs=list(site.glob('navigateur-*.log'));s=logs[0].read_text(encoding='latin1') if len(logs)==1 else '';counts=re.search(r'hits=(\d+) miss=(\d+) stores=(\d+) storeFails=(\d+)',s);perf=re.search(r'perf : (\d+) vignettes decodees, (\d+) ms',s)
   if 'peinture finale generation' in s and 'bilan placeholders : total=0' in s and counts and perf and len(list((site/'cache-vignettes').glob('*.v18')))==n:break
   time.sleep(.025)
  else:raise RuntimeError('No completed paint/cache within 90s')
  assert re.findall('scan dossier : ([^\r\n]+)',s)==[str(images)] and 'EXCEPTION' not in s
  assert int(perf[1])==n and int(counts[1])==(n if phase=='warm' else 0) and counts[4]=='0'
  payload={f.name:(site/'cache-vignettes'/key(f)).read_bytes() for g in groups for f in g}
  for g in groups:
   v=[payload[f.name] for f in g];assert len(set(v))==1 and v[0][:4]==b'NV18'
   w,h=struct.unpack_from('<II',v[0],4);assert 0<w<=160 and 0<h<=160 and len(v[0])==32+w*h*4
   pixels=v[0][32:];assert all(pixels[i]==255 for i in range(3,len(pixels),4))
   assert any(pixels[i:i+3]!=b'\xff\xff\xff' for i in range(0,len(pixels),4)),'Blank renderer output'
  assert payload[groups[0][0].name]==payload[groups[1][0].name]
  if previous is not None:assert payload==previous
  previous=payload;print(phase,n,'actual Windows GDI EMF/EMZ thumbnails, identical raw/gzip cache, nonblank, ms',round((time.monotonic()-start)*1000,1),flush=True)
 finally:close(p)
 logs=list(site.glob('navigateur-*.log'));assert len(logs)==1;logs[0].rename(site/f'{phase}.log')
# Invalid candidates in another fresh site: no successful cache entry.
badroot=root/'bad-images';badroot.mkdir();badsite=root/'bad-run';badsite.mkdir();badlocal=badsite/'test.exe';shutil.copyfile(exe,badlocal)
raw=classic();bad=bad_cases(raw)
for k,b in bad.items():(badroot/(k+'.EMF')).write_bytes(b);(badroot/(k+'.EMZ')).write_bytes(gzip.compress(b,mtime=0))
for i in range(8):
 g=bytearray(gzip.compress(raw,mtime=0));g[-8+i]^=1;(badroot/f'trailer{i}.EMZ').write_bytes(g)
expected=len(list(badroot.iterdir()))
p=subprocess.Popen([str(badlocal)],cwd=badsite,env={**os.environ,'VIGNETTES_START':str(badroot),'VIGNETTES_WORKERS':'6'});start=time.monotonic()
try:
 while p.poll() is None and time.monotonic()-start<90:
  logs=list(badsite.glob('navigateur-*.log'));s=logs[0].read_text(encoding='latin1') if len(logs)==1 else '';counts=re.search(r'hits=(\d+) miss=(\d+) stores=(\d+) storeFails=(\d+)',s)
  if 'peinture finale generation' in s and f'bilan placeholders : total={expected}' in s and counts:break
  time.sleep(.025)
 else:raise RuntimeError('No completed refusal report within 90s')
 assert re.findall('scan dossier : ([^\r\n]+)',s)==[str(badroot)] and 'EXCEPTION' not in s and counts[3]=='0' and not list((badsite/'cache-vignettes').glob('*.v18'))
 print('refused',expected,'synthetic malformed EMF/EMZ, no cache, completed UI',flush=True)
finally:close(p)
print('PASS: real Windows GDI via application entry; visual inspection still required on actual sample.')
