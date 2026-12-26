"""JPEG-in-HEIF fixture accepted by libheif; pixel oracle = native bare JPEG."""
import os,random,subprocess,struct,tempfile,ctypes as C,sys
from pathlib import Path
import fixture as f
from PIL import Image
import io
ROOT=Path(__file__).resolve().parents[2]
def libvalidate(data,w,h):
 l=C.CDLL('libheif.so.1')
 l.heif_context_alloc.restype=C.c_void_p
 l.heif_context_read_from_memory_without_copy.argtypes=[C.c_void_p,C.c_void_p,C.c_size_t,C.c_void_p]
 l.heif_context_read_from_memory_without_copy.restype=f.Err
 l.heif_context_get_primary_image_handle.argtypes=[C.c_void_p,C.POINTER(C.c_void_p)]
 l.heif_context_get_primary_image_handle.restype=f.Err
 l.heif_image_handle_get_width.argtypes=[C.c_void_p];l.heif_image_handle_get_height.argtypes=[C.c_void_p]
 l.heif_image_handle_release.argtypes=[C.c_void_p];l.heif_context_free.argtypes=[C.c_void_p]
 ctx=l.heif_context_alloc()
 try:
  buf=C.create_string_buffer(data);e=l.heif_context_read_from_memory_without_copy(ctx,buf,len(data),None);assert e.code==0,(e.code,e.message)
  handle=C.c_void_p();e=l.heif_context_get_primary_image_handle(ctx,C.byref(handle));assert e.code==0,(e.code,e.message)
  assert (l.heif_image_handle_get_width(handle),l.heif_image_handle_get_height(handle))==(w,h)
  l.heif_image_handle_release(handle)
 finally:l.heif_context_free(ctx)
def main():
 with tempfile.TemporaryDirectory() as td:
  d=Path(td);o=d/'h.o';exe=d/'h'
  subprocess.run([os.environ.get('NASM','nasm'),'-felf64','-I',str(ROOT)+'/',str(ROOT/'tests/heif_jpeg/harness.asm'),'-o',str(o)],check=True)
  subprocess.run(['cc','-O2','-no-pie',str(ROOT/'tests/heif_jpeg/harness.c'),str(o),'-o',str(exe)],check=True)
  def decode(data,kind,sz=160,*caps):
   p=d/'d';p.write_bytes(data);q=subprocess.run([str(exe),kind,str(p),str(sz),*map(str,caps)],capture_output=True,timeout=5);assert q.returncode==0,(q.returncode,q.stderr)
   return struct.unpack_from('<8I',q.stdout),q.stdout[32:]
  count=0;bad=0;valid=[]
  for w,h in ((1,1),(32,64),(128,96),(320,320),(511,257),(1024,512)):
   jpg=f.jpeg(w,h)
   for brand in ('mif1','jpeg'):
    heif=f.make(jpg,w,h,brand);libvalidate(heif,w,h)
    valid.append(heif)
    for sz in (64,160,256):
     bare,pix=decode(jpg,'j',sz);meta,ras=decode(heif,'h',sz)
     assert bare[0]==1 and meta[0]==1 and bare[:6]==meta[:6] and ras==pix,(w,h,brand,sz,bare,meta)
     count+=1
    for caps in ((1,32<<20),(16<<20,1),(16<<20,32<<20,1)):
     meta,_=decode(heif,'h',160,*caps); assert meta[0]!=1,(w,h,caps,meta)
  # Independent pixel decode of full-resolution 4:4:4 JPEGs; the
  # libheif installation lacks its JPEG codec plugin.
  for w,h in ((1,1),(32,64),(128,96)):
   raw=f.jpeg(w,h);m,bgra=decode(f.make(raw,w,h),'h',256)
   pix=Image.open(io.BytesIO(raw)).convert('RGBA').tobytes('raw','BGRA')
   assert m[0]==1 and (m[3],m[4])==(w,h) and len(bgra)==len(pix)
   errs=[abs(a-b) for a,b in zip(bgra,pix)]
   maxerr=max(errs);mae=sum(errs)/len(errs)
   assert maxerr<=6 and mae<=1.5,(w,h,mae,maxerr)
   print('Pillow external pixel comparison',w,h,'MAE',round(mae,4),'max',maxerr)
  print('PASS',count,'wrapped vs bare exact (libheif accepted 12 containers)',flush=True)
  b=valid[4];r=random.Random(1)
  # All strict prefix cuts except trailing mdat are unambiguously invalid.
  for cut in list(range(0,260))+[len(b)-1,len(b)//2]:
   if cut>=len(b):continue
   meta,_=decode(b[:cut],'h');assert meta[0]!=1,(cut,meta);bad+=1
  for i in range(600):
   q=bytearray(b);q[r.randrange(min(300,len(q)))]^=1<<r.randrange(8)
   decode(q,'h');bad+=1
  for i in range(250):
   q=bytearray(b);q[r.randrange(300,len(q)-2)]^=1<<r.randrange(8)
   decode(q,'h');bad+=1
  for name,mutation in (
      ('dimensions',lambda x:f.make(f.jpeg(32,64),33,64)),
      ('hidden',lambda x:x.replace(b'\x02\0\0\0\0\x01',b'\x02\0\0\x01\0\x01',1)),
      ('protected',lambda x:x.replace(b'\0\x01\0\0jpeg',b'\0\x01\0\x01jpeg',1)),
      ('external',lambda x:x.replace(b'\x44\0\0\x01\0\x01\0\0\0\x01',b'\x44\0\0\x01\0\x01\0\x01\0\x01',1)),
      ('wrong item',lambda x:x.replace(b'\x00\x01\x01\x81',b'\x00\x02\x01\x81',1))):
   q=mutation(b);assert q!=b,name;meta,_=decode(q,'h');assert meta[0]!=1,(name,meta);bad+=1
  # Exact metadata rejection at declared offsets.
  for label,typ,delta,raw in (
      ('extent before mdat',b'iloc',18,struct.pack('>I',0)),
      ('extent outside file',b'iloc',22,struct.pack('>I',0xffffffff)),
      ('multiple extents',b'iloc',16,b'\0\x02'),
      ('association zero',b'ipma',15,b'\x80'),
      ('unsupported property',b'ispe',0,b'irot'),
      ('not JPEG item',b'infe',12,b'hvc1'),
      ('protection',b'infe',10,b'\0\x01'),
      ('HEVC brand',b'ftyp',4,b'heic'),
      ('AVIF brand',b'ftyp',4,b'avif')):
   q=bytearray(b);off=q.index(typ)+delta;q[off:off+len(raw)]=raw
   assert q!=b,label;meta,_=decode(q,'h');assert meta[0]!=1,(label,meta)
   bad+=1
  # Add an iref within meta and keep mdat offset valid; policy refuses
  # relations even if the remaining metadata would otherwise be valid.
  q=bytearray(b);meta_start=q.index(b'meta')-4;mp=q.index(b'mdat')-4
  rel=f.full('iref',0);old=struct.unpack_from('>I',q,meta_start)[0]
  struct.pack_into('>I',q,meta_start,old+len(rel));il=q.index(b'iloc')+18
  old_off=struct.unpack_from('>I',q,il)[0];struct.pack_into('>I',q,il,old_off+len(rel))
  q[mp:mp]=rel;meta,_=decode(q,'h');assert meta[0]!=1;bad+=1
  print('PASS',bad,'guarded truncation/mutation/structural refusal cases + 36 buffer/budget checks')
if __name__=='__main__':main()
