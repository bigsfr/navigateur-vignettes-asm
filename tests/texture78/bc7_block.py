"""Independent BC7 block packer and external Pillow DDS decoder comparison.
No Pillow code or dependency in production binary."""
from pathlib import Path
import tempfile,subprocess as S,random,struct as st,ctypes as C,io,re
from PIL import Image
R=Path(__file__).resolve().parents[2];rng=random.Random(789)
def run(*a,**kw): return S.run(list(map(str,a)),check=True,**kw)
def dds(w,h,blocks,dx=98):
 head=bytearray(148);head[:4]=b'DDS ';st.pack_into('<IIIIII',head,4,124,0x81007,h,w,len(blocks),0);st.pack_into('<II4s',head,76,32,4,b'DX10');st.pack_into('<I',head,108,0x1000);st.pack_into('<5I',head,128,dx,3,0,1,1)
 return bytes(head)+blocks
def make(mode,rotation=0,selector=0):
 bits=[]
 def put(v,n):assert 0<=v<(1<<n);bits.extend((v>>i)&1 for i in range(n))
 put(1<<mode,mode+1)
 if mode in (4,5):put(rotation,2)
 if mode==4:put(selector,1)
 rgb,alpha,idx,idx2={4:(5,6,2,3),5:(7,8,2,2),6:(7,7,4,0)}[mode]
 for i in range(8):
  n=rgb if i<6 else alpha;put(rng.randrange(1<<n),n)
 if mode==6:put(rng.randrange(2),1);put(rng.randrange(2),1)
 for width in (idx,idx2):
  if not width:continue
  for i in range(16):
   n=width-(i==0);put(rng.randrange(1<<n),n)
 assert len(bits)==128,(mode,len(bits))
 return sum(v<<i for i,v in enumerate(bits)).to_bytes(16,'little')
def make_partitioned(mode,part,anchors):
 bits=[]
 def put(v,n):assert 0<=v<(1<<n);bits.extend((v>>i)&1 for i in range(n))
 ns,pb,cb,ab,pbit,ib={0:(3,4,4,0,1,3),1:(2,6,6,0,2,3),2:(3,6,5,0,0,2),3:(2,6,7,0,1,2),7:(2,6,5,5,1,2)}[mode]
 put(1<<mode,mode+1);put(part,pb)
 for n in (cb,cb,cb,ab):
  if n:
   for _ in range(ns*2):put(rng.randrange(1<<n),n)
 for _ in range(ns*(2 if pbit==1 else 1) if pbit else 0):put(rng.randrange(2),1)
 for i in range(16):
  n=ib-(i in anchors);put(rng.randrange(1<<n),n)
 assert len(bits)==128,(mode,part,len(bits))
 return sum(v<<i for i,v in enumerate(bits)).to_bytes(16,'little')

def anchors_for(mode,part):
 source=(R/'bc7_part_tables.inc').read_text()
 section=source.split('Bc7PartTable3:' if mode in (0,2) else 'Bc7PartTable2:')[1].split('section .text')[0].split('Bc7PartTable3:')[0]
 rows=re.findall(r'dd 0x[0-9a-f]+,0x([0-9a-f]+)',section)
 mask=int(rows[part],16)
 return [i for i in range(16) if mask>>i&1]
def make_any(mode):
 if mode in (4,5,6):return make(mode,rng.randrange(4),rng.randrange(2))
 part=rng.randrange(16 if mode==0 else 64)
 return make_partitioned(mode,part,anchors_for(mode,part))

def check_blocks():
 with tempfile.TemporaryDirectory() as td:
  d=Path(td);a=d/'probe.asm';a.write_text('BITS 64\ndefault rel\nglobal DecodeBc7Block\n%include "bc7_single.inc"\n%include "bc7_partitioned.inc"\nsection .note.GNU-stack noalloc noexec nowrite progbits\n')
  o=d/'a.o';run('nasm','-f','elf64','-I',str(R)+'/',a,'-o',o)
  c=d/'wrap.c';c.write_text('extern __attribute__((ms_abi)) int DecodeBc7Block(void*,void*); int decode(void*a,void*b){return DecodeBc7Block(a,b);}')
  lib=d/'probe.so';run('cc','-shared','-fPIC',c,o,'-o',lib)
  f=C.CDLL(str(lib)).decode;f.argtypes=[C.c_void_p,C.c_void_p];f.restype=C.c_int
  tested=0
  for mode in (4,5,6):
   for rotation in range(4 if mode!=6 else 1):
    for selector in range(2 if mode==4 else 1):
     for i in range(80):
      b=make(mode,rotation,selector);out=C.create_string_buffer(64)
      expected=Image.open(io.BytesIO(dds(4,4,b))).convert('RGBA').tobytes('raw','BGRA')
      assert f(b,out)==1
      if out.raw!=expected:
       at=next(i for i,(a,b) in enumerate(zip(out.raw,expected)) if a!=b)
       raise AssertionError((mode,rotation,selector,b.hex(),at,out.raw[at],expected[at]))
      tested+=1
  partitioned=0
  for mode in (0,1,2,3,7):
   for part in range(16 if mode==0 else 64):
    anchors=anchors_for(mode,part)
    for i in range(16):
     b=make_partitioned(mode,part,anchors);out=C.create_string_buffer(64)
     expected=Image.open(io.BytesIO(dds(4,4,b))).convert('RGBA').tobytes('raw','BGRA')
     assert f(b,out)==1
     if out.raw!=expected:
      at=next(j for j,(a,b) in enumerate(zip(out.raw,expected)) if a!=b)
      raise AssertionError((mode,part,b.hex(),at,out.raw[at],expected[at]))
     partitioned+=1
  assert f(bytes(16),C.create_string_buffer(64))==0
  print(f'PASS {tested} single-subset + {partitioned} partitioned BC7 blocks all modes pixel exact versus Pillow, reserved mode refused')

if __name__=="__main__":check_blocks()
