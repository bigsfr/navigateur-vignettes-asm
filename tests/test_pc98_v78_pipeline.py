"""DecodeThumb/CacheStore on real NASM with Linux MS-ABI Win32 shims."""
import os,pathlib as P,subprocess as S,tempfile,random
from test_pc98_v78 import fixtures
import test_retro_misc as t
ROOT=P.Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as td:
 d=P.Path(td);o=d/'probe.o'
 S.run([os.environ.get('NASM','nasm'),'-f','elf64','-I',str(ROOT)+'/',str(ROOT/'tests/profile/probe.asm'),'-o',str(o)],cwd=ROOT,check=True)
 S.run(['cc','-O2','-pthread','-c',str(ROOT/'tests/profile/probe.c'),'-o',str(d/'probe-c.o')],check=True)
 defs={l.split()[-1] for l in S.check_output(['nm','--defined-only',str(d/'probe-c.o')],text=True).splitlines() if l.strip()}
 und={l.split()[-1] for l in S.check_output(['nm','-u',str(o)],text=True).splitlines() if l.strip()}
 (d/'stubs.c').write_text('#include <stdlib.h>\n#include <stdio.h>\n#include <stdint.h>\n'+'\n'.join(f'__attribute__((ms_abi)) uintptr_t {n}(void){{fprintf(stderr,"unexpected Win32 shim: {n}\\n");abort();}}' for n in sorted(und-defs)))
 S.run(['cc','-O2','-pthread','-no-pie',str(d/'probe-c.o'),str(d/'stubs.c'),str(o),'-o',str(d/'test')],check=True)
 paths=[]
 def add(name,data):
  p=d/name;p.write_bytes(data);paths.append(str(p))
 for n,(ext,mode,data,ref,w,h) in enumerate(fixtures()): add('test'+str(n)+'.'+ext,data)
 p=[(i*16,i*16,i*16) for i in range(16)]
 m=t.mag_file(random.Random(4).randbytes(320*200),320,0,0,639,199,p)
 add('native.mki',m);add('other.mag',m)
 cache=d/'cache';cache.mkdir()
 S.run([str(d/'test'),str(cache),*paths],cwd=d,env=dict(os.environ,NAV_PROFILE='0'),check=True,timeout=120)
