#!/usr/bin/env python3
"""Actual large DecodeThumb/MakeThumb/cache path, synthetic EXR only.
Source values are exactly representable in HALF and FLOAT, so both render
identically. The raw HALF 4K oracle is below the 64MiB input cap.
"""
from pathlib import Path as P
import os,subprocess as S,tempfile,struct,hashlib
import numpy as np
R=P(__file__).resolve().parents[2];nasm=os.environ.get('NASM','nasm');env={**os.environ,'NAV_PROFILE':'0'}
def sym(obj,*flags):return {l.split()[-1] for l in S.check_output(['nm',*flags,str(obj)],text=True).splitlines() if l.strip()}
def cachekey(p):
 st=p.stat();ft=st.st_mtime_ns//100+116444736000000000;data=str(p).encode().lower()+struct.pack('<QQI',st.st_size,ft,160);h=14695981039346656037
 for v in data:h=((h^v)*1099511628211)&0xffffffffffffffff
 return f'{h:016X}.v18'
with tempfile.TemporaryDirectory(prefix='exr93-entry-large-') as name:
 d=P(name).resolve();o=d/'app.o';cc=d/'probe.o';exe=d/'test';S.run([nasm,'-f','elf64','-I',str(R)+'/',str(R/'tests/profile/probe.asm'),'-o',str(o)],cwd=R,check=True);S.run(['cc','-O2','-pthread','-c',str(R/'tests/profile/probe.c'),'-o',str(cc)],check=True);stubs=d/'stubs.c';stubs.write_text('#include <stdlib.h>\n#include <stdio.h>\n#include <stdint.h>\n'+'\n'.join(f'__attribute__((ms_abi)) uintptr_t {n}(void){{fprintf(stderr,"unexpected Win32 call {n}\\n");abort();}}' for n in sorted(sym(o,'-u')-sym(cc,'--defined-only'))));S.run(['cc','-O2','-pthread','-no-pie',str(cc),str(stubs),str(o),'-o',str(exe)],check=True)
 files=[];groups=[]
 for w,h in ((1920,1080),(3840,2160)):
  x=np.arange(w)[None,:];y=np.arange(h)[:,None];source=d/'rgb.raw'
  with source.open('wb') as f:
   for i in range(3):f.write((((x//7+y//5+i*19)%129).astype(np.float32)/128).astype('<f4').tobytes())
  g=[]
  for typ,comp in [('half','none'),('half','zip16'),('float','zip16'),('half','zip1')]:
   p=d/f'{w}-{typ}-{comp}.EXR';S.run(['ffmpeg','-hide_banner','-loglevel','error','-y','-threads','1','-f','rawvideo','-pixel_format','gbrpf32le','-video_size',f'{w}x{h}','-i',str(source),'-vf','setsar=1','-frames:v','1','-threads','1','-pix_fmt','gbrpf32le','-c:v','exr','-compression',comp,'-format',typ,'-f','image2',str(p)],check=True);assert p.stat().st_size<=64*1024*1024;g.append(p);files.append(p)
  source.unlink();groups.append(g)
 cache=d/'cache';cache.mkdir();S.run([str(exe),str(cache),*map(str,files)],env=env,check=True,timeout=100)
 for g in groups:
  bs=[(cache/cachekey(p)).read_bytes() for p in g];assert len(set(bs))==1;assert bs[0][:4]==b'NV18' and struct.unpack_from('<II',bs[0],4)==(160,90);print(g[0].name.split('-')[0]+' width : 4 exact cache thumbnails 160x90 raw/ZIPS/ZIP, HALF/FLOAT')
 print('PASS 8 true large OpenEXR cold+warm exact; no Windows/GDI hardware claim')
