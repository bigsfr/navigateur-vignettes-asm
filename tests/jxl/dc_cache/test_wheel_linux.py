#!/usr/bin/env python3
"""Native Linux test of exact unchanged GridProc wheel arithmetic (MS ABI)."""
import pathlib as p,subprocess as s,tempfile,re
ROOT=p.Path(__file__).resolve().parents[3]
with tempfile.TemporaryDirectory() as td:
 t=p.Path(td);src=(ROOT/'main.asm').read_text();extra=int(re.search(r'%define CELL_H_EXTRA (\d+)',src)[1]);grid=src[src.index('GridProc:'):]
 scroll=grid[grid.index('    mov ecx,[thumbSize]',grid.index('.wheel:')):grid.index('    mov [rbp-64],rax',grid.index('.wheel:'))]
 zoom=grid[grid.index('    movsxd rax,dword [zoomRem]',grid.index('.zoom:')):grid.index('    test rax,rax',grid.index('.zoom:'))]
 assert 'call WheelTarget' in grid and 'call StartZoomScan' in grid
 asm=f'BITS 64\ndefault rel\n%define CELL_H_EXTRA {extra}\nsection .data\nthumbSize dd 160\nwheelRem dd 0\nzoomRem dd 0\nsection .text\nglobal ScrollStep,ZoomStep\n'
 def wrap(name,body,rem):return f'{name}:\n push rbp\n mov rbp,rsp\n sub rsp,64\n mov [thumbSize],r8d\n movsxd rcx,ecx\n mov [rbp-40],rcx\n mov [{rem}],edx\n'+body+f'\n movsxd rdx,dword [{rem}]\n shl rdx,32\n mov eax,eax\n or rax,rdx\n leave\n ret\n'
 (t/'wheel.asm').write_text(asm+wrap('ScrollStep',scroll,'wheelRem')+wrap('ZoomStep',zoom,'zoomRem')+'section .note.GNU-stack noalloc noexec nowrite progbits\n')
 (t/'wheel.c').write_text(r'''
#include <stdint.h>
#include <stdio.h>
#include <assert.h>
#define MS __attribute__((ms_abi))
extern MS uint64_t ScrollStep(int32_t,int32_t,int32_t),ZoomStep(int32_t,int32_t,int32_t);
static uint32_t r=44;static uint32_t rnd(){r=r*1664525u+1013904223u;return r;}
int main(){for(int i=0;i<1010;i++){int delta=(int)(rnd()%1921)-960,rem=(int)(rnd()%239)-119,size=64+(rnd()%13)*16;
 uint64_t z=i<505?ScrollStep(delta,rem,size):ZoomStep(delta,rem,size);int x=i<505?delta*(size+40)*3+rem:delta+rem;
 assert((int32_t)z==x/120&&(int32_t)(z>>32)==x%120);}
 puts("1010/1010 exact PR12 wheel signed arithmetic cases preserved");}
''')
 s.run(['nasm','-f','elf64',str(t/'wheel.asm'),'-o',str(t/'wheel.o')],check=True)
 s.run(['cc','-O2',str(t/'wheel.c'),str(t/'wheel.o'),'-o',str(t/'wheel')],check=True);s.run([str(t/'wheel')],check=True)
