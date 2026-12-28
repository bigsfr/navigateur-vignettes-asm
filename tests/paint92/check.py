#!/usr/bin/env python3
"""Full main.asm + actual PaintGrid; deterministic Win32 ABI mocks only."""
from pathlib import Path
import os,subprocess as S,tempfile,sys
R=Path(__file__).resolve().parents[2];here=Path(__file__).resolve().parent
base=Path(sys.argv[1]).resolve() if len(sys.argv)>1 else R
with tempfile.TemporaryDirectory(prefix='paint92-') as name:
 d=Path(name);o=d/'app.o';nasm=os.environ.get('NASM','nasm')
 S.run([nasm,'-f','elf64','-I',str(base)+'/',str(here/'probe.asm'),'-o',str(o)],cwd=base,check=True)
 c=d/'probe.o';S.run(['cc','-O2','-Wall','-Wextra','-c',str(here/'probe.c'),'-o',str(c)],check=True)
 defs={l.split()[-1] for l in S.check_output(['nm','--defined-only',str(c)],text=True).splitlines() if l.strip()}
 und={l.split()[-1] for l in S.check_output(['nm','-u',str(o)],text=True).splitlines() if l.strip()}
 (d/'stubs.c').write_text('#include <stdlib.h>\n#include <stdio.h>\n#include <stdint.h>\n'+'\n'.join(f'__attribute__((ms_abi)) uintptr_t {n}(void){{fprintf(stderr,"unexpected Win32 call: {n}\\n");abort();}}' for n in sorted(und-defs)))
 S.run(['cc','-O2','-no-pie',str(c),str(d/'stubs.c'),str(o),'-o',str(d/'test')],check=True)
 S.run([str(d/'test')]+(['baseline'] if base!=R else []),check=True)
