"""Actual Win64 ABI buffer allocation routines; deterministic VirtualAlloc/Free failure."""
from pathlib import Path
import tempfile,subprocess as S,os
root=Path(__file__).resolve().parents[2];s=(root/'main.asm').read_text()
defs='\n'.join(x for x in s.splitlines() if x.startswith('%define ') and x.split()[1] in {'WORKER_LIMIT','WORKER_MASK','WORKER_STORAGE','MEM_COMMIT','MEM_RESERVE','MEM_RELEASE','PAGE_READWRITE'})
a='bits 64\ndefault rel\n'+defs+'\nsection .text\nglobal EnsureThreadBuffers,GrowBuffer,FileBufEnsure\nextern GetTickCount64,VirtualAlloc,VirtualFree,threadWorkPtr,threadWorkCap,threadPixPtr,threadPixCap,threadFileBufPtr,threadFileBufCap\n'+s[s.index('EnsureThreadBuffers:'):s.index('; DecodeViaDecoder',s.index('EnsureThreadBuffers:'))]+s[s.index('FileBufEnsure:'):s.index('; OpenHeadReuse',s.index('FileBufEnsure:'))]+ '\nsection .note.GNU-stack noalloc noexec nowrite progbits\n'
with tempfile.TemporaryDirectory() as d:
 p=Path(d);(p/'b.asm').write_text(a)
 S.run(['nasm','-f','elf64',str(p/'b.asm'),'-o',str(p/'b.o')],check=True)
 S.run(['cc','-O2','-Wall','-Werror',str(root/'tests/performance/buffers.c'),str(p/'b.o'),'-o',str(p/'b')],check=True)
 S.run([str(p/'b')],check=True)
