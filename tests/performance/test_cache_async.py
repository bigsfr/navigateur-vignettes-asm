"""Use production slot routines with 4 real threads and a simulated slow cache writer."""
from pathlib import Path
import tempfile,subprocess as S
root=Path(__file__).resolve().parents[2];s=(root/'main.asm').read_text()
defs='\n'.join(x for x in s.splitlines() if x.startswith('%define ') and x.split()[1] in {'ENTRY_SIZE','E_THUMB','E_PATH','E_JOB_SIZE','E_JOB_GEN'})
a='bits 64\ndefault rel\n'+defs+'\nextern VirtualAlloc,VirtualFree\nglobal CacheAsyncTrim,cacheAsyncBytes,cacheAsyncAllocFails,CacheAsyncPush,CacheAsyncTake,CacheAsyncRelease,cacheAsyncQueued,cacheAsyncDrops,CacheNormalPackCRC,CacheNormalValidateCRC\n%include "cache_async.inc"\nsection .note.GNU-stack noalloc noexec nowrite progbits\n'
crc=(root/'jxl_dc_cache_format.inc').read_text();a+='\nsection .text\n'+crc[crc.index('DCCacheCRC:'):crc.index('; DCCachePack')]
with tempfile.TemporaryDirectory() as d:
 p=Path(d);(p/'a.asm').write_text(a)
 S.run(['nasm','-I',str(root)+'/', '-f','elf64',str(p/'a.asm'),'-o',str(p/'a.o')],check=True)
 S.run(['cc','-O2','-Wall','-Werror','-pthread',str(root/'tests/performance/cache_async.c'),str(p/'a.o'),'-o',str(p/'a')],check=True)
 S.run([str(p/'a')],check=True)
assert 'lea rcx,[rax+CA_ENTRY]\n    call ThumbJobCurrent' in s
assert 'mov rdx,[rax+CA_PTR]' in s
assert 'call CacheAsyncPush' in s and 'call SetEvent' in s
assert 'mov dword [closing],1\n    lock inc dword [generation]\n    call WorkerWakeAll\n    mov rcx,[cacheAsyncEvent]' in s
