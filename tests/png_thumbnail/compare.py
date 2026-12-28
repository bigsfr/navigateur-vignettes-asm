"""Actual Win64 ABI PNG decoder + historical MakeThumb bilinear loop."""
from pathlib import Path
import tempfile,subprocess as S,sys,struct,zlib
import numpy as np
from PIL import Image,ImageDraw
R=Path(__file__).resolve().parents[2]
def chunk(t,d):return struct.pack('>I',len(d))+t+d+struct.pack('>I',zlib.crc32(t+d))
def raw_png(path,w,h,depth,ctype,raw,palette=None,trns=None,interlace=0):
    data=b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',w,h,depth,ctype,0,0,interlace))
    if palette is not None:data+=chunk(b'PLTE',palette)
    if trns is not None:data+=chunk(b'tRNS',trns)
    data+=chunk(b'IDAT',zlib.compress(raw,1))+chunk(b'IEND',b'')
    path.write_bytes(data)
def run():
  with tempfile.TemporaryDirectory() as td:
    d=Path(td)
    s=(R/'main.asm').read_text();b=s.split('\nMakeThumb:',1)[1].split('\n.ydone:',1)[0].split('\n.table:',1)[1]
    a='''bits 64
default rel
%define E_ALPHA 300
global DecodePngNative,DecodePngThumbNative,DecodeJpegNative
%include "decoders.inc"
%include "jpeg-perf-v42.inc"
%include "jpeg-perf-v43.inc"
%include "thumb_resize92.inc"
section .text
global legacy_resize
legacy_resize:
 push rbp
 mov rbp,rsp
 sub rsp,4352
 mov [rbp-270],rsi
 mov [rbp-278],rdi
 lea rax,[rbp-800]
 mov [rbp-88],rax
 mov dword [rax+E_ALPHA],1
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
 mov rsi,[rbp-270]
 mov rdi,[rbp-278]
 leave
 ret
section .note.GNU-stack noalloc noexec nowrite progbits
'''
    (d/'h.asm').write_text(a)
    S.run(['nasm','-I',str(R)+'/', '-f','elf64',str(d/'h.asm'),'-o',str(d/'h.o')],check=True)
    S.run(['cc','-O2','-Wall','-Werror',str(R/'tests/png_thumbnail/compare.c'),str(d/'h.o'),'-lm','-o',str(d/'h')],check=True)
    if '--captures-only' in sys.argv:
      for f in ('capture_rgb_1920x1080.png','capture_rgba_1920x1080.png','capture_rgb_3840x2160.png','capture_rgba_3840x2160.png'):
        path=R/'tests/png/corpus'/f
        assert path.is_file(), "Generate historical synthetic corpus with tests/png/gen_png.py first"
        print(f,flush=True)
        S.run([str(d/'h'),str(path),'160','256','bench'],check=True)
      return
    rng=np.random.default_rng(42)
    # all supported color types/depths, odd dimensions, packed and 16-bit
    for w,h in [(513,301),(301,513),(1025,1),(1,1025),(257,257)]:
      for ctype,depth in [(0,1),(0,2),(0,4),(0,8),(0,16),(2,8),(2,16),(3,1),(3,2),(3,4),(3,8),(4,8),(4,16),(6,8),(6,16)]:
        nchan={0:1,2:3,3:1,4:2,6:4}[ctype];stride=(w*nchan*depth+7)//8
        data=rng.integers(0,256,(h,stride),dtype=np.uint8)
        # use every PNG filter, encode actual arbitrary pixels per row
        bpp=max(1,(nchan*depth+7)//8); rows=[];prev=np.zeros(stride,dtype=np.uint8)
        for y,row in enumerate(data):
          f=y%5; v=row.astype(np.int16); b=prev.astype(np.int16); aa=np.zeros(stride,dtype=np.int16); cc=np.zeros(stride,dtype=np.int16);aa[bpp:]=v[:-bpp];cc[bpp:]=b[:-bpp]
          if f==0:p=np.zeros(stride,dtype=np.int16)
          elif f==1:p=aa
          elif f==2:p=b
          elif f==3:p=(aa+b)//2
          else:
            q=aa+b-cc;pa=abs(q-aa);pb=abs(q-b);pc=abs(q-cc);p=np.where((pa<=pb)&(pa<=pc),aa,np.where(pb<=pc,b,cc))
          rows.append(bytes([f])+(v-p).astype(np.uint8).tobytes());prev=row
        pal=bytes(rng.integers(0,256,3*(1<<depth),dtype=np.uint8)) if ctype==3 else None
        trns=bytes(rng.integers(0,256,1<<depth,dtype=np.uint8)) if ctype==3 else None
        path=d/'f.png';raw_png(path,w,h,depth,ctype,b''.join(rows),pal,trns)
        S.run([str(d/'h'),str(path),'64','80','128'],check=True)
    # large real PNG compressor chosen filters and detail patterns
    for w,h in [(1920,1080),(3840,2160),(4096,4096)]:
      x=np.arange(w)[None,:];y=np.arange(h)[:,None]
      arr=np.empty((h,w,4),np.uint8)
      arr[:,:,0]=(x*255//w+y//37)%256
      arr[:,:,1]=(y*255//h+x//61)%256
      arr[:,:,2]=((x//13+y//17)%2)*180+35
      arr[:,:,3]=(x+y)%256
      im=Image.fromarray(arr,'RGBA');draw=ImageDraw.Draw(im);draw.text((w//3,h//3),'Detail PNG 0123456789',fill=(0,0,0,255),stroke_width=1)
      path=d/f'pattern-{w}x{h}.png';im.save(path,compress_level=4)
      S.run([str(d/'h'),str(path),'80','160','256','bench'],check=True)
    m=d/'malformed.png';Image.fromarray(rng.integers(0,256,(301,513,4),dtype=np.uint8),'RGBA').save(m,compress_level=1)
    S.run([str(d/'h'),str(m),'mutate'],check=True)
    # small/near-scale + Adam7 fallback (Pillow cannot generate Adam7; use manual 7 passes)
    for w,h,inter in [(64,48,0),(300,217,0),(513,301,1)]:
      data=rng.integers(0,256,(h,w,3),dtype=np.uint8)
      if inter:
        raw=b''.join(b'\0'+data[y,x0::dx].tobytes() for x0,y0,dx,dy in [(0,0,8,8),(4,0,8,8),(0,4,4,8),(2,0,4,4),(0,2,2,4),(1,0,2,2),(0,1,1,2)] for y in range(y0,h,dy) if x0<w)
      else:raw=b''.join(b'\0'+row.tobytes() for row in data)
      p=d/'fallback.png';raw_png(p,w,h,8,2,raw,interlace=inter)
      S.run([str(d/'h'),str(p),'256','fallback'],check=True)
    # Existing JPEG DCT reduction, measured but not modified.
    for w,h in [(640,480),(1920,1088),(3840,2176)]:
      x=np.arange(w)[None,:];y=np.arange(h)[:,None]
      arr=np.empty((h,w,3),np.uint8)
      arr[:,:,0]=np.clip(110+65*np.sin(x/47)+40*np.cos(y/23),0,255)
      arr[:,:,1]=np.clip(100+45*np.sin(x/17+y/29)+rng.integers(0,20,(h,w)),0,255)
      arr[:,:,2]=((x//13+y//17)%2)*150+50
      im=Image.fromarray(arr,'RGB');ImageDraw.Draw(im).text((w//3,h//3),'JPEG TEXT 0123456789',fill=(0,0,0),stroke_width=1)
      for progressive in (False,True):
        f=d/f'jpeg-{w}-{progressive}.jpg';im.save(f,quality=88,progressive=progressive,subsampling=2)
        print('JPEG', 'progressive' if progressive else 'baseline',flush=True)
        for t in (160,256):
          S.run([str(d/'h'),str(f),'jpeg',str(w),str(h),str(t)],check=True)
    print('PASS: all non-interlaced formats, packed samples, odd dimensions, filters, large scenes, legacy fallback')
if __name__=='__main__':run()
