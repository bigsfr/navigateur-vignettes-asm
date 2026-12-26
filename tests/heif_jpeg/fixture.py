import struct,io,ctypes as C
from pathlib import Path
from PIL import Image
u16=lambda *n:struct.pack('>'+len(n)*'H',*n)
u32=lambda *n:struct.pack('>'+len(n)*'I',*n)
def box(t,*v):
 p=b''.join(v);return u32(len(p)+8)+t.encode()+p
def full(t,v,*payload):return box(t,u32(v<<24),*payload)
def make(jpg,w,h,ext='mif1'):
 ftyp=box('ftyp',ext.encode(),u32(0),b'mif1jpeg')
 hdlr=full('hdlr',0,u32(0),b'pict',bytes(12),b'picture\0')
 pitm=full('pitm',0,u16(1))
 infe=full('infe',2,u16(1,0),b'jpeg',b'JPEG\0')
 iinf=full('iinf',0,u16(1),infe)
 ispe=full('ispe',0,u32(w,h))
 # Association to essential ispe.
 iprp=box('iprp',box('ipco',ispe),full('ipma',0,u32(1),u16(1),bytes((1,0x81))))
 def meta(off):
  iloc=full('iloc',0,b'\x44\x00',u16(1,1,0,1),u32(off,len(jpg)))
  return full('meta',0,hdlr,pitm,iinf,iloc,iprp)
 m=meta(0);m=meta(len(ftyp)+len(m)+8)
 return ftyp+m+box('mdat',jpg)
def jpeg(w,h):
 b=io.BytesIO();Image.frombytes('RGB',(w,h),bytes((i*37+i//17)%256 for i in range(w*h*3))).save(b,'JPEG',quality=90,subsampling=0);return b.getvalue()
class Err(C.Structure):_fields_=[('code',C.c_int),('subcode',C.c_int),('message',C.c_char_p)]
def libread(data):
 h=C.CDLL('libheif.so.1')
 h.heif_context_alloc.restype=C.c_void_p
 h.heif_context_read_from_memory_without_copy.argtypes=[C.c_void_p,C.c_void_p,C.c_size_t,C.c_void_p]
 h.heif_context_read_from_memory_without_copy.restype=Err
 h.heif_context_get_primary_image_handle.argtypes=[C.c_void_p,C.POINTER(C.c_void_p)]
 h.heif_context_get_primary_image_handle.restype=Err
 h.heif_image_handle_get_width.argtypes=[C.c_void_p];h.heif_image_handle_get_height.argtypes=[C.c_void_p]
 h.heif_image_handle_release.argtypes=[C.c_void_p];h.heif_context_free.argtypes=[C.c_void_p]
 ct=h.heif_context_alloc();buf=C.create_string_buffer(data);e=h.heif_context_read_from_memory_without_copy(ct,buf,len(data),None);print('read',e.code,e.subcode,e.message)
 if e.code==0:
  handle=C.c_void_p();e=h.heif_context_get_primary_image_handle(ct,C.byref(handle));print('primary',e.code,e.subcode,e.message)
  if e.code==0:
   print('dims',h.heif_image_handle_get_width(handle),h.heif_image_handle_get_height(handle));h.heif_image_handle_release(handle)
 h.heif_context_free(ct)
if __name__=='__main__':
 b=make(jpeg(128,96),128,96);Path('probe.heif').write_bytes(b);libread(b)
