"""Compile the actual application DecodeThumb path with Win32 ABI shims.
Run on the synthetic corpus directory (all fixture types, no private files).
"""
import pathlib as P, subprocess as S,sys,os,tempfile,re
R=P.Path(__file__).resolve().parents[2];fixtures=P.Path(sys.argv[1]).resolve();paths=sorted(p for p in fixtures.iterdir() if p.suffix in ('.png','.jpg','.webp','.bmp','.gif','.svg','.jxl'));assert len(paths)==19
with tempfile.TemporaryDirectory() as td:
 d=P.Path(td);o=d/'probe.o';S.run(['nasm','-f','elf64','-I',str(R)+'/',str(R/'tests/profile/probe.asm'),'-o',str(o)],cwd=R,check=True)
 c=R/'tests/profile/probe.c';S.run(['cc','-O2','-Wall','-Werror','-pthread','-c',str(c),'-o',str(d/'probe-c.o')],check=True)
 defs={l.split()[-1] for l in S.check_output(['nm','--defined-only',str(d/'probe-c.o')],text=True).splitlines() if l.strip()};und={l.split()[-1] for l in S.check_output(['nm','-u',str(o)],text=True).splitlines() if l.strip()};(d/'stubs.c').write_text('#include <stdlib.h>\n#include <stdio.h>\n#include <stdint.h>\n'+'\n'.join(f'__attribute__((ms_abi)) uintptr_t {n}(void){{fprintf(stderr,"unexpected Win32 shim: {n}\\n");abort();}}' for n in sorted(und-defs)));S.run(['cc','-O2','-pthread','-no-pie',str(d/'probe-c.o'),str(d/'stubs.c'),str(o),'-o',str(d/'test')],check=True)
 for mode in ('0','1'):
  cache=d/f'cache-{mode}';cache.mkdir();q=S.run([str(d/'test'),str(cache),*map(str,paths)],env=dict(os.environ,NAV_PROFILE=mode),text=True,capture_output=True,timeout=60);print(q.stdout,flush=True)
  if q.returncode:print(q.stderr,flush=True);raise SystemExit(q.returncode)
  assert 'mixed fixtures 19 cold+warm exact digest eb8d712608e8fe0e' in q.stdout
 print('V62 reference digest exact, cold + warm/cache, normal/JXL DC entry, profile OFF/ON')
