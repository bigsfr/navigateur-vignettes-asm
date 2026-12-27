"""Execute the actual NASM scroll functions against a Win64-ABI Win32 shim.
Linux x64 with NASM/GCC. Compare final geometry, position, redraw and call count.
usage: python tests/scroll90_contract.py BASE_SOURCE CANDIDATE_SOURCE NEW_WORK
"""
from pathlib import Path
import csv, subprocess, sys
base,new,work=map(lambda x:Path(x).resolve(),sys.argv[1:]);work.mkdir()
c=Path(__file__).with_name('scroll90_shim.c')
def extract(src):
 s=(src/'main.asm').read_text(encoding='utf-8')
 a=s[s.index('Cols:'):s.index('; RecalcGrid :')]
 b=s[s.index('\nApplyScroll:\n')+1:s.index('; EnsureVisible :')]
 return a+b
defs="""bits 64
default rel
global HarnessUpdate,HarnessApply,HarnessPaint
extern count,gridCols,gridRows,gridPageRows,thumbSize,gridStartX,maxScrollY,scrollY,wheelStuckLogged,dirtyValid,hwndGrid
extern scrollPubHwnd,scrollPubWidth,scrollPubRange,scrollPubPage,scrollPubCount,scrollPubThumb,scrollPubCols,scrollPubPos
extern GetClientRect,SetScrollInfo,SetScrollPos,InvalidateRect
%define GRID_MARGIN 8
%define CELL_W_EXTRA 16
%define CELL_H_EXTRA 40
%define SB_VERT 1
%define SIF_RANGE 1
%define SIF_PAGE 2
%define SIF_POS 4
section .text
; The previous UpdateScroll clobbered nonvolatile RDI. Preserve it in the
; harness wrapper for both revisions; no change to the tested scroll logic.
HarnessUpdate:
 push rdi
 sub rsp,32
 call UpdateScroll
 add rsp,32
 pop rdi
 ret
HarnessPaint:
 push rdi
 sub rsp,32
 call PAINT_UPDATE
 add rsp,32
 pop rdi
 ret
HarnessApply:
 push rdi
 sub rsp,32
 call ApplyScroll
 add rsp,32
 pop rdi
 ret
"""
rows=[]
for i,src in enumerate((base,new)):
 a=work/f'{i}.asm';obj=work/f'{i}.o';exe=work/f'probe{i}';code=extract(src);a.write_text(defs.replace('PAINT_UPDATE','UpdateScrollForPaint' if 'UpdateScrollForPaint:' in code else 'UpdateScroll')+code+'\nsection .note.GNU-stack noalloc noexec nowrite progbits\n')
 subprocess.run(['nasm','-f','elf64',str(a),'-o',str(obj)],check=True)
 subprocess.run(['cc','-O2','-no-pie',str(c),str(obj),'-o',str(exe)],check=True)
 text=subprocess.check_output([str(exe)],text=True);(work/f'{i}.csv').write_text(text)
 rows.append(list(csv.reader(text.splitlines())))
assert len(rows[0])==len(rows[1]) and len(rows[0])>30000
for a,b in zip(*rows):
 assert a[:-2]==b[:-2],(a,b)
oldcalls=[sum(int(r[-2])+int(r[-1]) for r in rows[i][1:]) for i in (0,1)]
infos=[sum(int(r[-2]) for r in rows[i][1:]) for i in (0,1)]
poses=[sum(int(r[-1]) for r in rows[i][1:]) for i in (0,1)]
print(len(rows[0])-1,'exact scroll states, scroll range/page, position and redraw. SetScrollInfo',infos,'SetScrollPos',poses,'total',oldcalls)
assert oldcalls[1]<oldcalls[0]
