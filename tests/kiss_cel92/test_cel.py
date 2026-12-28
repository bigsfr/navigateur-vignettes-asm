#!/usr/bin/env python3
"""Pure CEL decoder, independent layouts & GIMP oracle (optional export)."""
from pathlib import Path as P
import ctypes as C,struct,os,subprocess as S,tempfile,random,sys
from PIL import Image
R=P(__file__).resolve().parents[2];H=P(__file__).resolve().parent
NASM=os.environ.get('NASM','nasm')
def make(w,h,mark=0x21,offset=(0,0),rgba=None):
    if rgba is None:rgba=[((x*43+y*17)%256,(x*23+y*61)%256,(x*91+y*29)%256,(x*55+y*37)%256) for y in range(h) for x in range(w)]
    a=b''.join(bytes((b,g,r,v)) for r,g,b,v in rgba)
    return struct.pack('<4sBBH4H16x',b'KiSS',mark,32,0,w,h,*offset)+a,a
with tempfile.TemporaryDirectory(prefix='cel92-') as name:
 d=P(name);obj=d/'cel.o';lib=d/'cel.so';S.run([NASM,'-f','elf64','-I',str(R)+'/',str(H/'harness.asm'),'-o',str(obj)],cwd=R,check=True)
 S.run(['gcc','-fPIC','-shared','-O2',str(H/'guard.c'),str(obj),'-o',str(lib)],check=True);l=C.CDLL(str(lib));fn=l.decode;fn.argtypes=[C.c_void_p,C.c_uint64,C.c_void_p,C.c_uint64,C.c_int64,C.c_void_p];header=l.header;header.argtypes=[C.c_void_p,C.c_uint64,C.c_uint64]
 def decode(a,cap=1<<20,budget=300000000):
  out=C.create_string_buffer(cap);hdr=(C.c_uint32*4)();rc=fn(a,len(a),out,cap,budget,hdr);return rc,tuple(hdr),out.raw[:hdr[0]*hdr[1]*4] if rc==1 else b''
 rng=random.Random(92007);ok=bad=mut=0
 for w,h in [(1,1),(3,7),(9,2),(31,17),(160,106),(256,256),(16384,1)]:
  for mark in (0x20,0x21):
   b,oracle=make(w,h,mark,(123,77));rc,info,pix=decode(b);assert rc==1 and info[:2]==(w,h) and info[3]==ord('k') and pix==oracle;ok+=1
   assert header(b[:32],32,len(b))==1
   assert decode(b,len(oracle)-1)[0]==2 and decode(b,budget=1)[0]==0
   for size in set(range(32))|{len(b)-1}:
    assert decode(b[:size])[0]==0;bad+=1
   assert decode(b+b'\0')[0]==0;bad+=1
   for i in [0,4,5,6,7,16,24,31]:
    m=bytearray(b);m[i]^=0x80
    assert decode(bytes(m))[0]==0;bad+=1
   for _ in range(35):
    m=bytearray(b);m[rng.randrange(len(m))]^=rng.randrange(1,256);r,inf,p=decode(bytes(m));assert r in (0,1,2)
    if r==1:assert p==bytes(m[32:]) and len(p)==len(oracle)
    mut+=1
 # dimensions/length overflow and unsupported paletted formats
 for fields in [(0,1,32,0x21),(65535,65535,32,0x21),(1,16385,32,0x21),(2,2,4,0x20),(2,2,8,0x20),(2,2,32,0x10)]:
  w,h,depth,mark=fields;a=struct.pack('<4sBBH4H16x',b'KiSS',mark,depth,0,w,h,0,0)+bytes(16);assert decode(a)[0]==0;bad+=1
 a=struct.pack('<4sBBH4H16x',b'KiSS',0x21,32,0,8192,2048,0,0);assert header(a,32,32+8192*2048*4)==0;bad+=1
 print('CEL',ok,'exact BGRA fixtures;',bad,'refusals;',mut,'mutations; rolling guarded in/out, exact caps & budget')
 if len(sys.argv)>1:
  # User-supplied path only to synthetic file produced by GIMP for this test.
  cel=P(sys.argv[1]).read_bytes();im=Image.open(sys.argv[2]).convert('RGBA');oracle=b''.join(bytes((b,g,r,a)) for r,g,b,a in list(im.getdata()));rc,info,pix=decode(cel);assert rc==1 and info[:2]==im.size and pix==oracle;print('GIMP 3.0.4 real export:',im.size,'mark',hex(cel[4]),'exact BGRA')
