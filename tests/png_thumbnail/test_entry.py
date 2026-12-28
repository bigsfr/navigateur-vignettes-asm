"""Actual top-level production DecodeViaDecoder and MakeThumb with Win32 ABI shims."""
from pathlib import Path
import tempfile,subprocess as S
import numpy as np
from PIL import Image
R=Path(__file__).resolve().parents[2];s=(R/'main.asm').read_text()
defs='\n'.join(x for x in s.splitlines() if x.startswith('%define ') and x.split()[1] in {'WORKER_LIMIT','WORKER_MASK','WORKER_STORAGE','E_PATH','E_JOB_SIZE','E_JOB_GEN','E_ALPHA','PIXEL_MAX','MEM_COMMIT','MEM_RESERVE','MEM_RELEASE','PAGE_READWRITE'})
a='bits 64\ndefault rel\n'+defs+'''
%define JXL_DC_PREVIEW_EXPERIMENT 1
global DirectDecode
extern generation,thumbSize,threadWorkPtr,threadWorkCap,threadPixPtr,threadPixCap,threadFileBufPtr,threadFileBufCap,threadBudgetUnits,threadBudgetDeadline,scratch,usResize,resizeCount
extern GetTickCount64,VirtualAlloc,VirtualFree,lstrlenA,NowUs,SetPhase,GetDC,CreateCompatibleBitmap,SetDIBits,DeleteObject,ReleaseDC
section .text
; This harness invokes PNG only. Production compares decoder function
; addresses for dispatch; the distinct unreachable Amiga entry is required.
DecodeRetroAmigaNative:
 ud2
DirectDecode:
 push rbp
 mov rbp,rsp
 push rsi
 push rdi
 sub rsp,48
 mov r9d,'P'
 lea rax,[DecodePngNative]
 mov [rsp+32],rax
 call DecodeViaDecoder
 add rsp,48
 pop rdi
 pop rsi
 pop rbp
 ret
'''
for begin,end in [('MakeThumb:','; ReadWhole('),('BgraToBitmap:','; CacheLoad('),('EnsureThreadBuffers:','; ReadHead('),('IsExtIn:','; DecodeFormatsNative'),('ScratchBuf:','; BuildExtHash'),('ThumbJobCurrent:','CacheKey:')]:
  pos=s.index(begin);a+=s[pos:s.index(end,pos)]
a+='%include "thumb_checker.inc"\n%include "thumb_job.inc"\nsection .data\n'+s[s.index('szExtPngOnly db'):s.index('; IsExtIn(')]
a+='section .text\n%include "decoders.inc"\n%include "jpeg-perf-v42.inc"\n%include "jpeg-perf-v43.inc"\n%include "thumb_resize92.inc"\n%include "bmpfix.inc"\nsection .note.GNU-stack noalloc noexec nowrite progbits\n'
with tempfile.TemporaryDirectory() as td:
  p=Path(td);(p/'h.asm').write_text(a)
  S.run(['nasm','-I',str(R)+'/', '-f','elf64',str(p/'h.asm'),'-o',str(p/'h.o')],check=True)
  S.run(['cc','-O2','-Wall','-Werror','-no-pie',str(R/'tests/png_thumbnail/entry.c'),str(p/'h.o'),'-o',str(p/'h')],check=True)
  for w,h in [(513,301),(3840,2160),(4096,4096)]:
    x=np.arange(w)[None,:];y=np.arange(h)[:,None]
    arr=np.empty((h,w,4),np.uint8);arr[:,:,0]=(x+y)%256;arr[:,:,1]=(x//7+y//3)%256;arr[:,:,2]=(x//13*31+y//17)%256;arr[:,:,3]=(x*3+y*5)%256
    f=p/'photo.png';Image.fromarray(arr,'RGBA').save(f,compress_level=1)
    r=S.run([str(p/'h'),str(f)],capture_output=True,text=True)
    print(r.stdout,r.stderr)
    if r.returncode:
      import re
      m=re.search(r'RIP ([0-9a-f]+)',r.stderr)
      if m:
        rip=int(m[1],16)
        lines=S.check_output(['nm','-n',str(p/'h')],text=True).splitlines()
        print('closest symbols:',*[x for x in lines if x.split()[0].isalnum() and len(x.split()[0])==16 and abs(int(x.split()[0],16)-rip)<128],sep='\n')
        print(S.check_output(['objdump','-d','--start-address='+str(rip-24),'--stop-address='+str(rip+24),str(p/'h')],text=True))
      raise SystemExit(r.returncode)
  print('PASS: production PNG dispatch, retry, immutable job size, source metadata, final pixels/flags and scratch ownership')
