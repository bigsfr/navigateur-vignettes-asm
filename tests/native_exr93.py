#!/usr/bin/env python3
"""Future Windows-only EXR ZIP/ZIPS application test; no files outside new test root.
Usage: python tests/native_exr93.py V93.exe C:/new-short-test-root
Python stdlib only. The physical Windows test has NOT been executed in cloud.
"""
from pathlib import Path
import ctypes as C, ctypes.wintypes as W, hashlib, os, re, shutil, struct, subprocess, sys, time,zlib
if os.name!='nt':raise SystemExit('Windows native test only; not run in cloud')
exe,root=map(lambda x:Path(x).resolve(),sys.argv[1:]);assert exe.is_file() and not root.exists();str(root).encode('ascii');assert len(str(root).encode('mbcs'))<140;root.mkdir()
u=C.WinDLL('user32');HW=W.HWND;CB=C.WINFUNCTYPE(W.BOOL,HW,W.LPARAM);u.EnumWindows.argtypes=[CB,W.LPARAM];u.GetWindowThreadProcessId.argtypes=[HW,C.POINTER(W.DWORD)];u.GetDlgItem.argtypes=[HW,C.c_int];u.GetDlgItem.restype=HW;u.PostMessageW.argtypes=[HW,W.UINT,W.WPARAM,W.LPARAM];u.PostMessageW.restype=W.BOOL

def make(w,h,typ,comp,order=0):
 origin=(-11,-23) if order else (0,0);x,y=origin;win=struct.pack('<4i',x,y,x+w-1,y+h-1);sf='e' if typ==1 else 'f'
 def attr(name,t,val):return name.encode()+b'\0'+t.encode()+b'\0'+struct.pack('<I',len(val))+val
 ch=b''.join(n.encode()+b'\0'+struct.pack('<iB3xii',typ,0,1,1) for n in ('B','G','R'))+b'\0'
 head=struct.pack('<II',20000630,2)+attr('channels','chlist',ch)+attr('compression','compression',bytes([comp]))+attr('dataWindow','box2i',win)+attr('displayWindow','box2i',win)+attr('lineOrder','lineOrder',bytes([order]))+attr('pixelAspectRatio','float',struct.pack('<f',1))+attr('screenWindowCenter','v2f',struct.pack('<2f',0,0))+attr('screenWindowWidth','float',struct.pack('<f',1))+b'\0'
 vals=[i/128 for i in range(129)];encoded=[struct.pack('<'+sf,v) for v in vals];rows=[b''.join(encoded[(X//5+Y//3+c*19)%129] for c in range(3) for X in range(w)) for Y in range(h)];step=16 if comp==3 else 1;chunks=[]
 for Y in range(0,h,step):
  raw=b''.join(rows[Y:Y+step]);p=raw
  if comp:
   sw=raw[::2]+raw[1::2];delta=bytes([sw[0]])+bytes((sw[i]-sw[i-1]+128)&255 for i in range(1,len(sw)));z=zlib.compress(delta);p=z if len(z)<len(raw) else raw
  chunks.append(struct.pack('<ii',y+Y,len(p))+p)
 off=[0]*len(chunks);body=[];p=len(head)+len(chunks)*8
 for i in (range(len(chunks)) if not order else reversed(range(len(chunks)))):off[i]=p;p+=len(chunks[i]);body.append(chunks[i])
 return head+struct.pack('<'+'Q'*len(off),*off)+b''.join(body)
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
images=root/'images';images.mkdir();site=root/'run';site.mkdir();local=site/'test.exe';shutil.copyfile(exe,local);assert hashlib.sha256(exe.read_bytes()).digest()==hashlib.sha256(local.read_bytes()).digest();groups=[]
for i,(w,h,order) in enumerate([(160,96,0),(257,129,1),(161,17,1)]):
 g=[]
 for typ,comp in ((1,0),(1,2),(1,3),(2,0),(2,2),(2,3)):
  f=images/f'{i}-{typ}-{comp}.EXR';f.write_bytes(make(w,h,typ,comp,order));g.append(f)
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
   v=[payload[f.name] for f in g];assert len(set(v))==1 and v[0][:4]==b'NV18';w,h=struct.unpack_from('<II',v[0],4);assert 0<w<=160 and 0<h<=160 and len(v[0])==32+w*h*4
  if previous is not None:assert payload==previous
  previous=payload;print(phase,n,'EXR, exact cache bytes across all ZIP/ZIPS/plain and HALF/FLOAT, ms',round((time.monotonic()-start)*1000,1),flush=True)
 finally:close(p)
 logs=list(site.glob('navigateur-*.log'));assert len(logs)==1;logs[0].rename(site/f'{phase}.log')
print('PASS: 18 true EXR synthetic encodings, cold/warm identical cache and completed UI report. Visual checker/scroll still separate.')
