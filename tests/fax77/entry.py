from pathlib import Path
import tempfile,subprocess as S,sys,os
from PIL import Image
from sff import sff,fixture,root
with tempfile.TemporaryDirectory() as td:
 d=Path(td);o=d/'probe.o';cc=d/'probe-c.o'
 S.run([os.environ.get('NASM','nasm'),'-f','elf64','-I',str(root)+'/',str(root/'tests/profile/probe.asm'),'-o',str(o)],cwd=root,check=True)
 S.run(['cc','-O2','-pthread','-c',str(root/'tests/fax77/entry.c'),'-o',str(cc)],check=True)
 defs={l.split()[-1] for l in S.check_output(['nm','--defined-only',str(cc)],text=True).splitlines() if l.strip()}
 und={l.split()[-1] for l in S.check_output(['nm','-u',str(o)],text=True).splitlines() if l.strip()}
 (d/'s.c').write_text('#include <stdlib.h>\n#include <stdint.h>\n'+'\n'.join(f'__attribute__((ms_abi)) uintptr_t {n}(void){{abort();}}' for n in sorted(und-defs)))
 S.run(['cc','-O2','-pthread','-no-pie',str(cc),str(d/'s.c'),str(o),'-o',str(d/'run')],check=True)
 paths=[]
 for name,buff in [(c+str(t)+'.tif',fixture(160,160,'lines',c,t,2,0,9)) for c,t in [('tiff_ccitt',0),('group3',0),('group3',5),('group4',0)]]+[('sample.sff',sff(160,160,'alt',True))]:
  p=d/name;b,r=buff;p.write_bytes(b);Path(str(p)+'.bgra').write_bytes(r);paths.append(str(p))
 cache=d/'cache';cache.mkdir()
 S.run([str(d/'run'),str(cache),*paths],cwd=d,env=dict(os.environ,NAV_PROFILE='0'),check=True,timeout=60)
