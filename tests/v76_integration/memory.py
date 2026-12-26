from pathlib import Path
import tempfile,subprocess as S,os,sys
from large_fixtures import make
ROOT=Path(__file__).resolve().parents[2]
with tempfile.TemporaryDirectory() as td:
 d=Path(td);o=d/'probe.o';cc=d/'probe-c.o'
 S.run([os.environ.get('NASM','nasm'),'-f','elf64','-I',str(ROOT)+'/',str(ROOT/'tests/profile/probe.asm'),'-o',str(o)],cwd=ROOT,check=True)
 S.run(['cc','-O2','-pthread','-c',str(ROOT/'tests/v76_integration/memory.c'),'-o',str(cc)],check=True)
 defs={l.split()[-1] for l in S.check_output(['nm','--defined-only',str(cc)],text=True).splitlines() if l.strip()}
 und={l.split()[-1] for l in S.check_output(['nm','-u',str(o)],text=True).splitlines() if l.strip()}
 (d/'s.c').write_text('#include <stdlib.h>\n#include <stdint.h>\n'+'\n'.join(f'__attribute__((ms_abi)) uintptr_t {n}(void){{abort();}}' for n in sorted(und-defs)))
 S.run(['cc','-O2','-pthread','-no-pie',str(cc),str(d/'s.c'),str(o),'-o',str(d/'run')],check=True)
 fixture=d/'images';make(fixture)
 # Force large images first (saturate actual worker count rather than staggering by small controls).
 paths=sorted(fixture.iterdir(),key=lambda x:('large' not in x.name,x.name))
 for w in [4,6,12]:
  cache=d/f'cache-{w}';cache.mkdir()
  S.run([str(d/'run'),str(cache),str(w),*map(str,paths)],cwd=d,env=dict(os.environ,NAV_PROFILE='0'),check=True,timeout=240)
