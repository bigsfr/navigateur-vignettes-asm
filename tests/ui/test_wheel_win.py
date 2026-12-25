#!/usr/bin/env python3
"""Windows: execute exact GridProc wheel arithmetic as native NASM x64."""
import argparse,ctypes as C,pathlib as P,random,re,subprocess as S,tempfile,_ctypes
ROOT=P.Path(__file__).resolve().parents[2]
def main():
 ap=argparse.ArgumentParser();ap.add_argument('--nasm',required=True);ap.add_argument('--link',required=True);ap.add_argument('--source',type=P.Path,default=ROOT/'main.asm');ap.add_argument('--expect-defect',action='store_true');a=ap.parse_args()
 src=a.source.read_text(encoding='utf-8');src=src[src.index('%define CELL_H_EXTRA'):]
 extra=int(re.search(r'%define CELL_H_EXTRA (\d+)',src)[1]);grid=src[src.index('GridProc:'):];scroll=grid[grid.index('    mov ecx,[thumbSize]',grid.index('.wheel:')):grid.index('    mov [rbp-64],rax',grid.index('.wheel:'))];zoom=grid[grid.index('    mov',grid.index('.zoom:')+1):grid.index('    test rax,rax',grid.index('.zoom:'))]
 # Skip comment / beginning of actual accumulator; exact source instructions.
 if 'movsxd rax,dword [zoomRem]' in zoom:zoom=zoom[zoom.index('    movsxd rax,dword [zoomRem]'):]
 else:zoom=zoom[zoom.index('    mov eax,[zoomRem]'):]
 common=f'BITS 64\ndefault rel\n%define CELL_H_EXTRA {extra}\nsection .data\nthumbSize dd 160\nwheelRem dd 0\nzoomRem dd 0\nsection .text\nglobal ScrollStep,ZoomStep\n'
 def wrap(name,body,rem):
  return f'{name}:\n push rbp\n mov rbp,rsp\n sub rsp,64\n mov [thumbSize],r8d\n movsxd rcx,ecx\n mov [rbp-40],rcx\n mov [{rem}],edx\n'+body+f'\n movsxd rdx,dword [{rem}]\n shl rdx,32\n mov eax,eax\n or rax,rdx\n leave\n ret\n'
 with tempfile.TemporaryDirectory() as td:
  t=P.Path(td);(t/'wheel.asm').write_text(common+wrap('ScrollStep',scroll,'wheelRem')+wrap('ZoomStep',zoom,'zoomRem'),encoding='ascii')
  S.run([a.nasm,'-f','win64',str(t/'wheel.asm'),'-o',str(t/'wheel.obj')],check=True)
  S.run([a.link,'/nologo','/dll','/noentry','/machine:x64','/out:'+str(t/'wheel.dll'),'/export:ScrollStep','/export:ZoomStep',str(t/'wheel.obj')],check=True)
  lib=C.WinDLL(str(t/'wheel.dll'));rng=random.Random(44);n=bad=0
  for name in ['ScrollStep','ZoomStep']:
   f=getattr(lib,name);f.argtypes=[C.c_int32,C.c_int32,C.c_int32];f.restype=C.c_uint64
   cases=[(-15,-60,144),(15,-60,144),(-15,0,160),(-120,0,160),(-15,-15,160)]+[(rng.randint(-960,960),rng.randint(-119,119),rng.randrange(64,257,16)) for _ in range(500)]
   for delta,rem,size in cases:
    result=f(delta,rem,size);actual=(C.c_int32(result&0xffffffff).value,C.c_int32(result>>32).value)
    x=delta*(size+extra)*3+rem if name=='ScrollStep' else delta+rem
    q=abs(x)//120*(1 if x>=0 else -1);expected=(q,x-q*120);n+=1
    if actual!=expected:
     bad+=1
     if bad<=4:print(name,delta,rem,size,'actual',actual,'expected',expected)
  del f;_ctypes.FreeLibrary(lib._handle);print(f'{n-bad}/{n} signed wheel cases; {bad} mismatches')
  assert (bad>0 if a.expect_defect else bad==0)
if __name__=='__main__':main()
