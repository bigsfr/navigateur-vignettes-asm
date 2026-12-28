#!/usr/bin/env python3
"""Future Windows-only app-level A/B. Creates a NEW synthetic folder only.
python tests/native_cache92.py V90-or-V91.exe V92.exe C:/new-short-test-root
No private files, no installation, no Git. Requires Pillow and NumPy for fixtures.
"""
from pathlib import Path
import ctypes as C, ctypes.wintypes as W, hashlib, os, re, shutil, statistics, struct, subprocess, sys, time
from PIL import Image
import numpy as np
if os.name!='nt':raise SystemExit('Windows native test only; not run in cloud')
old,new,root=map(lambda x:Path(x).resolve(),sys.argv[1:]);assert old.is_file() and new.is_file() and old!=new and not root.exists();str(root).encode('ascii');assert len(str(root).encode('mbcs'))<140;root.mkdir()
u=C.WinDLL('user32');k=C.WinDLL('kernel32');HW=W.HWND;CB=C.WINFUNCTYPE(W.BOOL,HW,W.LPARAM)
u.GetWindowThreadProcessId.argtypes=[HW,C.POINTER(W.DWORD)];u.EnumWindows.argtypes=[CB,W.LPARAM];u.GetDlgItem.argtypes=[HW,C.c_int];u.GetDlgItem.restype=HW;u.PostMessageW.argtypes=[HW,W.UINT,W.WPARAM,W.LPARAM];u.PostMessageW.restype=W.BOOL
class FT(C.Structure):_fields_=[('lo',W.DWORD),('hi',W.DWORD)]
k.GetProcessTimes.argtypes=[W.HANDLE,*([C.POINTER(FT)]*4)];k.GetProcessTimes.restype=W.BOOL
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
def log(site):
 fs=list(site.glob('navigateur-*.log'));return fs[0].read_text(encoding='latin1') if len(fs)==1 else ''
def close(p):
 if p.poll() is not None:raise RuntimeError('Test process exited early')
 h=find(p.pid)
 if h:assert u.PostMessageW(h,16,0,0)
 else:p.terminate()
 try:p.wait(8)
 except subprocess.TimeoutExpired:p.terminate();p.wait();raise RuntimeError('Forced closure: invalid test')
 assert p.returncode==0

def run(exe,site,images,phase):
 site.mkdir(exist_ok=True);local=site/'test.exe';n=len(list(images.iterdir()))
 if not local.exists():shutil.copyfile(exe,local)
 assert hashlib.sha256(local.read_bytes()).digest()==hashlib.sha256(exe.read_bytes()).digest()
 p=subprocess.Popen([str(local)],cwd=site,env={**os.environ,'VIGNETTES_START':str(images),'VIGNETTES_WORKERS':'6','NAV_PROFILE':'1'});t=time.monotonic()
 try:
  until=t+90
  while p.poll() is None and time.monotonic()<until:
   s=log(site);counts=re.search(r'hits=(\d+) miss=(\d+) stores=(\d+) storeFails=(\d+)',s);perf=re.search(r'perf : (\d+) vignettes decodees, (\d+) ms, .*?premier affichage (\d+) ms',s)
   if 'peinture finale generation' in s and 'bilan placeholders : total=0' in s and counts and perf and len(list((site/'cache-vignettes').glob('*.v18')))==n:break
   time.sleep(.025)
  else:raise RuntimeError('No completed paint/cache within 90s')
  assert re.findall('scan dossier : ([^\r\n]+)',s)==[str(images)] and 'EXCEPTION' not in s
  assert int(perf[1])==n and int(counts[1])==(n if phase=='warm' else 0) and counts[4]=='0'
  ft=[FT() for _ in range(4)];assert k.GetProcessTimes(int(p._handle),*[C.byref(q) for q in ft]);cpu=sum((q.hi<<32)+q.lo for q in ft[2:])/10000;elapsed=(time.monotonic()-t)*1000
  payload={f.name:(site/'cache-vignettes'/key(f)).read_bytes() for f in images.iterdir()}
  for b in payload.values():assert b[:4]==b'NV18' and len(b)==32+4*struct.unpack_from('<I',b,4)[0]*struct.unpack_from('<I',b,8)[0]
 finally:close(p)
 fs=list(site.glob('navigateur-*.log'));assert len(fs)==1;fs[0].rename(site/f'{phase}.log');return payload,elapsed,cpu,int(perf[2]),int(perf[3])

images=root/'mixed';images.mkdir()
for i in range(72):
 w,h=[(160,160),(320,240),(640,480),(512,256),(1024,768),(320,480)][i%6];x=np.arange(w)[None,:];y=np.arange(h)[:,None];a=np.empty((h,w,3),np.uint8);a[:,:,0]=(x*7+y*13+i*5)&255;a[:,:,1]=(x//7+y*11+i*17)&255;a[:,:,2]=((x//13+y//17+i)%2)*180+35;im=Image.fromarray(a,'RGB');ext=['jpg','png','bmp','webp'][i%4];p=images/f'{i:03}.{ext}';im.save(p,**({'quality':85} if ext=='jpg' else {'lossless':True} if ext=='webp' else {}))
reference=None;rows=[]
for j in range(5):
 for version,exe in ([('old',old),('new',new)] if j%2==0 else [('new',new),('old',old)]):
  for phase in ('cold','warm'):
   payload,*metric=run(exe,root/f'{j}-{version}',images,phase);m={f:hashlib.sha256(v).digest() for f,v in payload.items()}
   if reference is None:reference=m
   assert m==reference;row=(j,version,phase,*metric);rows.append(row);print(row,flush=True)
for phase in ('cold','warm'):
 for i,label in [(3,'app elapsed'),(4,'process CPU'),(5,'decode logged'),(6,'first display')]:print(phase,label,'median old/new',*[round(statistics.median(r[i] for r in rows if r[1]==v and r[2]==phase),3) for v in ('old','new')])
cel=root/'cel';cel.mkdir();im=Image.new('RGBA',(160,160));im.putdata([((x*43+y*17)%256,(x*23+y*61)%256,(x*91+y*29)%256,(x*55+y*37)%256) for y in range(160) for x in range(160)]);im.putpixel((0,0),(0,0,0,255));raw=im.tobytes('raw','BGRA');im.save(cel/'reference.png')
for mark in (0x20,0x21):(cel/f'cel-{mark}.cel').write_bytes(struct.pack('<4sBBH4H16x',b'KiSS',mark,32,0,160,160,11,7)+raw)
a=run(new,root/'cel-run',cel,'cold')[0];b=run(new,root/'cel-run',cel,'warm')[0];assert a==b and len(set(a.values()))==1;f=a['reference.png'];assert f[32:]==raw and struct.unpack_from('<I',f,20)[0]&2
print('PASS: native common cache byte identity, expected hits, new CEL/PNG raw and alpha flag; run native_finalpaint91.py and native_scroll90.py for UI/GDI scenarios')
