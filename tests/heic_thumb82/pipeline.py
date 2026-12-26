"""Actual app DecodeThumb + CacheStore with POSIX Win64 ABI shims."""
import os,pathlib as P,subprocess as S,tempfile,sys
import fixture as f
from test import CASES
ROOT=P.Path(__file__).resolve().parents[2]
with tempfile.TemporaryDirectory() as td:
 d=P.Path(td);o=d/'probe.o'
 S.run([os.environ.get('NASM','nasm'),'-felf64','-I',str(ROOT)+'/',str(ROOT/'tests/profile/probe.asm'),'-o',str(o)],cwd=ROOT,check=True)
 S.run(['cc','-O2','-pthread','-c',str(ROOT/'tests/heic_thumb82/pipeline.c'),'-o',str(d/'p.o')],check=True)
 defs={l.split()[-1] for l in S.check_output(['nm','--defined-only',str(d/'p.o')],text=True).splitlines() if l.strip()}
 und={l.split()[-1] for l in S.check_output(['nm','-u',str(o)],text=True).splitlines() if l.strip()}
 (d/'stubs.c').write_text('#include <stdlib.h>\n#include <stdio.h>\n#include <stdint.h>\n'+'\n'.join(f'__attribute__((ms_abi)) uintptr_t {n}(void){{fprintf(stderr,"unexpected Win32 shim: {n}\\n");abort();}}' for n in sorted(und-defs)))
 S.run(['cc','-O2','-pthread','-no-pie',str(d/'p.o'),str(d/'stubs.c'),str(o),'-o',str(d/'test')],check=True)
 paths=[]
 def add(w,h,tag,heic,jpg,ext):
  p=d/f'{w}x{h}-{tag}-wrapped.{ext}';p.write_bytes(heic)
  q=d/f'{w}x{h}-{tag}-bare.jpg';q.write_bytes(jpg)
  paths.extend((str(p),str(q)))
 for i,(w,h,tw,th,fmt,pi,ti) in enumerate(CASES):
  wrapped,jpeg,*_=f.build_real(w,h,tw,th,fmt,pi,ti)
  for ext in ('heic','heif','jpg'):add(w,h,ext+str(i),wrapped,jpeg,ext)
 # V81 primary-JPEG still path via new wrapper. Import explicitly by path.
 import importlib.util
 spec=importlib.util.spec_from_file_location('v81_fixture',ROOT/'tests/heif_jpeg/fixture.py')
 old=importlib.util.module_from_spec(spec);spec.loader.exec_module(old)
 for w,h in ((128,96),(320,320)):
  jpg=old.jpeg(w,h);add(w,h,'v81',old.make(jpg,w,h),jpg,'heif')
 cache=d/'cache';cache.mkdir()
 S.run([str(d/'test'),str(cache),*paths],cwd=d,env=dict(os.environ,NAV_PROFILE='0'),check=True,timeout=120)
