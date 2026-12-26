"""Full application DecodeThumb path with POSIX Win32 ABI shims, not GUI."""
import os,pathlib as P,subprocess as S,tempfile
from test_ilbm24 import fixture
from test_retro_amiga import ilbm_file, expected
from test_ilbm_linepalette import fixture as line
from test_ilbm_pchg import fixture as pchg
ROOT=P.Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as td:
 d=P.Path(td);o=d/'probe.o'
 S.run([os.environ.get('NASM','nasm'),'-f','elf64','-I',str(ROOT)+'/',str(ROOT/'tests/profile/probe.asm'),'-o',str(o)],cwd=ROOT,check=True)
 S.run(['cc','-O2','-pthread','-c',str(ROOT/'tests/retro_amiga/entry-amiga.c'),'-o',str(d/'probe-c.o')],check=True)
 defs={l.split()[-1] for l in S.check_output(['nm','--defined-only',str(d/'probe-c.o')],text=True).splitlines() if l.strip()}
 und={l.split()[-1] for l in S.check_output(['nm','-u',str(o)],text=True).splitlines() if l.strip()}
 (d/'stubs.c').write_text('#include <stdlib.h>\n#include <stdio.h>\n#include <stdint.h>\n'+'\n'.join(f'__attribute__((ms_abi)) uintptr_t {n}(void){{fprintf(stderr,"unexpected Win32 shim: {n}\\n");abort();}}' for n in sorted(und-defs)))
 S.run(['cc','-O2','-pthread','-no-pie',str(d/'probe-c.o'),str(d/'stubs.c'),str(o),'-o',str(d/'test')],check=True)
 paths=[]
 def add(name,pair):
  p=d/name;p.write_bytes(pair[0]);P.Path(str(p)+'.bgra').write_bytes(pair[1]);paths.append(str(p))
 for f in ('iff','HAM6','ham8','256'):
  add('deep.'+f,fixture(160,160,1,1))
 add('opaque.ilbm',fixture(160,160,0,0))
 # Indexed ILBM proves semantic alpha on route R, not all retro decoders.
 pal=[(0,0,0),(255,0,0),(0,255,0),(0,0,255)]
 idx=[[(x+y)%4 for x in range(160)] for y in range(160)]
 mask=[[bool((x+2*y)%3) for x in range(160)] for y in range(160)]
 for m in (1,2):
  dat=ilbm_file(idx,2,pal,masking=m,trans=1,mask=mask if m==1 else None)
  pixels=expected(idx,160,160,pal,m,1,mask if m==1 else None)
  add('indexed-mask'+str(m)+'.ilbm',(dat,pixels))
 for f in (b'SHAM',b'CTBL'):
  for l in (0,4):add('palette'+str(l)+f.decode()+'.iff',line(f,l))
 for mode in (1,2):add('pc'+str(mode)+'.ilbm',pchg(mode))
 cache=d/'cache';cache.mkdir()
 S.run([str(d/'test'),str(cache),*paths],cwd=d,env=dict(os.environ,NAV_PROFILE='0'),check=True,timeout=120)
