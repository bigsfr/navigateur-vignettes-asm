"""Actual NASM queue; compare V74 and V75. Writer shim saves bytes to files, not Windows GDI."""
from pathlib import Path
import tempfile,subprocess as S,sys
R=Path(__file__).resolve().parents[2];s=(R/'main.asm').read_text()
defs='\n'.join(x for x in s.splitlines() if x.startswith('%define ') and x.split()[1] in {'ENTRY_SIZE','E_THUMB','E_PATH','E_JOB_SIZE','E_JOB_GEN'})
h='bits 64\ndefault rel\n'+defs+'\nextern VirtualAlloc,VirtualFree\nglobal CacheAsyncTrim,cacheAsyncBytes,cacheAsyncAllocFails,CacheAsyncPush,CacheAsyncTake,CacheAsyncRelease,cacheAsyncQueued,cacheAsyncDrops\n'
with tempfile.TemporaryDirectory() as td:
 d=Path(td)
 for mode,inc in [('V74',Path(sys.argv[1]) if len(sys.argv)>1 else R/'tests/performance/cache_async_v74.inc'),('V75',R/'cache_async.inc')]:
  (d/'q.asm').write_text(h+inc.read_text().split('; Normal .v18 reserved')[0]+'\nsection .note.GNU-stack noalloc noexec nowrite progbits\n')
  S.run(['nasm','-f','elf64',str(d/'q.asm'),'-o',str(d/'q.o')],check=True)
  S.run(['cc','-O2','-Wall','-Werror','-pthread',str(R/'tests/performance/burst_v75.c'),str(d/'q.o'),'-o',str(d/'q')],check=True)
  S.run([str(d/'q'),mode,td],check=True)
