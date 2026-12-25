"""Run extracted NASM publication/eviction sequences on Linux x86-64.
Tests Windows x64 calling convention and concurrent ownership, without GDI.
"""
import os
from pathlib import Path
import tempfile
import subprocess
import re
root=Path(__file__).resolve().parents[2]
src=(root/'main.asm').read_text()
worker=src.split('\nThumbWorker:',1)[1]
evict=src.split('\nEvictThumbs:',1)[1].split('\nThumbWorker:',1)[0]
pub=worker.split('.firstdone:\n',1)[1].split('    cmp dword [firstThumbMs]',1)[0]
rel=evict.split('    mov qword [rcx+E_THUMB],0\n',1)[1].split('    inc qword [rbp-8]',1)[0]
assert pub.index('[cacheBytes]') < pub.index('[rcx+E_STATE]')
assert rel.index('[cacheBytes]') < rel.index('[rcx+E_STATE]')
defs='\n'.join(re.findall(r'^%define (?:E_STATE|E_THUMB)\s+.*$',src,re.M))
pub=pub.replace('    mov rcx,[rbp-32]\n','',1).replace('mov rdx,[rbp-16]','xor edx,edx')
rel=rel.replace('mov rdx,[rbp-40]','xor edx,edx')
rel=rel.replace('    mov rax,[rbp-56]', '    mov eax,[rcx+328]\n    imul eax,[rcx+332]\n    shl rax,2')
asm='bits 64\ndefault rel\n'+defs+'''
section .text
global PublishReady, ReleaseReady
PublishReady:
'''+pub+''' ret
ReleaseReady:
 mov qword [rcx+E_THUMB],0
'''+rel+''' ret
section .bss
alignb 8
global readyCount, doneCount, cacheBytes, residentBits
readyCount: resd 1
doneCount: resd 1
cacheBytes: resq 1
residentBits: resq 1
section .note.GNU-stack noalloc noexec nowrite progbits
'''
offsets={k:int(v,0) for k,v in re.findall(r'^%define (E_STATE|E_THUMB)\s+(\d+)',src,re.M)}
assert len(offsets)==2
with tempfile.TemporaryDirectory() as tmp:
    path=Path(tmp); (path/'test.asm').write_text(asm)
    subprocess.run([os.environ.get('NASM','nasm'),'-f','elf64','test.asm','-o','test.o'],cwd=tmp,check=True)
    subprocess.run(['cc','-O2','-Wall','-Wextra','-Werror','-pthread','-no-pie',*[f'-D{k}={v}' for k,v in offsets.items()],str(Path(__file__).with_name('stress.c')),'test.o','-o','test'],cwd=tmp,check=True)
    subprocess.run(['./test'],cwd=tmp,check=True)
