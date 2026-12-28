#!/usr/bin/env python3
"""Cloud/native-independent checks of actual NASM snapshot and integration.
No Windows calls, files/photos, installer or repository changes.
Requires NASM, gcc, nm and Linux x86-64.
"""
from pathlib import Path
import tempfile,subprocess,re,shutil
root=Path(__file__).resolve().parents[1]
src=(root/'main.asm').read_text()
inc=(root/'paint_final91.inc').read_text()
p=src[src.index('PaintGrid:'):src.index('; WheelTarget(')]
assert p.index('.visdone:')<p.index('call PaintFinalSnapshot')<p.index('.loop:')
assert p.index('.blitdone:')<p.index('mov dword [rbp-636],1',p.index('.blitdone:'))<p.index('.blitsucceeded:')
final=p[p.index('.cellslogdone:'):p.index('.finaldone:')]
order=['cmp dword [rbp-632],1','cmp dword [rbp-636],0','call GetClientRect','cmp eax,[rbp-24]','cmp eax,[rbp-32]','call PaintFinalSnapshot','call PaintFinalMatch','cmp eax,[paintVisTotal]','mov [finalPaintGen],eax']
assert [final.index(x) for x in order]==sorted(final.index(x) for x in order)
assert src.count('mov [finalPaintGen],eax')==1
sc=src[src.index('.scandone:',src.index('WndProc:')):src.index('.scanignored:',src.index('.scandone:',src.index('WndProc:')))]
assert sc.index('call RecalcGrid')<sc.index('call ApplyScroll')<sc.index('mov dword [zoomApplyGen],0')<sc.index('mov [uiScanDoneGen],eax')
assert 'cmp dword [needPaint],0\n    je .finalcheck\n.statuschg:' in src
assert 'call PaintFinalMayRetry' in src
assert not re.search(r'^%define PF_',inc,re.M),'profile macro collision'
assert '%include "paint_final91.inc"' in src
assert 'cmp dword [r10+PFINAL91_COUNT],DECODE_ALL_MAX\n    ja .window' in inc
assert 'cmp eax,MAXENT' in inc
print('Integration static PASS: pre/post order, BitBlt failure gate, single final marker, UI completion, timer and profile namespace')
with tempfile.TemporaryDirectory(prefix='v91-harness-') as name:
 d=Path(name);asm=root/'tests/harness_paint_final91.asm';c=root/'tests/harness_paint_final91.c'
 subprocess.run(['nasm','-f','elf64','-I',str(root)+'/',str(asm),'-o',str(d/'h.o')],check=True)
 subprocess.run(['gcc','-O2','-Wall','-Wextra','-Werror','-no-pie',str(c),str(d/'h.o'),'-o',str(d/'h')],check=True)
 subprocess.run([str(d/'h')],check=True)
 subprocess.run(['nasm','-f','win64','-I',str(root)+'/',str(asm),'-o',str(d/'h.obj')],check=True)
print('Win64 harness assembles; no Windows/GDI contract implied.')
