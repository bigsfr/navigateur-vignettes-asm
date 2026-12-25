"""Generate deterministic float32 basis constants (no external library)."""
import math,struct,sys
print('section .rdata\nalign 32')
for n in [32,64]:
 print(f'JxlVLargeCos{n}:')
 for x in range(n):
  vals=[1.0 if k==0 else math.sqrt(2)*math.cos(math.pi*k*(2*x+1)/(2*n)) for k in range(n)]
  print('  dd '+','.join('0x'+struct.pack('>f',v).hex() for v in vals))
