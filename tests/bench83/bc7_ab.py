"""Cloud Linux x86-64, production NASM block code via Win64 ABI; requires NASM/cc."""
from pathlib import Path
import tempfile,subprocess as S,random,time,statistics as M,ctypes as C
root=Path(__file__).resolve().parents[2]; base='10331c684bdd7bc132746fab7dd065d5982b9295'
with tempfile.TemporaryDirectory() as t:
 d=Path(t);fs=[]
 for n in range(2):
  inc=d/f'v{n}.inc';inc.write_bytes((root/'bc7_single.inc').read_bytes() if n else S.check_output(['git','show',base+':bc7_single.inc'],cwd=root))
  a=d/f't{n}.asm';a.write_text(f'bits 64\ndefault rel\nglobal DecodeBc7Block\n%include "{inc}"\n%include "bc7_partitioned.inc"\nsection .note.GNU-stack noalloc noexec nowrite progbits\n')
  o=d/f'{n}.o';so=d/f'{n}.so';S.run(['nasm','-f','elf64','-I',str(root)+'/',str(a),'-o',str(o)],check=True)
  c=d/'wrap.c';c.write_text('extern __attribute__((ms_abi)) int DecodeBc7Block(const char*,char*); int batch(const char*s,char*d,int n){for(int i=0;i<n;i++)if(!DecodeBc7Block(s+i*16,d+i*64))return 0;return 1;}')
  S.run(['cc','-O2','-fPIC','-shared',c,o,'-o',so],check=True)
  fs.append(C.CDLL(str(so)).batch)
 # Place exact input/output at the end of readable pages.
 import mmap
 libc=C.CDLL(None);pg=mmap.PAGESIZE
 regions=[mmap.mmap(-1,pg*2) for _ in range(2)]
 ap,bp=[C.addressof(C.c_char.from_buffer(x)) for x in regions]
 for ptr in (ap,bp):assert libc.mprotect(C.c_void_p(ptr+pg),pg,0)==0
 for mode in range(9):
  src=bytes([1<<mode if mode<8 else 0])+bytes(range(1,16))
  C.memmove(ap+pg-16,src,16);C.memset(bp+pg-65,0xa5,65)
  assert fs[1](C.c_void_p(ap+pg-16),C.c_void_p(bp+pg-64),1)==(mode<8)
  assert C.string_at(bp+pg-65,1)==bytes([0xa5])
  if mode==8:assert C.string_at(bp+pg-64,64)==bytes([0xa5])*64
 for ptr in (ap,bp):assert libc.mprotect(C.c_void_p(ptr+pg),pg,3)==0
 print("PASS 9 input/output guard-page pairs incl reserved prefix")
 count=65536;r=random.Random(83)
 for modes in ([6],list(range(8)),[5]):
  raw=bytearray(r.randbytes(16*count))
  for i in range(count):
   m=modes[i%len(modes)];raw[i*16]=((raw[i*16]>>(m+1))<<(m+1))|1<<m
  src=bytes(raw);out=[C.create_string_buffer(count*64) for _ in fs];ts=[[],[]]
  for k in range(9):
   for j in ([0,1] if k%2==0 else [1,0]):
    start=time.perf_counter_ns();assert fs[j](src,out[j],count)==1
    if k:ts[j].append((time.perf_counter_ns()-start)/count)
  assert out[0].raw==out[1].raw
  a,b=map(M.median,ts);print(modes,round(a,2),round(b,2),round(a/b,3),'ns/block, speedup')
