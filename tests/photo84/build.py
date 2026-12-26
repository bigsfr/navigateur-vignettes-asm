"""Build Linux Win64-ABI probe against a specified source tree; no runtime codecs."""
from pathlib import Path
import subprocess as S,sys
def build(src,work,reuse=None):
    src=Path(src).resolve();work=Path(work).resolve();work.mkdir(exist_ok=True,parents=True)
    obj=Path(reuse) if reuse else work/'probe.o'
    if not reuse:S.run(['nasm','-f','elf64','-I',str(src)+'/',str(src/'tests/profile/probe.asm'),'-o',str(obj)],cwd=src,check=True)
    co=work/'entry.o'
    S.run(['cc','-O2','-pthread','-c',str(Path(__file__).with_name('entry.c')),'-o',str(co)],check=True)
    def names(*args):return {l.split()[-1] for l in S.check_output(['nm',*map(str,args)],text=True).splitlines() if l.strip()}
    stub=work/'stubs.c'
    stub.write_text('#include <stdlib.h>\n#include <stdio.h>\n#include <stdint.h>\n'+'\n'.join(f'__attribute__((ms_abi)) uintptr_t {x}(void){{fprintf(stderr,"unexpected Win32 shim: {x}\\n");abort();}}' for x in sorted(names('-u',obj)-names('--defined-only',co))))
    S.run(['cc','-O2','-pthread','-no-pie',str(co),str(stub),str(obj),'-o',str(work/'entry')],check=True)
if __name__=='__main__':build(*sys.argv[1:])
