"""Actual HEVC-coded HEIC with a JPEG thumbnail derived from decoded primary."""
import os,subprocess,struct,tempfile,random,io
from pathlib import Path
from PIL import Image
import fixture as f
ROOT=Path(__file__).resolve().parents[2]
CASES=[(128,96,32,24,'yuv420p',1,2),(162,98,81,49,'yuv420p',9,3),
       (320,240,160,120,'yuv420p',12,13),(512,384,128,96,'yuv420p',257,2570),
       (256,256,64,64,'yuv420p10le',7,8)]
def main():
 with tempfile.TemporaryDirectory() as td:
  d=Path(td);o=d/'h.o';exe=d/'h'
  subprocess.run([os.environ.get('NASM','nasm'),'-felf64','-I',str(ROOT)+'/',str(ROOT/'tests/heic_thumb82/harness.asm'),'-o',str(o)],check=True)
  subprocess.run(['cc','-O2','-no-pie',str(ROOT/'tests/heic_thumb82/harness.c'),str(o),'-o',str(exe)],check=True)
  def decode(data,kind,sz=160,*caps):
   p=d/'d';p.write_bytes(data);q=subprocess.run([str(exe),kind,str(p),str(sz),*map(str,caps)],capture_output=True,timeout=5);assert q.returncode==0,(q.returncode,q.stderr)
   return struct.unpack_from('<8I',q.stdout),q.stdout[32:]
  count=0;bad=0;valid=[]
  for w,h,tw,th,fmt,pi,ti in CASES:
   heic,jpg,no,sample,hvcc=f.build_real(w,h,tw,th,fmt,pi,ti)
   valid.append((heic,jpg,sample,hvcc,w,h,tw,th,pi,ti))
   for sz in (64,160,256):
    bare,pix=decode(jpg,'j',sz);meta,ras=decode(heic,'h',sz)
    assert bare[0]==1 and meta[0]==1 and meta[1:3]==(w,h) and bare[3:6]==meta[3:6] and ras==pix,(w,h,sz,bare,meta)
    count+=1
   assert decode(no,'h')[0][0]!=1
   for cap in ((1,32<<20),(16<<20,1),(16<<20,32<<20,1)):
    meta,_=decode(heic,'h',160,*cap);assert meta[0]!=1,(w,h,cap,meta)
   native=decode(heic,'h',256)[1]
   oracle=Image.open(io.BytesIO(jpg)).convert('RGBA').tobytes('raw','BGRA')
   assert len(native)==len(oracle)
   err=[abs(a-b) for a,b in zip(native,oracle)]
   assert max(err)<=6 and sum(err)/len(err)<=1.5
   print('PASS',w,h,fmt,'thumbnail',tw,th,'Pillow MAE',round(sum(err)/len(err),5),'max',max(err),flush=True)
  print('PASS',count,'wrapped/bare pixel-exact comparisons; 5 libheif genuine primaries and thumbnail associations',flush=True)
  b,jpg,sample,hvcc,w,h,tw,th,pi,ti=valid[0]
  r=random.Random(22)
  for cut in list(range(310))+[len(b)-1,len(b)//2]:
   if cut>=len(b):continue
   meta,_=decode(b[:cut],'h');assert meta[0]!=1,(cut,meta);bad+=1
  for i in range(1200):
   q=bytearray(b);q[r.randrange(min(3000,len(q)))]^=1<<r.randrange(8)
   decode(q,'h');bad+=1
  for i in range(300):
   q=bytearray(b);q[r.randrange(3000,len(q)-2)]^=1<<r.randrange(8)
   decode(q,'h');bad+=1
  # Declared ratio/dimensions, primary extent, thumbnail relation,
  # protection, duplicate association and orientation must not pass.
  for label,q in [
      ('aspect mismatch',f.make(w,h,tw-1,th,sample,hvcc,jpg)),
      ('thumbnail ispe mismatch',f.make(w,h,tw//2,th//2,sample,hvcc,jpg)),
      ('primary ispe mismatch',f.make(w*2,h*2,tw,th,sample,hvcc,jpg)),
      ('primary no NAL',f.make(w,h,tw,th,b'\0\0\0\0',hvcc,jpg)),
      ('bad config',f.make(w,h,tw,th,sample,b'\0'+hvcc[1:],jpg)),
      ('duplicate first slice',f.make(w,h,tw,th,sample+sample,hvcc,jpg)),
      ('embedded Exif orientation',f.make(w,h,tw,th,sample,hvcc,jpg[:2]+b'\xff\xe1\x00\x08Exif\0\0'+jpg[2:])),
      ('extra EOI',f.make(w,h,tw,th,sample,hvcc,jpg+b'\xff\xd9'))]:
    assert decode(q,'h')[0][0]!=1,label;bad+=1
  for label,t,delta,raw in (
      ('reverse ref',b'thmb',4,struct.pack('>H',pi)),
      ('wrong target',b'thmb',8,struct.pack('>H',ti)),
      ('invalid property',b'ispe',0,b'irot'),
      ('protected',b'infe',10,b'\0\1'),
      ('external data ref',b'iloc',14,b'\0\1'),
      ('overlap',b'iloc',32,b[b.index(b'iloc')+18:b.index(b'iloc')+22]),
      ('forbidden brand',b'ftyp',4,b'hevc')):
    q=bytearray(b);off=q.index(t)+delta;q[off:off+len(raw)]=raw
    assert q!=b,label;assert decode(q,'h')[0][0]!=1,label;bad+=1
  print('PASS',bad,'guarded structural/truncation/mutation checks, 15 capacity/budget checks')
if __name__=='__main__':main()
