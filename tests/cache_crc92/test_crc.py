#!/usr/bin/env python3
"""Actual production NASM CRC32C. Linux x64/Win64 ABI, no GUI/PC claim."""
from pathlib import Path
import os,re,subprocess as S,tempfile
R=Path(__file__).resolve().parents[2]
# Independently regenerate each column and verify all 1024 table entries.
p=0x82f63b78
cols=[]
for j in range(32):
    n=1<<j
    for _ in range(4096):n=(n>>1)^((n&1)*p)
    cols.append(n)
actual=[int(x,16) for x in re.findall(r'0x[0-9a-f]{8}',(R/'cache_crc92_shift512.inc').read_text())]
want=[]
for k in range(4):
    for i in range(256):
        n=0
        for j in range(8):
            if i>>j&1:n^=cols[k*8+j]
        want.append(n)
assert actual==want
src=(R/'jxl_dc_cache_format.inc').read_text();prod=src[src.index('DCCacheCRC:'):src.index('; DCCachePack')]
# Keep old serial instructions in test harness only; portable bit oracle is in C.
ref='''CRCSerial:
 mov eax,-1
.q:cmp rdx,8
 jb .byte
 crc32 rax,qword [rcx]
 add rcx,8
 sub rdx,8
 jmp .q
.byte:test rdx,rdx
 jz .done
 crc32 eax,byte [rcx]
 inc rcx
 dec rdx
 jmp .byte
.done:not eax
 ret
'''
with tempfile.TemporaryDirectory(prefix='crc92-') as name:
 d=Path(name);a=d/'crc.asm';a.write_text('bits 64\ndefault rel\nsection .text\nglobal DCCacheCRC,CRCSerial\n'+ref+prod+'\nsection .note.GNU-stack noalloc noexec nowrite progbits\n');nasm=os.environ.get('NASM','nasm')
 S.run([nasm,'-f','elf64','-I',str(R)+'/',str(a),'-o',str(d/'crc.o')],check=True)
 S.run([nasm,'-f','win64','-I',str(R)+'/',str(a),'-o',str(d/'crc.obj')],check=True)
 S.run(['cc','-O3','-Wall','-Wextra','-Werror',str(Path(__file__).with_name('verify.c')),str(d/'crc.o'),'-o',str(d/'test')],check=True)
 S.run([str(d/'test')],check=True)
