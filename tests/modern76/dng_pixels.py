"""Refuse incomplete, aliased or undeclared previews; compare DNG -> stand-alone JPEG."""
from pathlib import Path
import tempfile,subprocess as S,sys,struct as st,os,io
from PIL import Image
from dng import make,libraw_check
root=Path(__file__).resolve().parents[2]
def run():
 with tempfile.TemporaryDirectory() as td:
  d=Path(td);S.run([os.environ.get('NASM','nasm'),'-f','elf64','tests/harness.asm','-o',str(d/'h.o')],cwd=root,check=True)
  S.run(['ld',str(d/'h.o'),'-o',str(d/'h')],check=True)
  def decode(mode,data):
   (d/'f').write_bytes(data);S.run([str(d/'h'),mode,str(d/'f'),str(d/'o'),'160'],check=True,timeout=10)
   b=(d/'o').read_bytes();return st.unpack('<8Q',b[:64]),b[64:]
  good=bad=worst=0
  for e in '<>':
   data,jpeg=make(e);libraw_check(data,jpeg)
   hdr,px=decode('a',data);ref,jp=decode('j',jpeg);assert hdr[0]==1 and hdr[1:4]==(64,48,64) and px==jp
   oracle=Image.open(io.BytesIO(jpeg)).convert('RGBA').tobytes('raw','BGRA')
   diff=max(abs(a-b) for a,b in zip(px,oracle));assert diff<=5,diff;worst=max(worst,diff);good+=1
   def unpack(fmt,start):return st.unpack_from(e+fmt,data,start)[0]
   p0=unpack('I',4);p1field=p0+2+12*unpack('H',p0);p1=unpack('I',p1field)
   def tag(p,t):
    return next(i for i in range(p+2,p+2+12*unpack('H',p),12) if unpack('H',i)==t)
   def replace(o,v):return data[:o]+v+data[o+len(v):]
   cases=[data[:-1],data[:p1+3],replace(p1field,st.pack(e+'I',p0)),replace(tag(p0,50706)+8,bytes([2,4,0,0])),replace(tag(p1,254)+8,st.pack(e+'I',0)),replace(tag(p1,279)+8,st.pack(e+'I',0xffffffff)),replace(tag(p1,273)+8,st.pack(e+'I',0xffffffff)),replace(tag(p1,274)+8,st.pack(e+'H',6)),replace(len(data)-2,b'xx')]
   for b in cases:assert decode('a',b)[0][0]==0;bad+=1
  print(f'{good} LibRaw-validated DNGs: native preview = native JPEG exactly, libjpeg max channel difference {worst}; {bad} invalid cases rejected.')
if __name__=='__main__':run()
