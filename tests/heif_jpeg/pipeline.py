"""Full DecodeThumb and cache tests using real application + POSIX Win32 ABI shims."""
import os,pathlib as P,subprocess as S,tempfile
import fixture as f
ROOT=P.Path(__file__).resolve().parents[2]
with tempfile.TemporaryDirectory() as td:
 d=P.Path(td);o=d/'probe.o'
 S.run([os.environ.get('NASM','nasm'),'-felf64','-I',str(ROOT)+'/',str(ROOT/'tests/profile/probe.asm'),'-o',str(o)],cwd=ROOT,check=True)
 S.run(['cc','-O2','-pthread','-c',str(ROOT/'tests/heif_jpeg/pipeline.c'),'-o',str(d/'p.o')],check=True)
 defs={l.split()[-1] for l in S.check_output(['nm','--defined-only',str(d/'p.o')],text=True).splitlines() if l.strip()}
 und={l.split()[-1] for l in S.check_output(['nm','-u',str(o)],text=True).splitlines() if l.strip()}
 (d/'stubs.c').write_text('#include <stdlib.h>\n#include <stdio.h>\n#include <stdint.h>\n'+'\n'.join(f'__attribute__((ms_abi)) uintptr_t {n}(void){{fprintf(stderr,"unexpected Win32 shim: {n}\\n");abort();}}' for n in sorted(und-defs)))
 S.run(['cc','-O2','-pthread','-no-pie',str(d/'p.o'),str(d/'stubs.c'),str(o),'-o',str(d/'test')],check=True)
 paths=[]
 for i,(w,h) in enumerate(((32,64),(128,96),(320,320),(511,257),(1024,512))):
  b=f.jpeg(w,h)
  for ext,brand in (('heif','mif1'),('heic','jpeg'),('jpg','mif1')):
   q=d/(str(i)+'-wrapped.'+ext);q.write_bytes(f.make(b,w,h,brand))
   j=d/(str(i)+'-bare-'+ext+'.jpg');j.write_bytes(b);paths.extend((str(q),str(j)))
 cache=d/'cache';cache.mkdir()
 S.run([str(d/'test'),str(cache),*paths],cwd=d,env=dict(os.environ,NAV_PROFILE='0'),check=True,timeout=120)
