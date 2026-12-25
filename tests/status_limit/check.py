"""Verify actual UpdateStatus branch dispatch with Win64 calling convention.
Linux x86-64, GCC, NASM. No UI dependencies.
"""
from pathlib import Path
import tempfile,subprocess,re,os
root=Path(__file__).resolve().parents[2]
src=(root/'main.asm').read_text()
body=src.split('\nUpdateStatus:',1)[1].split('\nLayout:',1)[0]
vars=set(re.findall(r'\[(\w+)\]',body)) - {'rbp','rsp'}
formats={x for x in vars if x.startswith('szFmtStatus')}
data='\n'.join(re.findall(r'^szFmtStatus[^\n]+',src,re.M))
version=re.search(r'^%define APP_VERSION.*$',src,re.M)[0]
asm='bits 64\ndefault rel\n'+version+'\nsection .text\nglobal UpdateStatus\nextern wsprintfA, GetTickCount64, SetWindowTextA\nUpdateStatus:'+body+'\nsection .data\n'+data+'\n'
for name in formats: asm+='global '+name+'\n'
asm+='section .bss\n'
for name in vars-formats: asm+='alignb 8\nglobal '+name+'\n'+name+': resb 320\n'
asm+='section .note.GNU-stack noalloc noexec nowrite progbits\n'
with tempfile.TemporaryDirectory() as tmp:
    (Path(tmp)/'status.asm').write_text(asm)
    subprocess.run([os.environ.get('NASM','nasm'),'-f','elf64','status.asm','-o','status.o'],cwd=tmp,check=True)
    subprocess.run(['cc','-Wall','-Werror','-no-pie',str(Path(__file__).with_name('status.c')),'status.o','-o','test'],cwd=tmp,check=True)
    subprocess.run(['./test'],cwd=tmp,check=True)
