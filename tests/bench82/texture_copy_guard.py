"""Isolated actual modern_texture.inc: every AVX2 tail, guard pages, capacities.
Budget stubs deliberately isolate raw copy; full DecodeThumb regression remains
tests/texture78/mips.py and A/B/B/A. No app/runtime libraries added."""
import ctypes as C,mmap,os,pathlib,re,struct as st,subprocess as S,sys,tempfile
R=pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0,str(R/'tests/texture78'))
from texture_bc import pack_container
P=os.sysconf('SC_PAGE_SIZE');libc=C.CDLL(None,use_errno=True)
libc.mprotect.argtypes=[C.c_void_p,C.c_size_t,C.c_int];libc.mprotect.restype=C.c_int
class Guard:
 def __init__(self,n,src=None):
  self.n=n;self.pages=(n+P-1)//P*P;self.mem=mmap.mmap(-1,self.pages+2*P,prot=mmap.PROT_READ|mmap.PROT_WRITE)
  self.base=C.addressof(C.c_char.from_buffer(self.mem));self.ptr=self.base+P+self.pages-n
  assert libc.mprotect(self.base,P,0)==0
  assert libc.mprotect(self.base+P+self.pages,P,0)==0
  if src is not None:
   C.memmove(self.ptr,src,n);assert libc.mprotect(self.base+P,self.pages,mmap.PROT_READ)==0
 def close(self):
  assert libc.mprotect(self.base,self.pages+2*P,mmap.PROT_READ|mmap.PROT_WRITE)==0
  self.mem.close()
with tempfile.TemporaryDirectory() as td:
 d=pathlib.Path(td)
 defines='\n'.join(re.findall(r'^%define INF_\w+\s+\d+$',(R/'decoders.inc').read_text(),flags=re.M))
 asm=d/'copy.asm';asm.write_text('BITS 64\ndefault rel\n'+defines+'\nglobal DecodeModernTexture\n%include "modern_texture.inc"\nsection .text\nBudgetInit: ret\nBudgetCharge: mov eax,1\n ret\nDecodeBcBlocksNative: ud2\nDecodePngNative: ud2\nsection .note.GNU-stack noalloc noexec nowrite progbits\n')
 S.run(['nasm','-f','elf64','-I',str(R)+'/',asm,'-o',d/'copy.o'],check=True)
 c=d/'wrap.c';c.write_text('extern __attribute__((ms_abi)) int DecodeModernTexture(void*,unsigned long long,unsigned,void*); int decode(void*a,unsigned long long n,unsigned t,void*i){return DecodeModernTexture(a,n,t,i);}')
 S.run(['cc','-shared','-fPIC',c,d/'copy.o','-o',d/'copy.so'],check=True)
 f=C.CDLL(str(d/'copy.so')).decode;f.argtypes=[C.c_void_p,C.c_uint64,C.c_uint32,C.c_void_p];f.restype=C.c_int
 n=0
 for w in range(1,34):
  for h in (1,3,7):
   pixels=[((i*31+w)&255,(i*17+h)&255,(i*5+w*h)&255,(i*11+23)&255) for i in range(w*h)]
   oracle=bytes(v for r,g,b,a in pixels for v in (b,g,r,a))
   for order in ('RGBA','BGRA'):
    raw=bytes(v for r,g,b,a in pixels for v in ((r,g,b,a) if order=='RGBA' else (b,g,r,a)))
    for ver in (1,2,3):
     blob=pack_container(ver,0,0,[(w,h)],[raw],order)
     src=Guard(len(blob),blob);out=Guard(len(oracle))
     info=C.create_string_buffer(128)
     st.pack_into('<Q',info,16,out.ptr);st.pack_into('<Q',info,48,len(oracle))
     assert f(src.ptr,len(blob),160,info)==1
     assert st.unpack_from('<4I',info)==(w,h,w,h)
     assert C.string_at(out.ptr,len(oracle))==oracle,(w,h,order,ver)
     C.memset(out.ptr,0xA5,len(oracle));st.pack_into('<Q',info,48,len(oracle)-1)
     assert f(src.ptr,len(blob),160,info)==2 and C.string_at(out.ptr,len(oracle))==b'\xA5'*len(oracle)
     # Exact truncated file at a fresh guard boundary, no source overread.
     trunc=Guard(len(blob)-1,blob[:-1]);st.pack_into('<Q',info,48,len(oracle))
     assert f(trunc.ptr,len(blob)-1,160,info)==0
     assert C.string_at(out.ptr,len(oracle))==b'\xA5'*len(oracle)
     src.close();out.close();trunc.close();n+=1
 print(f'PASS {n} exact raw KTX/KTX2/PVR cases, 594 capacity and 594 truncation guards; every modulo-8 tail.')
