import pathlib as P, subprocess as S,tempfile,sys,struct
import numpy as np
R=P.Path(__file__).resolve().parents[2]
with tempfile.TemporaryDirectory() as td:
 d=P.Path(td);o=d/'probe.o';S.run(['nasm','-f','elf64','-I',str(R)+'/',str(R/'tests/v64/partial_probe.asm'),'-o',str(o)],cwd=R,check=True)
 c=R/'tests/v64/partial_probe.c';S.run(['cc','-O2','-Wall','-Werror','-pthread','-c',str(c),'-o',str(d/'probe-c.o')],check=True)
 defs={l.split()[-1] for l in S.check_output(['nm','--defined-only',str(d/'probe-c.o')],text=True).splitlines() if l.strip()};und={l.split()[-1] for l in S.check_output(['nm','-u',str(o)],text=True).splitlines() if l.strip()};(d/'stubs.c').write_text('#include <stdlib.h>\n#include <stdio.h>\n#include <stdint.h>\n'+'\n'.join(f'__attribute__((ms_abi)) uintptr_t {n}(void){{fprintf(stderr,"unexpected Win32 shim: {n}\\n");abort();}}' for n in sorted(und-defs)));S.run(['cc','-O2','-pthread','-no-pie',str(d/'probe-c.o'),str(d/'stubs.c'),str(o),'-o',str(d/'test')],check=True)
 paths=[]
 for w,h,bpp,top in [(3840,2160,24,False),(2160,3840,32,True)]:
  c=bpp//8;x=np.arange(w)[None,:];y=np.arange(h)[:,None];a=np.empty((h,w,c),np.uint8);a[:,:,0]=(x+y)%256;a[:,:,1]=(x//7+y//3)%256;a[:,:,2]=((x//13+y//17)%2)*180+35
  if c==4:a[:,:,3]=(x+y)%256
  # Prefix deliberately has no ambiguous Pi/JAST marker; other inputs
  # with 0x1A then no NUL in prefix correctly decline to whole read.
  a[0 if top else -1,:128]=0
  stride=(w*c+3)&~3;data=np.zeros((h,stride),np.uint8);data[:,:w*c]=(a if top else a[::-1]).reshape(h,w*c);raw=data.tobytes();f=d/f'fake-{w}.bmp';f.write_bytes(struct.pack('<2sIHHI',b'BM',54+len(raw),0,0,54)+struct.pack('<IiiHHIIiiII',40,w,-h if top else h,1,bpp,0,len(raw),0,0,0,0)+raw);paths.append(f)
 S.run([str(d/'test'), *map(str,paths)],check=True,timeout=60)
