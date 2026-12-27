from pathlib import Path
import sys, subprocess as S
base,cand,out = map(lambda t:Path(t).resolve(),sys.argv[1:4])
out.mkdir(exist_ok=True)
m=(cand/'main.asm').read_text(); old=(base/'main.asm').read_text()
assert (m.split('.freeold:',1)[1].split('.freedone:',1)[0] == old.split('.freeold:',1)[1].split('.freedone:',1)[0])
asm='''bits 64
default rel
section .text
extern count,entries,residentBits,DeleteObject
global resetOld,resetNew,republishZero
'''
for key in ('ENTRY_SIZE','E_THUMB','E_STATE','MAXENT','E_JOB_SIZE','E_JOB_GEN'):
 asm+=next(l for l in m.splitlines() if l.startswith('%define '+key+' '))+'\n'
for name,source in (('resetOld',old),('resetNew',m)):
 block=source[source.index('.freeall:'):source.index('.keepcount:',source.index('.freeall:'))]
 asm+=name+''':
 push rbp
 mov rbp,rsp
 sub rsp,112
 mov [rbp-64],ecx
'''+block+'''.keepcount:
 call ResidentReset
 leave
 ret
'''
asm+='\n%include "inventory_release87.inc"\n'
z=(cand/'thumb_zoom.inc').read_text()
asm+=z[z.index('ThumbZoomResetEntry:'):z.index('; Only reuse')]
z=(cand/'resident_wake.inc').read_text()
asm+=z[z.index('ResidentReset:'):z.index('; Auto-reset events')]
z=m[m.index('    ; zero entree AVX2'):]
asm+='republishZero:\n'+z[:z.index('    mov rcx,[rbp-40]')]+'    ret\nsection .note.GNU-stack noalloc noexec nowrite progbits\n'
(out/'bench.asm').write_text(asm)
import os
S.run([os.environ.get('NASM','nasm'),'-f','elf64','-I'+str(cand)+'/',str(out/'bench.asm'),'-o',str(out/'bench.o')],check=True)
S.run(['cc','-std=c11','-O2','-Wall','-Wextra','-Werror','-no-pie',str(Path(__file__).with_name('bench.c')),str(out/'bench.o'),'-o',str(out/'bench')],check=True)
