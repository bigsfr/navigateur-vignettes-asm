"""Generate DNG CFA data + a separate reduced-size JPEG IFD; LibRaw is a test-only oracle."""
import struct as st, io,ctypes as C,sys
from PIL import Image
def make(end='<',w=96,h=64,pw=64,ph=48):
 def pack(fmt,*v): return st.pack(end+fmt,*v)
 def tag(key,typ,val):
  if typ in [3,4]: data=pack(str(len(val))+('H' if typ==3 else 'I'),*val);cnt=len(val)
  elif typ==10: data=b''.join(pack('ii',a,b) for a,b in val);cnt=len(val)
  else:data=val;cnt=len(data)
  return (key,typ,cnt,data)
 def ifd(tags,offset,nex):
  tags=sorted(tags);tail=bytearray();head=bytearray()
  for k,t,n,data in tags:
   if len(data)>4:
    a=offset+2+len(tags)*12+4+len(tail);tail+=data
    if len(tail)%2: tail+=b'\0'
    data=pack('I',a)
   head+=pack('HHI',k,t,n)+data.ljust(4,b'\0')
  return pack('H',len(tags))+head+pack('I',nex)+tail
 raw=b''.join(pack('H',(((x*13+y*23)^(y//2))%4096)) for y in range(h) for x in range(w))
 im=Image.frombytes('RGB',(pw,ph),bytes((i//2+i//pw+i%11)%237 for i in range(pw*ph*3)))
 jf=io.BytesIO();im.save(jf,format='JPEG',quality=92,subsampling=0);jpeg=jf.getvalue()
 def rawtags(off):
  return [tag(k,t,v) for k,t,v in [(254,4,[0]),(256,4,[w]),(257,4,[h]),(258,3,[16]),(259,3,[1]),(262,3,[32803]),(271,2,b'Open Sample\0'),(272,2,b'Synthetic Bayer\0'),(273,4,[off]),(274,3,[1]),(277,3,[1]),(278,4,[h]),(279,4,[len(raw)]),(284,3,[1]),(33421,3,[2,2]),(33422,1,bytes([0,1,1,2])),(50706,1,bytes([1,4,0,0])),(50707,1,bytes([1,1,0,0])),(50708,2,b'Synthetic Bayer\0'),(50710,1,bytes([0,1,2])),(50711,3,[1]),(50714,3,[0]),(50717,4,[4095]),(50721,10,[(int(i in (0,4,8)),1) for i in range(9)]),(50778,3,[21])]]
 def prevtags(off):
  return [tag(k,t,v) for k,t,v in [(254,4,[1]),(256,4,[pw]),(257,4,[ph]),(258,3,[8]*3),(259,3,[7]),(262,3,[6]),(273,4,[off]),(274,3,[1]),(277,3,[3]),(278,4,[ph]),(279,4,[len(jpeg)]),(284,3,[1])]]
 p0=8;p1=p0+len(ifd(rawtags(0),p0,0));pixels=p1+len(ifd(prevtags(0),p1,0));po=pixels+len(raw)
 buf=(b'II' if end=='<' else b'MM')+pack('HI',42,p0)+ifd(rawtags(pixels),p0,p1)+ifd(prevtags(po),p1,0)+raw+jpeg
 return buf,jpeg
def libraw_check(buf,jpeg):
 L=C.CDLL('libraw.so.23');P=C.c_void_p
 L.libraw_init.restype=P;L.libraw_init.argtypes=[C.c_uint]
 for f,args in [('libraw_open_buffer',[P,P,C.c_size_t]),('libraw_unpack',[P]),('libraw_unpack_thumb',[P]),('libraw_get_raw_width',[P]),('libraw_get_raw_height',[P]),('libraw_close',[P])]:getattr(L,f).argtypes=args
 ctx=L.libraw_init(0);b=C.create_string_buffer(buf)
 try:
  assert L.libraw_open_buffer(ctx,b,len(buf))==0
  assert L.libraw_unpack(ctx)==0
  assert L.libraw_get_raw_width(ctx)==96 and L.libraw_get_raw_height(ctx)==64
  assert L.libraw_unpack_thumb(ctx)==0
  L.libraw_dcraw_make_mem_thumb.argtypes=[P,C.POINTER(C.c_int)];L.libraw_dcraw_make_mem_thumb.restype=P
  err=C.c_int();m=L.libraw_dcraw_make_mem_thumb(ctx,C.byref(err));assert m and not err.value
  try:
   kind=st.unpack('=i',C.string_at(m,4))[0];size=st.unpack('=I',C.string_at(m+12,4))[0]
   assert kind==1 and 0<size<1000000;ref=C.string_at(m+16,size); assert Image.open(io.BytesIO(ref)).convert("RGB").tobytes()==Image.open(io.BytesIO(jpeg)).convert("RGB").tobytes()
  finally:L.libraw_dcraw_clear_mem.argtypes=[P];L.libraw_dcraw_clear_mem(m)
 finally:L.libraw_close(ctx)
if __name__=='__main__':
 for e in '<>':
  b,j=make(e);libraw_check(b,j)
 print('Both endian DNGs: 96x64 native Bayer frames unpacked by LibRaw; 64x48 preview extracted by LibRaw, JPEG pixels exact.')
