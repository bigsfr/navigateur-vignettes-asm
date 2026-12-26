"""Generate synthetic PNG and time full thumbnail decoder; no real user images."""
import os,pathlib,subprocess,struct,zlib,time,statistics,random,json,sys
import numpy as np
from PIL import Image,ImageDraw
F=pathlib.Path(sys.argv[1]).resolve();F.mkdir(parents=True,exist_ok=True)
def ch(t,d):return struct.pack('>I',len(d))+t+d+struct.pack('>I',zlib.crc32(t+d))
def wr(label,w,h,ct,dep,rows,opts=b'',inter=0,level=3):
 p=F/(label+'.png');z=zlib.compress(b''.join(rows),level)
 p.write_bytes(b'\x89PNG\r\n\x1a\n'+ch(b'IHDR',struct.pack('>IIBBBBB',w,h,dep,ct,0,0,inter))+opts+b''.join(ch(b'IDAT',z[i:i+65533]) for i in range(0,len(z),65533))+ch(b'IEND',b''))
 return p
def gen():
 for ct,dep,name in [(6,8,'rgba'),(2,8,'rgb'),(3,8,'palette'),(4,8,'grayalpha'),(6,16,'rgba16')]:
  c={6:4,2:3,3:1,4:2}[ct];n=c*(dep//8);w,h=2049,1089
  # Synthesise encoded lossless rows, reproducible; compressible with nonuniform channel patterns.
  x=np.arange(w*n,dtype=np.uint32);lut=[((x//7+(x%19)*3+(j%17)*5)%256).astype('u1').tobytes() for j in range(31)]
  opts=ch(b'PLTE',bytes((k*17+2)%256 for k in range(768)))+ch(b'tRNS',bytes(range(256))) if ct==3 else b''
  for label,f in [('sub',lambda j:1),('mixed',lambda j:j%5),('paeth',lambda j:4)]:
   if label=='paeth' and ct not in (2,6):continue
   wr(name+'-'+label,w,h,ct,dep,(bytes([f(j)])+lut[j%31] for j in range(h)),opts)
 for label,alpha in [('gradient-alpha',True),('gradient-opaque',False),('gradient-rgb',False),('photo-like',True)]:
  w,h=1921,1081;x=np.arange(w)[None,:];y=np.arange(h)[:,None]
  c=3 if label=='gradient-rgb' else 4
  a=np.zeros((h,w,c),np.uint8)
  a[:,:,0]=(x*255//w+y//37)%256;a[:,:,1]=(y*255//h+x//61)%256;a[:,:,2]=((x//13+y//17)%2)*180+35
  if c==4:a[:,:,3]=(x+y)%256 if alpha else 255
  if label=='photo-like':
   rng=np.random.default_rng(16);a[:,:,0]=rng.integers(0,256,(h,w),np.uint8);a[:,:,2]=np.clip(100+65*np.sin(x/47)+65*np.cos(y/31),0,255)
  im=Image.fromarray(a);im.save(F/(label+'.png'),compress_level=4)
 # Streaming, 33 MiB raw. Base and candidate must invoke same path.
 w,h=3841,2160
 row=bytes((a//4%251) for a in range(w*4))
 wr('4k-sub',w,h,6,8,((b'\1'+row) for y in range(h)))

if __name__=='__main__':gen()
