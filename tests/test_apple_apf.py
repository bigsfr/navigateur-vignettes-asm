import os,random,subprocess,struct,tempfile
from pathlib import Path
from PIL import Image
import test_retro_misc as t
u=lambda *a:struct.pack('<'+'H'*len(a),*a)
def make(h):
 r=random.Random(h); table=b''.join(u((p*743+i*195)%4096) for p in range(3) for i in range(16))
 dirs=[]; lines=[]; plain=[]
 for y in range(h):
  a=r.randbytes(60); b=r.randbytes(1); c=r.randbytes(4); d=r.randbytes(1)
  row=a+b*20+c*10+d*40
  comp=bytes([59])+a+bytes([0x40+19])+b+bytes([0x80+9])+c+bytes([0xc0+9])+d
  dirs.append(u(len(comp),y%3));lines.append(comp); pal=t.shr_pal(table,32*(y%3));plain.extend(pal[n] for v in row for n in (v>>4,v&15))
 body=b'\x04MAIN'+u(0,320,3)+table+u(h)+b''.join(dirs+lines)
 return struct.pack('<I',4+len(body))+body,b''.join(plain)
if os.environ.get('NO_EXTERNAL_RECOIL')=='1': print('NOTICE: external RECOIL not available; source raster comparison and guard tests only')
if __name__=='__main__':
 with tempfile.TemporaryDirectory() as d:
  t.TMP=d;t.build()
  for h in (1,9,47,200,1024):
   b,ref=make(h);meta,ras=t.run_asm('f',b);assert ras==ref
   if h==200 and os.environ.get('NO_EXTERNAL_RECOIL')!='1':
    # Reference RAW SHR of the same synthetic image: independent pixel producer,
    # external rasterizer. RECOIL does not read the APF container itself.
    rnd=random.Random(200); raw=bytearray()
    for y in range(200):
     a=rnd.randbytes(60); bb=rnd.randbytes(1); c=rnd.randbytes(4); dd=rnd.randbytes(1)
     raw.extend(a+20*bb+10*c+40*dd)
    pal=b''.join(u((p*743+i*195)%4096) for p in range(3) for i in range(16))
    raw.extend(bytes(y%3 for y in range(200))+bytes(56)+pal+bytes(512-len(pal)))
    p=Path(d)/'truth.shr';p.write_bytes(raw);png=Path(d)/'external.png'
    subprocess.run([os.environ.get('RECOIL2PNG','recoil2png'),'-o',str(png),str(p)],check=True)
    assert Image.open(png).convert('RGBA').tobytes('raw','BGRA')==ras
    print('PASS 64000 APF pixels vs independently rasterized equivalent SHR')
   for cut in (1,14,100,len(b)//2,len(b)-1):
    rc,out=t.guard('f',b[:cut]);assert rc==0 and t.parse_guard(out)['rc']=='0'
   print('PASS APF',h,'rows and guarded truncations')
  b,_=make(9);r=random.Random(22)
  for i in range(150):
   q=bytearray(b);q[r.randrange(4,len(q))]^=1<<r.randrange(8);rc,out=t.guard('f',q);assert rc==0
  # Apple File Type Note C0/0002 permits arbitrary blocks and MULTIPAL.
  # Our strict MAIN-only decoder must refuse; never show an approximate
  # grayscale/16-colour fallback as if it were the 3200-colour original.
  def block(kind,body):
   payload=bytes([len(kind)])+kind+body;return struct.pack('<I',4+len(payload))+payload
  unknown=block(b'UNKNOWN',b'application metadata')
  multipal=block(b'MULTIPAL',u(9)+b''.join(u((y*331+i*53)%4096) for y in range(9) for i in range(16)))
  for bad in (unknown+b,b+multipal,multipal+b):
   assert t.run_asm('f',bad)[0][0]==0
   rc,out=t.guard('f',bad);assert rc==0 and t.parse_guard(out)['rc']=='0'
  print('PASS unknown-block before MAIN and MULTIPAL placement rejected (MAIN-only subset)')
  print('PASS 150 mutated APF streams under guards')
