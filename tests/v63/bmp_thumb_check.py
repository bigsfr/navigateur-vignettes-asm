import pathlib as P, tempfile,subprocess as S,struct,sys
import numpy as np
R=P.Path(__file__).resolve().parents[2]
def run(x,**kw):return S.run(x,check=True,**kw)
with tempfile.TemporaryDirectory() as td:
 p=P.Path(td);s=(R/'main.asm').read_text();b=s.split('\nMakeThumb:',1)[1].split('\n.ydone:',1)[0].split('\n.table:',1)[1]
 a='''bits 64\ndefault rel\n%define E_ALPHA 300\nglobal DecodeBmpRleNative,DecodeBmpThumbNative\n%include "decoders.inc"\n%include "jpeg-perf-v42.inc"\n%include "jpeg-perf-v43.inc"\n%include "thumb_resize92.inc"\n%include "bmpfix.inc"\nsection .text\nglobal legacy_resize\nlegacy_resize:\n push rbp\n mov rbp,rsp\n sub rsp,4352\n mov [rbp-270],rsi\n mov [rbp-278],rdi\n mov qword [rbp-88],0\n mov [rbp-8],rcx\n mov [rbp-16],rdx\n mov [rbp-24],r8\n mov [rbp-56],r9\n mov rax,[rbp+48]\n mov [rbp-32],rax\n mov rax,[rbp+56]\n mov [rbp-40],rax\n.table:\n'''+b+'''\n.ydone:\n mov rsi,[rbp-270]\n mov rdi,[rbp-278]\n leave\n ret\nsection .note.GNU-stack noalloc noexec nowrite progbits\n'''
 (p/'h.asm').write_text(a);run(['nasm','-I',str(R)+'/', '-f','elf64',str(p/'h.asm'),'-o',str(p/'h.o')]);run(['cc','-O2','-Wall','-Werror',str(R/'tests/v63/bmp_thumb_probe.c'),str(p/'h.o'),'-o',str(p/'h')]);
 for w,h in [(513,301),(301,513),(1025,1),(1,1025),(257,257),(1920,1080),(3840,2160),(4096,4096)]:
  for bpp in (24,32):
   for top in (False,True):
    if max(w,h)>=1920 and (top or bpp==32):continue
    x=np.arange(w)[None,:];y=np.arange(h)[:,None];c=bpp//8;arr=np.empty((h,w,c),np.uint8);arr[:,:,0]=(x+y)%256;arr[:,:,1]=(x//7+y//3)%256;arr[:,:,2]=(x//13*31+y//17)%256
    if c==4:arr[:,:,3]=(x*3+y*5)%256
    stride=(w*c+3)&~3;data=np.zeros((h,stride),np.uint8);data[:,:w*c]=(arr if top else arr[::-1]).reshape(h,w*c);raw=data.tobytes();f=p/'f.bmp';f.write_bytes(struct.pack('<2sIHHI',b'BM',54+len(raw),0,0,54)+struct.pack('<IiiHHIIiiII',40,w,-h if top else h,1,bpp,0,len(raw),0,0,0,0)+raw)
    for t in (64,160,256):run([str(p/'h'),str(f),str(t)]+(['bench'] if t==160 and w>=1920 else []))
 print('all BMP selective path cases exact, guarded input/output and cap-1')
