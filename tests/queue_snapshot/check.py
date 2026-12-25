"""Execute actual NASM queue claim/publication logic (Linux x86-64, GCC/NASM)."""
from pathlib import Path
import tempfile,subprocess,re,os
root=Path(__file__).resolve().parents[2]
src=(root/'main.asm').read_text()
a=src.index('\nWindowBounds:')
b=src.index('%include "resident_wake.inc"',a)
defs='\n'.join(re.findall(r'^%define (?:DECODE_ALL_MAX|WINDOW_MAX)\s+.*$',src,re.M))
asm='bits 64\ndefault rel\n'+defs+'\nsection .text\nglobal ClaimQueueIndex,PublishQueueBounds\n'+src[a:b]+'''
WorkerWakeAll: ret
section .bss
alignb 8
global queueTicket, visStart, visEnd, count, windowGen, queueCount
queueTicket: resq 1
visStart: resd 1
visEnd: resd 1
count: resd 1
queueCount: resd 1
windowGen: resd 1
section .note.GNU-stack noalloc noexec nowrite progbits
'''
# Force a publication between old bounds read and CAS, once. This executes the
# production CAS/retry logic against a deterministic race, rather than relying
# only on timing or a model of the code.
race=asm.replace('    lock cmpxchg [queueTicket],rdx','''
    cmp dword [raceOnce],1
    jne .cas
    mov dword [raceOnce],0
    mov [rbp-32],rax
    mov [rbp-40],rdx
    mov [rbp-48],r9
    mov ecx,800
    mov edx,864
    call PublishQueueBounds
    mov rax,[rbp-32]
    mov rdx,[rbp-40]
    mov r9,[rbp-48]
.cas:
    lock cmpxchg [queueTicket],rdx''')+'\nsection .bss\nglobal raceOnce\nraceOnce: resd 1\n'
for inject,text in ((0,asm),(1,race)):
    with tempfile.TemporaryDirectory() as tmp:
        (Path(tmp)/'queue.asm').write_text(text)
        subprocess.run([os.environ.get('NASM','nasm'),'-f','elf64','queue.asm','-o','queue.o'],cwd=tmp,check=True)
        subprocess.run(['cc','-O2','-Wall','-Werror','-pthread','-no-pie',f'-DINJECT={inject}',str(Path(__file__).with_name('queue.c')),'queue.o','-o','test'],cwd=tmp,check=True)
        subprocess.run(['./test'],cwd=tmp,check=True)
