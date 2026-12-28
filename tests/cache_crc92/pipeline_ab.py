#!/usr/bin/env python3
"""Full actual DecodeThumb/cache A/B, SAI/truecolor CEL, synthetic images only.
Usage: python tests/cache_crc92/pipeline_ab.py /path/to/V91-sources
Optional --quick uses three pairs, not the full nine-pair benchmark.
"""
from pathlib import Path as P
import os,subprocess as S,tempfile,statistics,re,struct,sys,hashlib,shutil,importlib.util
import numpy as np
from PIL import Image
R=P(__file__).resolve().parents[2];H=P(__file__).resolve().parent
B=P(sys.argv[1]).resolve();pairs=3 if '--quick' in sys.argv else 9;nasm=os.environ.get('NASM','nasm');env={**os.environ,'NAV_PROFILE':'0'}
def sym(obj,*flags):return {l.split()[-1] for l in S.check_output(['nm',*flags,str(obj)],text=True).splitlines() if l.strip()}
def link(obj,c,out,d):
 cc=d/(out.name+'.o');S.run(['cc','-O2','-pthread','-c',str(c),'-o',str(cc)],check=True)
 st=d/(out.name+'-stubs.c');st.write_text('#include <stdlib.h>\n#include <stdio.h>\n#include <stdint.h>\n'+'\n'.join(f'__attribute__((ms_abi)) uintptr_t {n}(void){{fprintf(stderr,"unexpected Win32 call {n}\\n");abort();}}' for n in sorted(sym(obj,'-u')-sym(cc,'--defined-only'))));S.run(['cc','-O2','-pthread','-no-pie',str(cc),str(st),str(obj),'-o',str(out)],check=True)
def build(base,d):
 d.mkdir();o=d/'app.o';S.run([nasm,'-f','elf64','-I',str(base)+'/',str(base/'tests/profile/probe.asm'),'-o',str(o)],cwd=base,check=True);link(o,R/'tests/profile/probe.c',d/'cold',d);link(o,H/'warm_probe.c',d/'warm',d);return o
def cachekey(p):
 st=p.stat();ft=st.st_mtime_ns//100+116444736000000000;data=str(p).encode().lower()+struct.pack('<QQI',st.st_size,ft,160);h=14695981039346656037
 for v in data:h=((h^v)*1099511628211)&0xffffffffffffffff
 return f'{h:016X}.v18'
def fixtures(d):
 d.mkdir();paths=[]
 for i in range(84):
  ww,hh=[(160,160),(320,240),(256,170),(512,256),(800,600),(320,480),(164,164)][i%7];x=np.arange(ww)[None,:];y=np.arange(hh)[:,None];a=np.empty((hh,ww,3),np.uint8);a[:,:,0]=(x*7+y*13+i*5)&255;a[:,:,1]=(x//7+y*11+i*17)&255;a[:,:,2]=((x//13+y//17+i)%2)*180+35
  im=Image.fromarray(a,'RGB');ext=['png','jpg','bmp','webp','gif','svg'][i%6];p=d/f'{i:03}.{ext}'
  if ext=='svg':p.write_text(f'<svg xmlns="http://www.w3.org/2000/svg" width="{ww}" height="{hh}"><rect width="{ww}" height="{hh}" fill="#9ad"/><circle cx="{ww//2}" cy="{hh//2}" r="{hh//3}" fill="red"/><rect x="{i%50}" y="{i%35}" width="5" height="5" fill="blue"/></svg>')
  elif ext=='jpg':im.save(p,quality=85)
  elif ext=='webp':im.save(p,lossless=True)
  else:im.save(p)
  paths.append(p)
 # This existing builder generates documents from synthetic pixels only.
 spec=importlib.util.spec_from_file_location('sai91',R/'tests/test_sai1_synthetic91.py');m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)
 try:
  for i,(cw,ch,tw,th) in enumerate([(6000,4500,375,281),(6000,4500,375,281),(512,512,128,128)]):
   pix=bytes((j*11+19+i*37)&255 for j in range(tw*th*4));b=m.SaiBuilder();cp,_=b.add_file(m.canvas_data(cw,ch));tp,_=b.add_file(m.thumb_data(tw,th,pix),gap=i+1);q=d/f'sai-{i}.{("SAI" if i==1 else "sai")}';q.write_bytes(b.build([('canvas',0x80,cp,56),('thumbnail',0x80,tp,12+len(pix))]));paths.append(q)
 finally:
  p=P(m.TMP);assert p.name.startswith('sai1-test-') and p.parent==P(tempfile.gettempdir());shutil.rmtree(p)
 return paths
