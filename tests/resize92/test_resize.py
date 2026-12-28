#!/usr/bin/env python3
"""Actual V92 bilinear loops + optional exact V91 baseline. Win64 ABI/Linux."""
from pathlib import Path as P
import os,subprocess as S,tempfile,sys
R=P(__file__).resolve().parents[2];H=P(__file__).resolve().parent
new=(R/'main.asm').read_text();base=P(sys.argv[1]).resolve() if len(sys.argv)>1 else R
old=(base/'main.asm').read_text();nasm=os.environ.get('NASM','nasm')
def wrap(s,name):
 b=s.split('\nMakeThumb:',1)[1].split('\n.ydone:',1)[0].split('\n.table:',1)[1]
 return f'''global {name}
{name}:
 push rbp
 mov rbp,rsp
 sub rsp,4352
 mov [rbp-288],rsi
 mov [rbp-296],rdi
 mov rax,[rbp+64]
 mov [rbp-88],rax
 mov [rbp-8],rcx
 mov [rbp-16],rdx
 mov [rbp-24],r8
 mov [rbp-56],r9
 mov rax,[rbp+48]
 mov [rbp-32],rax
 mov rax,[rbp+56]
 mov [rbp-40],rax
.table:
'''+b+'''
.ydone:
 vzeroupper
 mov rsi,[rbp-288]
 mov rdi,[rbp-296]
 leave
 ret
'''
helper=(R/'decoders.inc').read_text().split('\nThumbAlphaMix4:',1)[1].split('\n; PngThumbAxis',1)[0]
with tempfile.TemporaryDirectory(prefix='resize92-') as name:
 d=P(name);asm=d/'test.asm';asm.write_text('bits 64\ndefault rel\n%define E_ALPHA 300\nsection .text\nglobal ThumbOpaqueRow92\n%include "thumb_resize92.inc"\nThumbAlphaMix4:'+helper+'\n'+wrap(old,'old_bl')+wrap(new,'new_bl')+'\nsection .note.GNU-stack noalloc noexec nowrite progbits\n')
 S.run([nasm,'-f','elf64','-I',str(R)+'/',str(asm),'-o',str(d/'test.o')],check=True)
 for src in ('row_check.c','full_check.c'):
  exe=d/src.replace('.c','');S.run(['cc','-O3','-Wall','-Wextra','-Werror','-no-pie',str(H/src),str(d/'test.o'),'-o',str(exe)],check=True);S.run([str(exe)],check=True)
