#!/usr/bin/env python3
"""Full actual app A/B checking alpha compositing and raw cache, plus EXR ZIP dispatch.
Only synthetic fixtures; production NASM with deterministic Win64 IO/GDI shim.
Usage: python tests/checker93/pipeline.py /path/to/V92-sources
"""
from pathlib import Path as P
import os,subprocess as S,tempfile,statistics,re,struct,sys,hashlib,shutil,importlib.util
import numpy as np
from PIL import Image
R=P(__file__).resolve().parents[2];H=P(__file__).resolve().parent;B=P(sys.argv[1]).resolve();pairs=9;nasm=os.environ.get('NASM','nasm');env={**os.environ,'NAV_PROFILE':'0'}
# Pin only this process/children if possible, so both versions share one CPU.
try:
 allowed=sorted(os.sched_getaffinity(0));os.sched_setaffinity(0,{allowed[0]});print('A/B same cloud CPU affinity:',len(allowed),'eligible, one selected',flush=True)
except (AttributeError,OSError):print('CPU affinity unavailable; A/B order still alternated',flush=True)
def sym(obj,*flags):return {l.split()[-1] for l in S.check_output(['nm',*flags,str(obj)],text=True).splitlines() if l.strip()}
def link(obj,c,out,d):
 cc=d/(out.name+'.o');S.run(['cc','-O2','-pthread','-c',str(c),'-o',str(cc)],check=True)
 st=d/(out.name+'-stubs.c');st.write_text('#include <stdlib.h>\n#include <stdio.h>\n#include <stdint.h>\n'+'\n'.join(f'__attribute__((ms_abi)) uintptr_t {n}(void){{fprintf(stderr,"unexpected Win32 call {n}\\n");abort();}}' for n in sorted(sym(obj,'-u')-sym(cc,'--defined-only'))));S.run(['cc','-O2','-pthread','-no-pie',str(cc),str(st),str(obj),'-o',str(out)],check=True)
def build(base,d):
 d.mkdir();o=d/'app.o';S.run([nasm,'-f','elf64','-I',str(base)+'/',str(base/'tests/profile/probe.asm'),'-o',str(o)],cwd=base,check=True);link(o,H/'pipeline_probe.c',d/'alpha',d);link(o,R/'tests/profile/probe.c',d/'profile',d)
def cachekey(p):
 st=p.stat();ft=st.st_mtime_ns//100+116444736000000000;data=str(p).encode().lower()+struct.pack('<QQI',st.st_size,ft,160);h=14695981039346656037
 for v in data:h=((h^v)*1099511628211)&0xffffffffffffffff
 return f'{h:016X}.v18'
def manifest(c):return {f.name:hashlib.sha256(f.read_bytes()).hexdigest() for f in c.iterdir()}
with tempfile.TemporaryDirectory(prefix='checker93-pipeline-') as name:
 d=P(name).resolve();a=d/'v92';b=d/'v93';build(B,a);build(R,b);images=d/'images';images.mkdir();paths=[];rng=np.random.default_rng(93007);x=np.arange(160)[None,:];y=np.arange(160)[:,None]
 for k in range(64):
  pat=k%8;v=rng.integers(0,256,(160,160,4),dtype=np.uint8)
  if pat==0:v[:,:,3]=255
  elif pat==1:v[:,:,3]=0
  elif pat==2:v[:,:,3]=np.where((x>25+k%10)&(x<132)&(y>25)&(y<132),255,0)
  elif pat==3:v[:,:,3]=(x*23+y*19+k)%255
  elif pat==4:v[:,:,3]=np.where(v[:,:,3]==0,128,255)
  elif pat==5:pass
  elif pat==6:v[:,:,3]=np.where(v[:,:,3]&1,255,0)
  else:v[:,:,3]=np.where((x>2)&(x<157)&(y>2)&(y<157),255,120)
  f=images/f'{k:03}.png';raw=images/f'{k:03}.raw';im=Image.fromarray(v,'RGBA');im.save(f);raw.write_bytes(im.tobytes('raw','BGRA'));paths.extend([str(f),str(raw)])
 ref=None;digest=None;shared=None
 for k in range(5):
  for site in ((a,b) if k%2==0 else (b,a)):
   c=d/f'cache-{k}-{site.name}';c.mkdir();q=S.check_output([str(site/'alpha'),'verify',str(c),*paths],text=True,env=env,timeout=90);print(site.name,k,q.strip(),flush=True);m=re.search(r'digest ([0-9a-f]+)',q)[1];man=manifest(c);assert len(man)==64
   if ref is None:ref=man;digest=m;shared=c
   assert man==ref and m==digest
   if c!=shared:shutil.rmtree(c)
 for label,args in [('mixed',paths),('opaque-only',[p for k in range(0,64,8) for p in paths[2*k:2*k+2]])]:
  results=[]
  for k in range(pairs):
   for site in ((a,b) if k%2==0 else (b,a)):
    q=S.check_output([str(site/'alpha'),'bench',str(shared),*args],text=True,env=env,timeout=90);m=re.search(r'warm hits (\d+) cpu_ms ([\d.]+) wall_ms ([\d.]+) digest ([0-9a-f]+)',q);assert m and int(m[1])==4096;row=(k,site.name,float(m[2]),float(m[3]),m[4]);results.append(row);print(label,'warm',row,flush=True)
  assert len({r[4] for r in results})==1 and manifest(shared)==ref
  for i,n in ((2,'CPU'),(3,'wall')):
   print(label,'warm',n,'medians',*[round(statistics.median(r[i] for r in results if r[1]==v),3) for v in ('v92','v93')],'V93 faster pairs',sum(next(r[i] for r in results if r[:2]==(k,'v93'))<next(r[i] for r in results if r[:2]==(k,'v92')) for k in range(pairs)),'/',pairs)
 # EXR genuine FFmpeg fixtures: old V92 plain only, new V93 plain + ZIP/ZIPS.
 spec=importlib.util.spec_from_file_location('exr76',R/'tests/modern76/exr.py');m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m);exr=d/'exr';exr.mkdir();common=[];triples=[]
 for i,(w,h,fmt,t) in enumerate([(160,160,'gbrpf32le','half'),(160,113,'gbrpf32le','float'),(320,217,'grayf32le','half'),(513,301,'grayf32le','float'),(160,17,'gbrpf32le','half'),(256,129,'gbrpf32le','float')]):
  fs=[]
  for comp in ('none','zip1','zip16'):
   p=exr/f'{i}-{comp}.EXR';p.write_bytes(m.fixture(fmt,t,w,h,comp));fs.append(p)
  common.append(fs[0]);triples.append(fs)
 exa=d/'exa';exb=d/'exb';exa.mkdir();exb.mkdir();q=S.check_output([str(a/'profile'),str(exa),*map(str,common)],text=True,env=env,timeout=90);print('V92 plain EXR',q,flush=True)
 q=S.check_output([str(b/'profile'),str(exb),*map(str,[p for t in triples for p in t])],text=True,env=env,timeout=90);print('V93 plain+ZIP EXR',q,flush=True)
 assert len(list(exa.iterdir()))==6 and len(list(exb.iterdir()))==18
 for fs in triples:
  raw=(exa/cachekey(fs[0])).read_bytes();assert all((exb/cachekey(f)).read_bytes()==raw for f in fs)
 print('PASS 64 alpha fixtures ×10 cold+warm app passes exact BGRA + independently composited checker + every cache SHA; 147,456 repeated warm hits combined (mixed + opaque); 6 real plain and 12 real ZIP/ZIPS EXR exact cache vs original V92 plain')
