#!/usr/bin/env python3
"""Actual DecodeThumb cold/warm SVG entry, Win64 ABI POSIX file/GDI shims.
Pass SVG fixtures; no resource loading outside local input. Fixture names
are not printed; caller may use private originals without archiving them.
"""
import pathlib as P,subprocess as S,sys,os,tempfile
R=P.Path(__file__).resolve().parents[2]
paths=[P.Path(x).resolve() for x in sys.argv[1:]]
assert len(paths)>=2 and all(x.is_file() and x.suffix.lower()=='.svg' for x in paths)
with tempfile.TemporaryDirectory() as td:
 d=P.Path(td);o=d/'probe.o'
 S.run(['nasm','-f','elf64','-I',str(R)+'/',str(R/'tests/profile/probe.asm'),'-o',str(o)],cwd=R,check=True)
 S.run(['cc','-O2','-Wall','-Werror','-pthread','-c',str(R/'tests/profile/probe.c'),'-o',str(d/'probe-c.o')],check=True)
 defs={l.split()[-1] for l in S.check_output(['nm','--defined-only',str(d/'probe-c.o')],text=True).splitlines() if l.strip()}
 und={l.split()[-1] for l in S.check_output(['nm','-u',str(o)],text=True).splitlines() if l.strip()}
 (d/'stubs.c').write_text('#include <stdlib.h>\n#include <stdio.h>\n#include <stdint.h>\n'+'\n'.join(f'__attribute__((ms_abi)) uintptr_t {n}(void){{fprintf(stderr,"unexpected Win32 shim: {n}\\n");abort();}}' for n in sorted(und-defs)))
 S.run(['cc','-O2','-pthread','-no-pie',str(d/'probe-c.o'),str(d/'stubs.c'),str(o),'-o',str(d/'test')],check=True)
 files=[]
 for i,p in enumerate(paths):
  f=d/f'fixture-{i}.svg';f.write_bytes(p.read_bytes());files.append(f)
 c=d/'cache';c.mkdir()
 q=S.run([str(d/'test'),str(c),*map(str,files)],env=dict(os.environ,NAV_PROFILE='0'),text=True,capture_output=True,timeout=60)
 print(q.stdout)
 if q.returncode:print('entry test failed',q.returncode);raise SystemExit(q.returncode)
 assert f'mixed fixtures {len(paths)} cold+warm exact digest' in q.stdout
 assert 'refusal before dimensions: argument-5 extension and zero dimensions exact' in q.stdout
