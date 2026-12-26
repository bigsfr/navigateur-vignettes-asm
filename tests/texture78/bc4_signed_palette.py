"""Exhaustive signed endpoint pair test; exact rational normalization from
Khronos RGTC definition, no dependency in the native application."""
from pathlib import Path
import tempfile,subprocess as S,ctypes as C
R=Path(__file__).resolve().parents[2]
def palette(a,b):
 # Signed normalized endpoints: -128 code is also -1, clamp first.
 a=max(-127,a);b=max(-127,b)
 # Map exact rational (v / 127 + 1)/2 to an 8-bit display intensity.
 def c(v,d=1):return ((v+127*d)*255+127*d)//(254*d)
 r=[c(a),c(b)]
 d=7 if a>b else 5
 r += [c(a*(d-i)+b*i,d) for i in range(1,d)]
 if d==5:r += [0,255]
 return bytes(r)
if __name__=='__main__':
 with tempfile.TemporaryDirectory() as td:
  d=Path(td);a=d/'asm.asm';a.write_text('BITS 64\ndefault rel\nglobal DecodeBc4SignedPalette\n%include "bc4_signed.inc"\nsection .note.GNU-stack noalloc noexec nowrite progbits\n')
  o=d/'a.o';S.run(['nasm','-f','elf64','-I',str(R)+'/',str(a),'-o',str(o)],check=True)
  c=d/'wrap.c';c.write_text('extern __attribute__((ms_abi)) void DecodeBc4SignedPalette(void*,void*); void decode(void*a,void*b){DecodeBc4SignedPalette(a,b);}')
  lib=d/'probe.so';S.run(['cc','-shared','-fPIC',str(c),str(o),'-o',str(lib)],check=True)
  f=C.CDLL(str(lib)).decode;f.argtypes=[C.c_void_p,C.c_void_p];f.restype=None
  out=C.create_string_buffer(8)
  for a in range(-128,128):
   for b in range(-128,128):
    f(bytes((a&255,b&255)),out)
    assert out.raw==palette(a,b),(a,b,out.raw,palette(a,b))
  print('PASS 65536 signed BC4 endpoint pairs, 524288 exact palette entries')
