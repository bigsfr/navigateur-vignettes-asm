import pathlib as P, subprocess as S,tempfile,os,sys
from PIL import Image
R=P.Path(__file__).resolve().parents[2]
with tempfile.TemporaryDirectory() as td:
 d=P.Path(td);o=d/'a.o'
 if len(sys.argv)>1:
  # Reuse an exact candidate full profile object, promoting only symbol classes for harness.
  exports='MaybeTrimWorkerBuffers TrimWorkerBuffers threadWorkPtr threadPixPtr threadFileBufPtr EnsureThreadBuffers FileBufEnsure GrowBuffer'.split();S.run(['objcopy',*[f'--globalize-symbol={n}' for n in exports],sys.argv[1],str(o)],check=True)
 else:S.run(['nasm','-f','elf64','-I',str(R)+'/',str(R/'tests/v62/trim_probe.asm'),'-o',str(o)],cwd=R,check=True)
 S.run(['cc','-O2','-Wall','-Werror','-pthread','-c',str(R/'tests/v62/trim_probe.c'),'-o',str(d/'c.o')],check=True)
 defs={l.split()[-1] for l in S.check_output(['nm','--defined-only',str(d/'c.o')],text=True).splitlines() if l.strip()};und={l.split()[-1] for l in S.check_output(['nm','-u',str(o)],text=True).splitlines() if l.strip()};(d/'stubs.c').write_text('#include <stdlib.h>\n#include <stdio.h>\n#include <stdint.h>\n'+'\n'.join(f'__attribute__((ms_abi)) uintptr_t {n}(void){{fprintf(stderr,"unexpected Win32 shim: {n}\\n");abort();}}' for n in sorted(und-defs)));S.run(['cc','-O2','-pthread','-no-pie',str(d/'c.o'),str(d/'stubs.c'),str(o),'-o',str(d/'test')],check=True)
 # Top-level BMP source, exact synthetic pixel gradient, size triggers all three large buffers.
 Image.new('RGB',(3840,2160),(19,83,147)).save(d/'large.bmp');Image.new('RGB',(320,200),(98,123,42)).save(d/'small.bmp');S.run([str(d/'test'),str(d),str(d/'large.bmp'),str(d/'small.bmp')],check=True,timeout=60)