def manifest(c):return {f.name:hashlib.sha256(f.read_bytes()).hexdigest() for f in c.iterdir()}
with tempfile.TemporaryDirectory(prefix='pipeline92-') as name:
 d=P(name).resolve();a=d/'v91';b=d/'v92';build(B,a);obj=build(R,b);paths=fixtures(d/'fixtures');args=list(map(str,paths));ref=None;rdig=None;rows=[];warm=[];shared=None
 for k in range(pairs):
  for base in ((a,b) if k%2==0 else (b,a)):
   c=d/f'cache-{k}-{base.name}';c.mkdir();q=S.check_output([str(base/'cold'),str(c),*args],env=env,text=True,timeout=90);m=re.findall(r'pass (\d) wall_ms ([\d.]+) cpu_ms ([\d.]+) cache_hits (\d+) dc_hits (\d+)',q);assert len(m)==2 and int(m[1][3])==len(paths);dg=re.search('digest ([0-9a-f]+)',q)[1];man=manifest(c);assert len(man)==len(paths)
   if ref is None:ref=man;rdig=dg;shared=c
   assert ref==man and rdig==dg
   row=(k,base.name,float(m[0][2]),float(m[1][2]));rows.append(row);print('mixed',row,flush=True)
   if c!=shared:shutil.rmtree(c)
 for i,p in enumerate(paths[-3:]):
  r=(shared/cachekey(p)).read_bytes();assert struct.unpack_from('<II',r,4)==((160,160) if i==2 else (160,119))
 print('SAI 3/3 expected dimensions, route and all cache payload SHA exact')
 for k in range(pairs):
  for base in ((a,b) if k%2==0 else (b,a)):
   q=S.check_output([str(base/'warm'),str(shared),*args],env=env,text=True,timeout=90);m=re.search(r'warm hits (\d+) cpu_ms ([\d.]+) wall_ms ([\d.]+) digest ([0-9a-f]+)',q);assert m and int(m[1])==len(paths)*64;row=(k,base.name,float(m[2]),float(m[3]),m[4]);warm.append(row);print('warm',row,flush=True)
 assert len({x[4] for x in warm})==1 and manifest(shared)==ref
 for name,rs,fields in [('mixed',rows,('cold CPU','warm CPU')),('warm repeated',warm,('CPU','wall'))]:
  for i,n in enumerate(fields,2):print(name,n,'medians',*[round(statistics.median(x[i] for x in rs if x[1]==v),3) for v in ('v91','v92')], 'V92 faster pairs',sum(next(x[i] for x in rs if x[:2]==(k,'v92'))<next(x[i] for x in rs if x[:2]==(k,'v91')) for k in range(pairs)), '/',pairs)
 # New CEL path compared with independently composed checker, source BGRA, and PNG.
 link(obj,R/'tests/kiss_cel92/pipeline_probe.c',b/'cel',b)
 for mark in (0x20,0x21):
  f=d/f'cel-{mark}.cel';p=d/f'cel-{mark}.png';pixels=[((x*43+y*17)%256,(x*23+y*61)%256,(x*91+y*29)%256,(x*55+y*37)%256) for y in range(160) for x in range(160)];pixels[0]=(0,0,0,255);im=Image.new('RGBA',(160,160));im.putdata(pixels);im.save(p);raw=im.tobytes('raw','BGRA');f.write_bytes(struct.pack('<4sBBH4H16x',b'KiSS',mark,32,0,160,160,11,7)+raw);c=d/f'cel-cache-{mark}';c.mkdir();S.run([str(b/'cel'),str(c),str(f),str(p)],env=env,check=True);fc=(c/cachekey(f)).read_bytes();pc=(c/cachekey(p)).read_bytes();assert fc==pc and fc[32:]==raw and struct.unpack_from('<I',fc,20)[0]&2
 print('ALL exact common caches and SAI; CEL/GIMP mark both independently composited damier and pixel/cache proof')
