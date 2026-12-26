"""Generated standalone files and an external RECOIL 7 oracle, plus guard pages."""
import os,random,struct,subprocess,tempfile
from pathlib import Path
import test_retro_misc as t
def ebd(h,seed,expanded=False):
 r=random.Random(seed)
 p=bytes(r.randrange(16) for _ in range(48))
 pal=bytes(v*17 for v in p)
 src=bytes(pal if expanded else p)
 indices=r.randbytes(640*h)
 planes=bytearray()
 for bit in range(4):
  for i in range(0,len(indices),8):
   planes.append(sum(((indices[i+j]>>bit)&1)<<(7-j) for j in range(8)))
 ref=bytearray()
 for c in indices:
  rr,gg,bb=pal[(c&15)*3:(c&15)*3+3]
  ref+=bytes((bb,gg,rr,255))
 return src+planes,bytes(ref)
def encode_char(v,unicode=False):
 if v<95:return bytes((v+32,))
 if v<159:
  c=v+65
  return chr(0xff60+c-0xa0).encode() if unicode else bytes((c,))
 return bytes((v+94,))
def nl3(seed,unicode=False,run=True):
 r=random.Random(seed); palette=[r.randrange(729) for _ in range(64)]
 p=b''.join(encode_char(v&127,unicode)+encode_char(v>>7,unicode) for v in palette)
 src=bytearray(p);colors=[]
 while len(colors)<16000:
  k=r.randrange(64);n=min(16000-len(colors),r.randrange(1,163) if run else 1)
  src.extend(encode_char(k+(64 if n>1 else 0),unicode))
  if n>1:src.extend(encode_char(n-2,unicode))
  colors.extend([k]*n)
  if r.randrange(7)==0:src.extend(b'\r\n')
 ref=bytearray()
 for y in range(100):
  for x in range(160):
   c=palette[colors[x*100+y]]
   ref+=bytes((c%9*255//8,c//9%9*255//8,c//81*255//8,255))
 return bytes(src),bytes(ref)
def kitty(seed,mode,commands=True):
 r=random.Random(seed)
 tiles=[None]*16000;src=bytearray()
 def tile(m):return r.randbytes(6 if m==2 else 3)
 def raster(data,m):
  rows=[]
  for y in range(4):
   z=(y//2 if m==0 else y%2)
   d=data[3*(y//2):] if m==2 else data
   for x in range(4):
    b=7-z*4-x
    rows.extend(((d[0]>>b&1)*255,(d[2]>>b&1)*255,(d[1]>>b&1)*255,255))
  return bytes(rows)
 def assign(a,b,c,d,raw,m):
  pix=raster(raw,m)
  for y in range(b,d+1):
   for x in range(a,c+1):tiles[y*160+x]=pix
 if commands:
  variants=[mode,mode]
  if mode==1:variants.append(2)
  for m in variants:
   raw=tile(m);src.extend(bytes([m])+raw)
   def rect(a,b,c,d,kind):
    off=b*160+a
    src.extend(bytes([(off>>8)|kind,off&255]))
    if kind!=128:src.append(c)
    if kind!=64:src.append(d)
    assign(a,b,c,d,raw,m)
   rect(4,5,21,15,0);rect(0,0,159,0,64);rect(3,3,3,99,128)
   src.append(255)
   for a,b in [(1,1),(159,99),(4,5),(100,40)]:
    src.extend(bytes([a,b]));assign(a,b,a,b,raw,m)
   src.append(255)
 src.append(255)
 finish=0 if mode==0 else 2
 if not commands:finish=0
 for i in range(16000):
  if tiles[i] is None:
   raw=tile(finish);src.extend(raw);tiles[i]=raster(raw,finish)
 ref=b''.join(b''.join(tiles[ty*160+x][4*4*iy:4*4*(iy+1)] for x in range(160)) for ty in range(100) for iy in range(4))
 return bytes(src),ref

def arv(seed,height,planes,meta=False):
 r=random.Random(seed)
 header=bytearray(40);header[:13]=b'SS_SIF    0.0';header[19:22]=b'BRG';struct.pack_into('<HH',header,24,640,height)
 chunks=[]
 if meta:header[16]=ord('I');chunks.append(struct.pack('<H',8)+b'HELLO!')
 if height==400:
  header[17]=ord('R')
  p=[(r.randrange(16),r.randrange(16),r.randrange(16)) for i in range(1<<planes)]
  chunks.append(struct.pack('<H',2+6*len(p))+b''.join(struct.pack('<3H',*c) for c in p))
  pal=[bytes((b*17,g*17,rr*17,255)) for rr,g,b in p]
 else:
  assert planes==3
  pal=[bytes(((i&1)*255,(i>>2&1)*255,(i>>1&1)*255,255)) for i in range(8)]
 if meta:header[18]=ord('B');chunks.append(struct.pack('<H',7)+b'TEST!')
 data=bytearray()
 while len(data)<height*80*planes:
  v=r.randrange(256);n=r.choice((1,1,1,2,17,255,256,500))
  data.extend(bytes([v])*min(n,height*80*planes-len(data)))
 src=bytearray(header+b''.join(chunks));i=0
 while i<len(data):
  j=i+1
  while j<len(data) and data[j]==data[i] and j-i<256:j+=1
  n=j-i;src.append(data[i])
  if n>1:src.extend((data[i],n&255))
  i=j
 span=height*80;ref=bytearray()
 for y in range(height):
  line=bytearray()
  for x in range(640):
   i=y*80+x//8;shift=7-(x&7)
   c=sum(((data[p*span+i]>>shift)&1)<<p for p in range(planes))
   line+=pal[c]
  ref+=line
  if height==200:ref+=line
 return bytes(src),bytes(ref)

def fixtures():
 for h in (1,19,100,400):
  for expand in (False,True):yield 'ebd','j',*ebd(h,h,expand),640,h
 for u in (False,True):
  for r in (False,True):
   for j in (7,42):yield 'nl3','g',*nl3(j,u,r),160,100
 for mode in (0,1,2):
  for seed in (2,4):yield ('kty' if mode==0 else 'kt4'),'h',*kitty(seed,mode),640,400
 yield 'kty','h',*kitty(10,0,False),640,400
 for h,n in ((200,3),(400,3),(400,4)):
  for meta in (False,True):yield 'arv','i',*arv(8,h,n,meta),640,400
def main():
 oracle=None if os.environ.get('NO_EXTERNAL_RECOIL')=='1' else os.environ['PC98_ORACLE']
 if oracle is None:print('NOTICE: external RECOIL unavailable; handcrafted source raster oracle only')
 with tempfile.TemporaryDirectory() as d:
  t.TMP=d;t.build();n=0;bad=0;rand=random.Random(1)
  for ext,mode,src,ref,w,h in fixtures():
   p=Path(d)/('sample.'+ext);p.write_bytes(src)
   if oracle:
    raw=subprocess.check_output([oracle,str(p)])
    assert struct.unpack_from('<II',raw)==(w,h)
    assert raw[8:]==ref,(ext,'ref')
   result=t.run_asm(mode,src)
   assert result and result[1]==ref,(ext,'asm')
   n+=1
   rc,out=t.guard(mode,src,1);assert rc==0 and t.parse_guard(out)['rc']=='2'
   rc,out=t.guard(mode,src,8<<20,8<<20,1);assert rc==0 and t.parse_guard(out)['rc']=='0'
   if ext=='arv':
    rc,out=t.guard(mode,src,8<<20,1);assert rc==0 and t.parse_guard(out)['rc']=='3'
   for cut in (1,9,len(src)//2,len(src)-1):
    rc,out=t.guard(mode,src[:cut]);assert rc==0
    bad+=1
   for i in range(100):
    q=bytearray(src);q[rand.randrange(len(q))]^=1<<rand.randrange(8);rc,out=t.guard(mode,q);assert rc==0
    bad+=1
   print(ext,w,h,'exact',flush=True)
  print(n,'independent RECOIL exact rasters;' if oracle else 'source raster exact;',bad,'guarded variants')
if __name__=='__main__':main()
