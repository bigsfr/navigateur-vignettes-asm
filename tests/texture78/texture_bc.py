"""Generate native BC containers from independent block packers, with Pillow
DXGI payload decoding as the pixel oracle. KTX DFD/index layouts come from
the normative Khronos specification, PVR from Imagination's v3 specification.
This module is imported by mips.py for the full native entry test."""
from pathlib import Path
import struct as st,random,io
from PIL import Image
from bc7_block import make_any,dds
from bc4_signed_palette import palette
rng=random.Random(981)
def block(kind,seed):
 if kind==7:return make_any(seed%8)
 c0=rng.randrange(65536);c1=rng.randrange(65536)
 color=st.pack('<HHI',c0,c1,rng.getrandbits(32))
 if kind==1:return color
 if kind==2:return rng.getrandbits(64).to_bytes(8,'little')+color
 if kind==3:return bytes([rng.randrange(256),rng.randrange(256)])+rng.getrandbits(48).to_bytes(6,'little')+color
 raise AssertionError(kind)
def dims(w,h,n):
 out=[]
 for _ in range(n):
  out.append((w,h));w=max(1,w//2);h=max(1,h//2)
 return out
def dfd_bc(kind,srgb):
 model={1:128,2:129,3:130,4:131,5:132,7:134,8:131,9:132,10:128}[kind];bs=8 if kind in (1,4,8,10) else 16
 if kind==1:samples=[(0,63,1)]
 elif kind==10:samples=[(0,63,0)]
 elif kind==7:samples=[(0,127,0)]
 elif kind in (4,8):samples=[(0,63,64 if kind==8 else 0)]
 elif kind in (5,9):samples=[(0,63,64 if kind==9 else 0),(64,63,65 if kind==9 else 1)]
 else:samples=[(0,63,31 if srgb else 15),(64,63,0)]
 size=28+16*len(samples)
 return st.pack('<IIHH4B4B8B',size,0,2,size-4,model,1,2 if srgb else 1,0,3,3,0,0,bs,0,0,0,0,0,0,0)+b''.join(st.pack('<HBBIII',off,bits,chan,0,0x80000000 if kind in (8,9) else 0,0x7fffffff if kind in (8,9) else 0xffffffff) for off,bits,chan in samples)
def raw_dfd(order,srgb):
 channels=[0,1,2,31 if srgb else 15] if order=='RGBA' else [2,1,0,31 if srgb else 15]
 return st.pack('<IIHH4B4B8B',92,0,2,88,1,1,2 if srgb else 1,0,0,0,0,0,4,0,0,0,0,0,0,0)+b''.join(st.pack('<HBBIII',i*8,7,c,0,0,255) for i,c in enumerate(channels))
def pack_container(ver,kind,srgb,geometries,payload,order=None):
 w,h=geometries[0];n=len(payload);bs=(8 if kind in (1,4,8,10) else 16) if kind else 4
 if ver==1:
  internal={1:(0x83f1,0x8c4d),2:(0x83f2,0x8c4e),3:(0x83f3,0x8c4f),7:(0x8e8c,0x8e8d),4:(0x8dbb,),5:(0x8dbd,),8:(0x8dbc,),9:(0x8dbe,),10:(0x83f0,0x8c4c)}[kind][srgb] if kind else (0x8c43 if srgb else 0x8058)
  gltype=0 if kind else 0x1401;glformat=0 if kind else (0x1908 if order=='RGBA' else 0x80e1)
  return b'\xabKTX 11\xbb\r\n\x1a\n'+st.pack('<13I',0x04030201,gltype,1,glformat,internal,0x1903 if kind in (4,8) else 0x8227 if kind in (5,9) else 0x1907 if kind==10 else 0x1908,w,h,0,0,1,n,0)+b''.join(st.pack('<I',len(b))+b for b in payload)
 if ver==3:
  pix={1:7,2:9,3:11,4:12,5:13,7:15,8:12,9:13}[kind] if kind else int.from_bytes(order.lower().encode(),'little')
  return st.pack('<13I',0x03525650,0,pix,0 if kind else 0x08080808,srgb,1 if kind in (8,9) else 0,h,w,1,1,1,n,0)+b''.join(payload)
 vk={1:133,2:135,3:137,4:139,5:141,7:145,8:140,9:142,10:131}[kind]+int(srgb) if kind else ({'RGBA':37,'BGRA':44}[order] if not srgb else {'RGBA':43,'BGRA':50}[order])
 dfd=dfd_bc(kind,srgb) if kind else raw_dfd(order,srgb)
 off=80+24*n;first=(off+len(dfd)+bs-1)//bs*bs
 idx=[]
 for k,b in enumerate(payload):
  idx.append(st.pack('<3Q',first+sum(len(a) for a in payload[k+1:]),len(b),len(b)))
 return b'\xabKTX 20\xbb\r\n\x1a\n'+st.pack('<13I2Q',vk,1,w,h,0,0,1,n,0,off,len(dfd),0,0,0,0)+b''.join(idx)+dfd+bytes(first-off-len(dfd))+b''.join(payload[::-1])
def kv(key,val,padding=None):
 record=key.encode('ascii')+b'\0'+val
 pad=bytes((-len(record))%4) if padding is None else padding
 return st.pack('<I',len(record))+record+pad
def with_meta(b,ver,meta):
 a=bytearray(b)
 if ver==1:
  st.pack_into('<I',a,60,len(meta))
  return bytes(a[:64])+meta+bytes(a[64:])
 n=st.unpack_from('<I',a,40)[0];dfdoff,dfdlen=st.unpack_from('<II',a,48)
 end=dfdoff+dfdlen
 first=st.unpack_from('<Q',a,80+24*(n-1))[0]
 # infer alignment from the bytes per texel or block
 align=max(4,a[dfdoff+20]);newfirst=(end+len(meta)+align-1)//align*align
 st.pack_into('<II',a,56,end,len(meta))
 for j in range(n):
  old=st.unpack_from('<Q',a,80+24*j)[0]
  st.pack_into('<Q',a,80+24*j,old+newfirst-first)
 return bytes(a[:end])+meta+bytes(newfirst-end-len(meta))+bytes(a[first:])
def generate(d,emit,expected,bad):
 def add_case(name,ver,kind,srgb,target,geometries,images,payload,order=None):
  ext={1:'.ktx',2:'.ktx2',3:'.pvr'}[ver];blob=pack_container(ver,kind,srgb,geometries,payload,order);f=emit(name+ext,blob)
  w,h=geometries[0];selected=0
  for i,(ow,oh) in enumerate(geometries):
   if max(ow,oh)>=target and w*oh==h*ow:selected=i
  a=images[selected];ref=d/(name+'.png');a.save(ref);raw=d/(name+'.bgra');raw.write_bytes(a.tobytes('raw','BGRA'))
  expected.extend([str(target),str(w),str(h),str(a.width),str(a.height),str(f),str(ref),str(raw)])
  return blob
 # Same compressed level bytes across all three containers and both transfer functions.
 for kind in (1,2,3,7):
  for w,h,n,target in [(256,128,5,64),(13,9,4,160)]:
   gs=dims(w,h,n);payload=[];images=[]
   for j,(ww,hh) in enumerate(gs):
    b=b''.join(block(kind,i+j) for i in range(((ww+3)//4)*((hh+3)//4)));payload.append(b)
    dx={1:71,2:74,3:77,7:98}[kind]
    images.append(Image.open(io.BytesIO(dds(ww,hh,b,dx))).convert('RGBA'))
   for ver in (1,2,3):
    for srgb in (0,1):add_case(f'bc{kind}-{ver}-{w}x{h}-{srgb}',ver,kind,srgb,target,gs,images,payload)
 # Independent normalized channel oracle, not the existing DDS implementation.
 # BC4 displayed grayscale and BC5 R/G with B=0 by app policy.
 def unorm(a,b):
  d=7 if a>b else 5
  return [a,b]+[(a*(d-i)+b*i)//d for i in range(1,d)]+([0,255] if d==5 else [])
 def channels(signed):
  a,b=rng.randrange(256),rng.randrange(256)
  bits=rng.getrandbits(48)
  if signed:q=palette(a-256 if a>127 else a,b-256 if b>127 else b)
  else:q=unorm(a,b)
  return bytes([a,b])+bits.to_bytes(6,'little'),[q[(bits>>(3*j))&7] for j in range(16)]
 for kind in (4,5,8,9):
  for w,h,n,target in [(256,128,5,64),(13,9,4,160)]:
   gs=dims(w,h,n);payload=[];images=[]
   for ww,hh in gs:
    blocks=[];im=Image.new('RGBA',(ww,hh))
    for by in range((hh+3)//4):
     for bx in range((ww+3)//4):
      b,r=channels(kind in (8,9));blocks.append(b)
      if kind in (5,9):
       b,g=channels(kind in (8,9));blocks.append(b)
      for j in range(16):
       x,y=4*bx+j%4,4*by+j//4
       if x<ww and y<hh:im.putpixel((x,y),(r[j],r[j],r[j],255) if kind in (4,8) else (r[j],g[j],0,255))
    payload.append(b''.join(blocks));images.append(im)
   for ver in (1,2,3):add_case(f'rgtc{kind}-{ver}-{w}x{h}',ver,kind,0,target,gs,images,payload)
 # New raw sRGB variants and PVR mipmaps; colors differ at each level.
 gs=dims(256,128,4);images=[];payload=[]
 for j,(w,h) in enumerate(gs):
  im=Image.new('RGBA',(w,h));im.putdata([((x*13+j*31)&255,(y*11+j*17)&255,(x^y^j*19)&255,(x*3+y*7+j*9)&255) for y in range(h) for x in range(w)])
  images.append(im)
 for ver in (1,2,3):
  for order in ('RGBA','BGRA'):
   for srgb in (0,1):add_case(f'raw-{ver}-{order}-{srgb}',ver,0,srgb,64,gs,images,[a.tobytes('raw',order) for a in images],order)
 # Malformed compressed inputs (geometry, descriptor, alpha, offset, count).
 for ver in (1,2,3):
  gs=dims(8,8,4);payload=[b''.join(block(7,i) for i in range(((w+3)//4)*((h+3)//4))) for w,h in gs]
  b=pack_container(ver,7,0,gs,payload)
  inv=[b[:i] for i in [0,1,4,11,51,len(b)-1]]+[b+b'\0']
  def mut(off,fmt,v):
   a=bytearray(b);st.pack_into(fmt,a,off,v);inv.append(a)
  if ver==1:
   for off,v in [(16,1),(24,0x1908),(56,0),(64,0),(28,0x8e8f)]:mut(off,'<I',v)
   at=68
  elif ver==2:
   dfdoff=st.unpack_from('<I',b,48)[0]
   for off,v in [(12,144),(40,0),(52,60),(dfdoff+12,0x01010186),(dfdoff+20,8),(dfdoff+28,0x013f0000),(dfdoff+40,0)]:mut(off,'<I',v)
   mut(80,'<Q',st.unpack_from('<Q',b,80)[0]+1)
   at=st.unpack_from('<Q',b,80)[0]
  else:
   for off,v in [(4,2),(8,14),(44,0),(32,2),(40,6),(48,4)]:mut(off,'<I',v)
   at=52
  # Reserved BC7 mode in selected level 0.
  a=bytearray(b);a[at]=0;inv.append(a)
  for a in inv:bad.append(str(emit(f'badbc{len(bad)}.ktx',a)))

 # Invalid RGTC saliency/DFD mismatches and signed declaration mismatch.
 for kind in (4,5,8,9):
  for ver in (1,2,3):
   gs=dims(8,8,4);payload=[bytes((8 if kind in (4,8) else 16)*((w+3)//4)*((h+3)//4)) for w,h in gs]
   b=pack_container(ver,kind,0,gs,payload)
   inv=[b[:-1],b+b'\0']
   def mutate(off,fmt,v):
    a=bytearray(b);st.pack_into(fmt,a,off,v);inv.append(a)
   if ver==1:
    mutate(32,'<I',0x1908)
   elif ver==2:
    dfdoff=st.unpack_from('<I',b,48)[0]
    mutate(dfdoff+12,'<I',0x00020183)
    mutate(dfdoff+28,'<I',0x403f0000 if kind in (4,5) else 0x3f0000)
    mutate(dfdoff+36,'<I',0x1)
   else:
    mutate(16,'<I',1);mutate(20,'<I',2)
   for a in inv:bad.append(str(emit(f'badrgtc{len(bad)}.ktx',a)))

 # Real KTX orientation values (1 and 2 syntax) applied AFTER mip select.
 # Pixel oracle is independent Pillow transforms, including clipped blocks
 # and non-square/odd dimensions.
 for kind in (0,1,7,9):
  for w,h,n,target in [(256,128,4,64),(9,7,3,160)]:
   gs=dims(w,h,n);payload=[];images=[]
   for j,(ww,hh) in enumerate(gs):
    if kind==0:
     im=Image.new('RGBA',(ww,hh));im.putdata([((x*13+j*31)&255,(y*11+j*17)&255,(x^y^j*19)&255,(x*3+y*7+j*9)&255) for y in range(hh) for x in range(ww)]);b=im.tobytes()
    elif kind==9:
     blocks=[];im=Image.new('RGBA',(ww,hh))
     for by in range((hh+3)//4):
      for bx in range((ww+3)//4):
       b,r=channels(True);blocks.append(b);b,g=channels(True);blocks.append(b)
       for k in range(16):
        x,y=4*bx+k%4,4*by+k//4
        if x<ww and y<hh:im.putpixel((x,y),(r[k],g[k],0,255))
     b=b''.join(blocks)
    else:
     b=b''.join(block(kind,i+j) for i in range(((ww+3)//4)*((hh+3)//4)))
     im=Image.open(io.BytesIO(dds(ww,hh,b,71 if kind==1 else 98))).convert('RGBA')
    payload.append(b);images.append(im)
   for ver in (1,2):
    original=pack_container(ver,kind,0,gs,payload,'RGBA')
    for orientation in ('rd','ru','ld','lu'):
     val=orientation.encode()+b'\0' if ver==2 else f'S={orientation[0]},T={orientation[1]}'.encode()+b'\0'
     meta=kv('KTXorientation',val)+kv('KTXswizzle',b'rgba\0')+kv('KTXwriter',b'Synthetic reference\0')+kv('KTXwriterScParams',b'no compression\0')
     blob=with_meta(original,ver,meta)
     name=f'orient-{kind}-{ver}-{w}x{h}-{orientation}';f=emit(name+('.ktx' if ver==1 else '.ktx2'),blob)
     a=images[0]
     for im in images[1:]:
      if max(im.size)>=target and w*im.height==h*im.width:a=im
     if orientation[0]=='l':a=a.transpose(Image.Transpose.FLIP_LEFT_RIGHT)
     if orientation[1]=='u':a=a.transpose(Image.Transpose.FLIP_TOP_BOTTOM)
     ref=d/(name+'.png');a.save(ref);raw=d/(name+'.bgra');raw.write_bytes(a.tobytes('raw','BGRA'));expected.extend([str(target),str(w),str(h),str(a.width),str(a.height),str(f),str(ref),str(raw)])
 # Metadata malformed: duplicates, malformed lengths, non-zero padding,
 # unsupported transform, bad key, incorrect offset and KTX2 ordering.
 for ver in (1,2):
  original=pack_container(ver,0,0,[(4,4)],[bytes(64)],'RGBA')
  val=b'S=r,T=d\0' if ver==1 else b'rd\0'
  ori=kv('KTXorientation',val);writer=kv('KTXwriter',b'test\0')
  invalid=[ori+ori,kv('KTXorientation',val[:-1]),kv('KTXorientation',b'zz\0'),kv('KTXswizzle',b'rrrr\0'),kv('KTXfoo',b'x'),kv('KTXwriter',b''),st.pack('<I',0xffffffff)+bytes(4),ori[:-1]+b'\x80']
  if ver==2:invalid.append(writer+ori)
  for m in invalid:
   bad.append(str(emit(f'badmeta{len(bad)}.ktx',with_meta(original,ver,m))))
  a=bytearray(with_meta(original,ver,ori))
  st.pack_into('<I',a,60,0xffffffff);bad.append(str(emit(f'badmeta{len(bad)}.ktx',a)))
  if ver==2:
   a=bytearray(with_meta(original,ver,ori));st.pack_into('<I',a,56,1);bad.append(str(emit(f'badmeta{len(bad)}.ktx',a)))

 # RGB-only DXT1 / BC1 alternate enum; palette index 3 must be black
 # but opaque when c0 <= c1. Independent RGBA DDS oracle followed by
 # alpha force; first block explicitly selects palette entry 3.
 for w,h,n,target in [(256,128,5,64),(13,9,4,160)]:
  gs=dims(w,h,n);payload=[];images=[]
  for ww,hh in gs:
   b=st.pack('<HHI',0,65535,0xffffffff)+b''.join(block(1,i) for i in range(((ww+3)//4)*((hh+3)//4)-1))
   im=Image.open(io.BytesIO(dds(ww,hh,b,71))).convert('RGBA');im.putalpha(255)
   assert im.getpixel((0,0))==(0,0,0,255)
   payload.append(b);images.append(im)
  for ver in (1,2):
   for srgb in (0,1):add_case(f'bc1-rgb-{ver}-{w}x{h}-{srgb}',ver,10,srgb,target,gs,images,payload)
 # BC1 RGB enum may not be paired with an alpha-bearing descriptor.
 for ver in (1,2):
  b=bytearray(pack_container(ver,10,0,[(4,4)],[st.pack('<HHI',0,65535,0xffffffff)]))
  if ver==1:st.pack_into('<I',b,32,0x1908)
  else:dfd=st.unpack_from('<I',b,48)[0];st.pack_into('<I',b,dfd+28,0x013f0000)
  bad.append(str(emit(f'badbc1rgb{len(bad)}.ktx',b)))
 # Targeted deterministic malformed-metadata fuzz: every record length is
 # guaranteed larger than actual payload, or an unrecognized key. Guard
 # pages on input and output in the actual native entry point.
 for ver in (1,2):
  b=pack_container(ver,0,0,[(4,4)],[bytes(64)],'RGBA')
  for j in range(150):
   n=4*rng.randrange(1,32)
   if j%2==0:
    meta=st.pack('<I',0x80000000+rng.randrange(0x7fffffff))+rng.randbytes(n)
   else:
    meta=kv('Unknown'+str(j),rng.randbytes(n))
   bad.append(str(emit(f'badmetafuzz{len(bad)}.ktx',with_meta(b,ver,meta))))
