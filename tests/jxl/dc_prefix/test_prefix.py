"""Generate deterministic DC syntax vectors (original, no user data). Python 3."""
import argparse, io, pathlib, random, struct, subprocess, tempfile
ap=argparse.ArgumentParser()
ap.add_argument('--probe',required=True,type=pathlib.Path)
ap.add_argument('images',nargs='*',type=pathlib.Path)
a=ap.parse_args(); exe=a.probe.resolve()
R=random.Random(3017)
base=list(range(13))
defaultmap=[0,1,2,2,3,3,4,5,6,6,6,6,6]+[7,8,9,9,10,11,12,13,14,14,14,14,14]*2
class Bits:
 def __init__(self):self.value=self.pos=0
 def add(self,val,n):
  assert 0<=val<1<<n
  self.value|=val<<self.pos;self.pos+=n
 def data(self):return self.value.to_bytes((self.pos+7)//8,'little')
def dist(b,sel,table,x=None):
 n,off=table[sel]; v=R.randrange(1<<n) if x is None else x
 b.add(sel,2);b.add(v,n);return v+off
def half(val):return int.from_bytes(struct.pack('<e',val),'little')
S=[(11,1),(11,2049),(12,4097),(16,8193)]
Q=[(0,16),(5,1),(8,1),(16,1)]
T=[(4,0),(8,16),(16,272),(32,65808)]
F=[(2,0),(3,4),(5,12),(8,44)]
C=[(0,84),(0,256),(8,2),(16,258)]
def vector(i):
 b=Bits();b.add(i%2,1); weights=[1/4096,1/512,1/256]
 if not i%2:
  vals=[0.0009765625,0.5,1024];weights=[v/128 for v in vals]
  for x in vals:b.add(half(x),16)
 sc=dist(b,i%4,S); q=dist(b,(i//4)%4,Q)
 b.add(i%3==0,1);thresholds=[[],[],[],[]]
 if i%3==0:
  mp=defaultmap; dc=qbin=1
 else:
  counts=[[0,0,0,0],[1,1,0,2],[0,2,0,1],[3,3,1,1]][i%4];dc=1
  for ch,n in enumerate(counts):
   b.add(n,4)
   for k in range(n):
    code=(i+k)%4
    if ch<3:
     uv=dist(b,code,T,173 if code==3 else None);thresholds[ch].append((uv>>1)^-(uv&1))
    else:thresholds[ch].append(1+dist(b,code,F))
   if ch<3:dc*=1+n
  qbin=1+counts[3];width=i%4
  b.add(1,1);b.add(width,2)
  mp=[j%(1<<width) for j in range(39*dc*qbin)]
  for m in mp:b.add(m,width)
 b.add(i%5==0,1);color=84;x=0.;v=1.;a1=a2=0
 if i%5:
  color=dist(b,i%4,C);x=-0.5;v=3.0
  b.add(half(x),16);b.add(half(v),16);a1=-17;a2=63
  b.add(a1+128,8);b.add(a2+128,8)
 return b,((sc,q,*weights,dc,qbin,len(mp),1+max(mp),color,x,v,a1,a2,b.pos),thresholds,mp)
def run(path,raw):
 p=subprocess.run([exe,path]+(['section'] if raw else []),capture_output=True,check=True,timeout=5)
 hdr,_,blob=p.stdout.partition(b'\n');rc,pos=map(int,hdr.split())
 assert (len(blob)==2880)==(rc==0)
 return rc,pos,blob
with tempfile.TemporaryDirectory() as d:
 path=pathlib.Path(d)/'prefix.bin'
 for i in range(60):
  b,(hdr,thresholds,mp)=vector(i);path.write_bytes(b.data());rc,pos,o=run(path,True)
  assert rc==0 and pos==b.pos and struct.unpack_from('<2I3f5I2f2iQ',o)==hdr,(i,rc,pos)
  assert tuple(map(len,thresholds))==struct.unpack_from('<4I',o,64)
  for ch,values in enumerate(thresholds):
   assert tuple(values)==struct.unpack_from('<'+'i'*len(values),o,80+64*ch)
  assert list(o[336:336+len(mp)])==mp
 print('PASS 60 generated prefixes: quantizers, DC weights, context maps, thresholds, color and exact bit positions')
 b,_=vector(11); short=b.data()
 for n in [0,1,2,3,4,8,len(short)-2,len(short)-1]:
  path.write_bytes(short[:n]);assert run(path,True)[0]!=0
 bad=[]
 for v in (0,-1.,float('nan'),float('inf')):
  b=Bits();b.add(0,1);b.add(half(v),16);bad.append(b)
 b=Bits();b.add(1,1);dist(b,0,S,0);dist(b,0,Q,0);b.add(1,1);b.add(0,1);dist(b,0,C,0);b.add(half(4.5),16);bad.append(b)
 for b in bad:
  path.write_bytes(b.data());assert run(path,True)[0]!=0
 print('PASS 8 incomplete prefixes and 5 invalid field values are refused')
 for image in a.images:
  rc,pos,o=run(image,False);assert rc==0
  h=struct.unpack_from('<2I3f5I2f2iQ',o)
  print(f'PASS full raw input, header/TOC -> DC section, prefix length {pos} bits, scale {h[0]}, quant {h[1]}, {h[7]} context entries, {h[8]} clusters')
