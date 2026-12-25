"""Generate numeric NASM data from default JPEG XL table parameters."""
import math,struct,reference as R
print('; Generated from JPEG XL reference constants; no copyrighted image data.\nsection .rdata\nalign 32')
def table(label,values):
 print(label+':')
 vals=[struct.pack('>f',float(v)).hex() for v in values]
 for i in range(0,len(vals),8):print('  dd '+','.join('0x'+v for v in vals[i:i+8]))
for n in [1,2,4,8,16,32,64]:
 table('JVRCos'+str(n),R.B(n).reshape(-1))
for n in [1,2,4,8]:
 # LLF forward factor includes normalization and inverse 8x8 averaging.
 a=R.B(n).T*R.scale(n)[:,None]/n
 table('JVRLf'+str(n),a.ravel())
for st,w,h in [(0,8,8),(2,8,8),(5,32,32),(6,16,8),(10,32,16),(12,8,8),(18,64,64),(19,64,32)]:
 data=[]
 for ch in range(3):data.extend((1/R.weight(st,w,h,ch)).ravel())
 table('JVRQuant'+str(st),data)
