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
 S.run(['cc','-O2','-pthread','-c',str(ROOT/'tests/retro_amiga/entry-cdxl.c'),'-o',str(d/'probe-c.o')],check=True)
 defs={l.split()[-1] for l in S.check_output(['nm','--defined-only',str(d/'probe-c.o')],text=True).splitlines() if l.strip()}
 und={l.split()[-1] for l in S.check_output(['nm','-u',str(o)],text=True).splitlines() if l.strip()}
 (d/'stubs.c').write_text('#include <stdlib.h>\n#include <stdio.h>\n#include <stdint.h>\n'+'\n'.join(f'__attribute__((ms_abi)) uintptr_t {n}(void){{fprintf(stderr,"unexpected Win32 shim: {n}\\n");abort();}}' for n in sorted(und-defs)))
 S.run(['cc','-O2','-pthread','-no-pie',str(d/'probe-c.o'),str(d/'stubs.c'),str(o),'-o',str(d/'test')],check=True)
 paths=[]
 def add(name,pair):
  p=d/name;p.write_bytes(pair[0]);P.Path(str(p)+'.bgra').write_bytes(pair[1]);paths.append(str(p))
 from test_amiga_cdxl_ext import fixture as cdxl
 for mode,c24,stereo,pad in [('rgb',1,1,5),('rgb',0,0,3),('ehb',0,1,5),('ham',1,1,1),('blank',1,1,1)]:
  payload,p,_=cdxl(mode,c24,stereo,pad,w=160,h=160);add(mode+str(c24)+'.cdxl',(payload,p))
 cache=d/'cache';cache.mkdir()
 S.run([str(d/'test'),str(cache),*paths],cwd=d,env=dict(os.environ,NAV_PROFILE='0'),check=True,timeout=120)
