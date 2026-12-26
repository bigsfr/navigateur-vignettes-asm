"""Actual Win64 ABI eviction and worker-wake routines on POSIX test shims."""
from pathlib import Path
import tempfile,subprocess as S,sys
R=Path(__file__).resolve().parents[2];s=(R/'main.asm').read_text()
arg=sys.argv[1] if len(sys.argv)>1 else 'HEAD^'
base=Path(arg).read_text() if Path(arg).is_file() else S.check_output(['git','show',arg+':main.asm'],cwd=R,text=True)
defs='\n'.join(x for x in s.splitlines() if x.startswith('%define ') and x.split()[1] in {'WORKER_LIMIT','WORKER_MASK','WORKER_STORAGE','MAXENT','ENTRY_SIZE','E_STATE','E_THUMB','DECODE_ALL_MAX','WINDOW_MAX','MAXREADY','CACHE_RAM_MAX'})
def routine(t,label,end):
 i=t.index(label+':');return t[i:t.index(end,i)]
a='bits 64\ndefault rel\n'+defs+'''
section .text
global EvictThumbs,EvictOld,EvictThumbsTimed,EvictOldTimed,ResidentNext,ResidentReset,WorkerWakeInit,WorkerWakeAll,WorkerWait,PublishQueueBounds,ClaimQueueIndex,PublishResident
extern entries,count,readyCount,cacheBytes,scanQuiesce,paintActive,queueCount,visStart,visEnd,queueTicket,windowGen
extern residentBits,workerWakeEvents,lastEvictLogTick,szFmtEvict,DeleteObject,GetTickCount64,LogFmt4
extern CreateEventA,SetEvent,WaitForSingleObject,Sleep,visitsOld,visitsNew
'''
a+=routine(s,'WindowBounds','; ClaimQueueIndex')
a+=routine(s,'ClaimQueueIndex','; PublishQueueBounds')
a+=routine(s,'PublishQueueBounds','%include "resident_wake.inc"')
a+=(R/'resident_wake.inc').read_text()
# Instrument only the entry candidates checked (not bitset words).
a+=routine(s,'EvictThumbs','; ThumbWorker').replace('.candidate:\n','.candidate:\n    inc qword [visitsNew]\n')
a+=routine(base,'EvictThumbs','; ThumbWorker').replace('EvictThumbs:','EvictOld:').replace('.candidate:\n','.candidate:\n    inc qword [visitsOld]\n')
a+=routine(s,'EvictThumbs','; ThumbWorker').replace('EvictThumbs:','EvictThumbsTimed:')
a+=routine(base,'EvictThumbs','; ThumbWorker').replace('EvictThumbs:','EvictOldTimed:')
# Exact publication sequence, used by pthread concurrency stress.
tail=s[s.index('    lock inc dword [doneCount]',s.index('.firstdone:',s.index('ThumbWorker:'))):]
tail=tail[:tail.index('    cmp dword [firstThumbMs]')]
tail=tail.replace('    lock inc dword [doneCount]\n','').replace('mov rdx,[rbp-16]','mov rdx,r8')
a+='\nPublishResident:\n mov r8,rdx\n'+tail+' ret\nsection .note.GNU-stack noalloc noexec nowrite progbits\n'
with tempfile.TemporaryDirectory() as d:
 p=Path(d);(p/'r.asm').write_text(a)
 S.run(['nasm','-f','elf64',str(p/'r.asm'),'-o',str(p/'r.o')],check=True)
 S.run(['cc','-O2','-Wall','-Werror','-pthread','-no-pie',str(R/'tests/resident_wake/test.c'),str(p/'r.o'),'-o',str(p/'test')],check=True)
 S.run([str(p/'test')],check=True)
