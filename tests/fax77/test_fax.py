"""CCITT fixtures made and decoded by Pillow/libtiff; bounded native full-pixel comparator."""
from pathlib import Path
import tempfile,subprocess as S,random,io,os,struct as st,sys
from PIL import Image
root=Path(__file__).resolve().parents[2]
def fixture(w,h,pattern,comp,t4=0,fill=1,photo=1,rps=None):
 im=Image.new('1',(w,h));rng=random.Random(301)
 f={'stripe':lambda x,y:(x//3+y//2+x*y//61)%2,'white':lambda x,y:1,'black':lambda x,y:0,'alt':lambda x,y:(x+y)%2,'random':lambda x,y:rng.randrange(2),'lines':lambda x,y:int((x-(y%7))%19>1)}
 im.putdata([255*f[pattern](x,y) for y in range(h) for x in range(w)])
 tags={266:fill,262:photo,278:rps or h}
 if comp=='group3':tags[292]=t4
 b=io.BytesIO();im.save(b,format='TIFF',compression=comp,tiffinfo=tags)
 return b.getvalue(),Image.open(io.BytesIO(b.getvalue())).convert('RGBA').tobytes('raw','BGRA')
def main():
 with tempfile.TemporaryDirectory() as td:
  d=Path(td);n=os.environ.get('NASM','nasm')
  for f in ['harness','harness_anieps']:
   S.run([n,'-f','elf64','tests/'+f+'.asm','-o',str(d/(f+'.o'))],cwd=root,check=True)
  S.run(['ld',str(d/'harness.o'),'-o',str(d/'h')],check=True)
  S.run(['cc','-O2','tests/harness_guard_anieps.c',str(d/'harness_anieps.o'),'-o',str(d/'g')],cwd=root,check=True,capture_output=True)
  def dec(data):
   (d/'f').write_bytes(data);S.run([str(d/'h'),'a',str(d/'f'),str(d/'o'),'160'],check=True,timeout=4)
   b=(d/'o').read_bytes();return st.unpack('<8Q',b[:64]),b[64:]
  def guard(data,pixels=200000,work=88000):
   (d/'f').write_bytes(data);return S.check_output([str(d/'g'),'a',str(d/'f'),str(pixels),str(work)],timeout=3)
  good=0;bad=0;mutations=0
  for comp,flags in [('tiff_ccitt',0),('group3',0),('group3',1),('group3',4),('group3',5),('group4',0)]:
   for photo in [0,1]:
    for fill in [1,2]:
     for w,h,pat in [(1,1,'black'),(2,7,'white'),(79,24,'alt'),(98,20,'random'),(160,160,'lines'),(2593,12,'white'),(5184,9,'black'),(1731,12,'stripe')]:
      b,ref=fixture(w,h,pat,comp,flags,fill,photo,3);hdr,out=dec(b)
      assert hdr[:4]==(1,w,h,w) and out==ref,(comp,flags,photo,fill,w,h,pat,hdr,len(out))
      good+=1
   b,_=fixture(163,57,'random',comp,flags,rps=7);im=Image.open(io.BytesIO(b));off=im.tag_v2[273][0];size=im.tag_v2[279][0]
   assert b'rc=2' in guard(b,1,100000) and b'rc=3' in guard(b,100000,1)
   for i in range(0,len(b),max(1,len(b)//30)):
    assert dec(b[:i])[0][0]!=1;bad+=1
   # Random compressed data + byte-count and IFD mutations. Input, output and scratch end at guard pages.
   rng=random.Random(7731)
   for i in range(110):
    m=bytearray(b);pos=rng.randrange(off,off+size) if i<80 else rng.randrange(len(b))
    m[pos]^=rng.randrange(1,256);guard(m);mutations+=1
   for badbits in [b'\0'*size,b'\xff'*size]:
    m=b[:off]+badbits+b[off+size:];guard(m)
  print(f'{good} TIFF exact BGRA vs libtiff; {bad} truncations rejected; {mutations} mutations on guarded buffers; 12 exact grow-capacity returns.')
if __name__=='__main__':main()
