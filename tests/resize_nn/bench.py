"""Execute the nearest-neighbor loops from main.asm (Linux x64 AVX2).
The old version is supplied by git show of the pinned parent.
"""
from pathlib import Path
import tempfile,subprocess,os,sys
root=Path(__file__).resolve().parents[2]
base='684bc2f94b745cdd5bc3977bd5ef49a1a90194c1'
old=subprocess.check_output(['git','show',base+':main.asm'],cwd=root,text=True)
new=(root/'main.asm').read_text()
def extract(s,name):
    b=s.split('\nMakeThumb:',1)[1].split('\n.table:',1)[0].split('\n.nearest:',1)[1]
    return f'''global {name}
{name}:
 push rbp
 mov rbp,rsp
 sub rsp,4352
 mov [rbp-270],rsi
 mov [rbp-278],rdi
 mov [rbp-8],rcx
 mov [rbp-16],rdx
 mov [rbp-24],r8
 mov [rbp-56],r9
 mov rax,[rbp+48]
 mov [rbp-32],rax
 mov rax,[rbp+56]
 mov [rbp-40],rax
.nearest:
'''+b+'''
.ydone:
 mov rsi,[rbp-270]
 mov rdi,[rbp-278]
 leave
 ret
'''
asm='bits 64\ndefault rel\nsection .text\n'+extract(old,'old_nn')+extract(new,'new_nn')+'\nsection .note.GNU-stack noalloc noexec nowrite progbits\n'
with tempfile.TemporaryDirectory() as tmp:
    (Path(tmp)/'test.asm').write_text(asm)
    subprocess.run([os.environ.get('NASM','nasm'),'-f','elf64','test.asm','-o','test.o'],cwd=tmp,check=True)
    subprocess.run(['cc','-O2','-Wall','-Werror','-no-pie',str(Path(__file__).with_name('bench.c')),'test.o','-o','test'],cwd=tmp,check=True)
    subprocess.run(['./test'],cwd=tmp,check=True)
