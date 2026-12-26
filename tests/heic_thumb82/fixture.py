import os,struct,io,tempfile,subprocess as S,ctypes as C
from pathlib import Path
from PIL import Image
u16=lambda *n:struct.pack('>'+len(n)*'H',*n)
u32=lambda *n:struct.pack('>'+len(n)*'I',*n)
def box(t,*v):
 p=b''.join(v);return u32(len(p)+8)+t.encode()+p
def full(t,v,*payload):return box(t,u32(v<<24),*payload)
def boxes(data,a=0,b=None):
 if b is None:b=len(data)
 while a<b:
  n,t=struct.unpack_from('>I4s',data,a);assert n>=8 and a+n<=b,(a,n,b)
  yield t,a+8,a+n
  a+=n
 assert a==b
def child(data,a,b,t):return next((i,j) for typ,i,j in boxes(data,a,b) if typ==t.encode())
def hevc_mp4(w,h,fmt='yuv420p'):
 with tempfile.TemporaryDirectory() as d:
  p=Path(d)/'raw.rgb';p.write_bytes(bytes((i*37+i//17)%256 for i in range(w*h*3)));o=Path(d)/'out.mp4'
  S.run(['ffmpeg','-hide_banner','-loglevel','error','-f','rawvideo','-pixel_format','rgb24','-video_size',f'{w}x{h}','-i',str(p),'-frames:v','1','-c:v','libx265','-pix_fmt',fmt,'-x265-params','pools=1:frame-threads=1:log-level=error:keyint=1:repeat-headers=0','-tag:v','hvc1','-y',str(o)],check=True,timeout=30)
  data=o.read_bytes()
 a,b=child(data,0,len(data),'mdat');sample=data[a:b]
 a,b=child(data,0,len(data),'moov')
 for t in ('trak','mdia','minf','stbl','stsd'):a,b=child(data,a,b,t)
 a,b=child(data,a+8,b,'hvc1');a,b=child(data,a+78,b,'hvcC');hvcc=data[a:b]
 # MP4 x265 versions may repeat parameter sets despite hvc1. For
 # the HEIF hvc1 fixture retain only VCL and non-parameter NALs;
 # VPS/SPS/PPS are carried by hvcC, as the item requires.
 p=0;coded=bytearray()
 while p<len(sample):
  n=struct.unpack_from('>I',sample,p)[0];assert n>=3 and p+4+n<=len(sample)
  typ=(sample[p+4]>>1)&63
  if typ not in (32,33,34):coded+=sample[p:p+4+n]
  p+=4+n
 return bytes(coded),hvcc
def jpeg(w,h):
 b=io.BytesIO();Image.frombytes('RGB',(w,h),bytes((i*31+i//11)%256 for i in range(w*h*3))).save(b,'JPEG',quality=90,subsampling=0);return b.getvalue()
def make(w,h,tw,th,sample,hvcc,jpg=None,primary=1,thumb=2):
 # One coded HEVC item and optional JPEG thumbnail.
 brand=b'heix' if (hvcc[17]&7 or hvcc[18]&7) else b'heic'
 ftyp=box('ftyp',brand,u32(0),b'mif1'+brand)
 hdlr=full('hdlr',0,u32(0),b'pict',bytes(12),b'picture\0')
 pitm=full('pitm',0,u16(primary))
 entries=[full('infe',2,u16(primary,0),b'hvc1',b'Primary\0')]
 props=[full('ispe',0,u32(w,h)),box('hvcC',hvcc)]
 assoc=[u16(primary)+bytes((2,0x81,0x82))]
 refs=[]
 if jpg is not None:
  entries.append(full('infe',2,u16(thumb,0),b'jpeg',b'Thumbnail\0'))
  props.append(full('ispe',0,u32(tw,th)))
  assoc.append(u16(thumb)+bytes((1,0x83)))
  refs.append(full('iref',0,box('thmb',u16(thumb,1,primary))))
 iinf=full('iinf',0,u16(len(entries)),*entries)
 iprp=box('iprp',box('ipco',*props),full('ipma',0,u32(len(assoc)),*assoc))
 def meta(off):
  ext=[u16(primary,0,1)+u32(off,len(sample))]
  if jpg is not None:ext.append(u16(thumb,0,1)+u32(off+len(sample),len(jpg)))
  iloc=full('iloc',0,b'\x44\x00',u16(len(ext)),*ext)
  return full('meta',0,hdlr,pitm,iinf,iloc,iprp,*refs)
 m=meta(0);m=meta(len(ftyp)+len(m)+8)
 return ftyp+m+box('mdat',sample,jpg or b'')
def build_real(w,h,tw,th,fmt='yuv420p',primary=1,thumb=2):
 sample,hvcc=hevc_mp4(w,h,fmt)
 no_preview=make(w,h,tw,th,sample,hvcc,primary=primary,thumb=thumb)
 with tempfile.TemporaryDirectory() as d:
  p=Path(d)/'primary.heic';p.write_bytes(no_preview)
  o=Path(d)/'primary.png'
  S.run(['heif-convert',str(p),str(o)],check=True,capture_output=True,timeout=30)
  im=Image.open(o).convert('RGB');assert im.size==(w,h)
  b=io.BytesIO();im.resize((tw,th),Image.Resampling.LANCZOS).save(b,'JPEG',quality=90,subsampling=0)
  jpg=b.getvalue()
  heic=make(w,h,tw,th,sample,hvcc,jpg,primary=primary,thumb=thumb)
  p.write_bytes(heic);o2=Path(d)/'with-thumb.png'
  S.run(['heif-convert',str(p),str(o2)],check=True,capture_output=True,timeout=30)
  assert Image.open(o2).convert('RGB').tobytes()==im.tobytes()
  libread(heic,w,h,(tw,th))
  libread(no_preview,w,h)
 return heic,jpg,no_preview,sample,hvcc
class Err(C.Structure):_fields_=[('code',C.c_int),('subcode',C.c_int),('message',C.c_char_p)]
def libread(data,w,h,thumb=None):
 l=C.CDLL('libheif.so.1')
 l.heif_context_alloc.restype=C.c_void_p
 l.heif_context_read_from_memory_without_copy.argtypes=[C.c_void_p,C.c_void_p,C.c_size_t,C.c_void_p]
 l.heif_context_read_from_memory_without_copy.restype=Err
 l.heif_context_get_primary_image_handle.argtypes=[C.c_void_p,C.POINTER(C.c_void_p)]
 l.heif_context_get_primary_image_handle.restype=Err
 for n in ('heif_image_handle_get_width','heif_image_handle_get_height','heif_image_handle_get_number_of_thumbnails'):
  getattr(l,n).argtypes=[C.c_void_p]
 l.heif_image_handle_get_list_of_thumbnail_IDs.argtypes=[C.c_void_p,C.POINTER(C.c_uint32),C.c_int]
 l.heif_image_handle_get_thumbnail.argtypes=[C.c_void_p,C.c_uint32,C.POINTER(C.c_void_p)];l.heif_image_handle_get_thumbnail.restype=Err
 l.heif_image_handle_release.argtypes=[C.c_void_p];l.heif_context_free.argtypes=[C.c_void_p]
 ctx=l.heif_context_alloc();buf=C.create_string_buffer(data)
 try:
  e=l.heif_context_read_from_memory_without_copy(ctx,buf,len(data),None);assert e.code==0,(e.code,e.message)
  p=C.c_void_p();e=l.heif_context_get_primary_image_handle(ctx,C.byref(p));assert e.code==0,(e.code,e.message)
  assert (l.heif_image_handle_get_width(p),l.heif_image_handle_get_height(p))==(w,h)
  n=l.heif_image_handle_get_number_of_thumbnails(p)
  assert n==(0 if thumb is None else 1),n
  if thumb:
   a=(C.c_uint32*1)();assert l.heif_image_handle_get_list_of_thumbnail_IDs(p,a,1)==1
   t=C.c_void_p();e=l.heif_image_handle_get_thumbnail(p,a[0],C.byref(t));assert e.code==0,(e.code,e.message)
   assert (l.heif_image_handle_get_width(t),l.heif_image_handle_get_height(t))==thumb
   l.heif_image_handle_release(t)
  l.heif_image_handle_release(p)
 finally:l.heif_context_free(ctx)
if __name__=='__main__':
 sample,hvcc=hevc_mp4(128,96);b=make(128,96,32,24,sample,hvcc,jpeg(32,24));Path('preview.heic').write_bytes(b);libread(b,128,96,(32,24));print(len(sample),len(hvcc),'libheif approved HEVC primary and declared JPEG thmb')
