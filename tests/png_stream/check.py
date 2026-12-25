"""Cross-version exact native PNG thumbnails, guarded exact allocation."""
import pathlib as P, tempfile, subprocess as S,sys,struct,zlib,time,random
import numpy as np
from PIL import Image,ImageDraw
R=P.Path(__file__).resolve().parents[2]
BASE=P.Path(sys.argv[1]).resolve() if len(sys.argv)>1 else R.parent/'scroll-candidate'
assert BASE.is_dir(), 'Pass a V60 checkout path (main 7f21c5f)'
assert S.check_output(['git','-C',str(BASE),'rev-parse','HEAD^{tree}'],text=True).strip()=='ed5739158b2dd10c380a421938d9f1d87023b6d3'
def build(d,name,root,force=False):
 a=d/f'{name}.asm';a.write_text('bits 64\ndefault rel\nglobal DecodePngThumbNative\n%include "decoders.inc"\n%include "jpeg-perf-v42.inc"\n%include "jpeg-perf-v43.inc"\nsection .note.GNU-stack noalloc noexec nowrite progbits\n')
 S.run(['nasm','-I',str(root)+'/', '-f','elf64',*(['-DPNG_ST_MIN_RAW=4194304'] if force else []),str(a),'-o',str(d/f'{name}.o')],cwd=root,check=True)
 S.run(['cc','-O2','-Wall','-Werror','-no-pie',str(R/'tests/png_stream/probe.c'),str(d/f'{name}.o'),'-o',str(d/name)],check=True)
 return d/name
def chunk(t,data):return struct.pack('>I',len(data))+t+data+struct.pack('>I',zlib.crc32(t+data))
def make(w,h,dep,typ,raw,strategy,split=True,pal=None,trns=None):
 comp=zlib.compressobj(0 if strategy==-1 else 6,zlib.DEFLATED,15,8,zlib.Z_DEFAULT_STRATEGY if strategy==-1 else strategy)
 z=comp.compress(raw)+comp.flush()
 data=b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',w,h,dep,typ,0,0,0))
 if pal is not None:data+=chunk(b'PLTE',pal)
 if trns is not None:data+=chunk(b'tRNS',trns)
 # Fragment across DEFLATE block, bit and 32KB history boundaries.
 if split:
  off=0
  while off<len(z):
   n=1 if off==0 else 9973+(off%601)
   data+=chunk(b'IDAT',z[off:off+n]);off+=n
 else:data+=chunk(b'IDAT',z)
 return data+chunk(b'IEND',b'')
def run(d,exe,path,t,reps):
 out=d/(exe.name+'.bgra')
 r=S.run([str(exe),str(path),str(t),str(out),str(reps)],capture_output=True,text=True,timeout=10)
 if r.returncode:raise RuntimeError((exe.name,path.name,r.returncode,r.stdout,r.stderr))
 a=r.stdout.split();return tuple(map(int,a[:6]))+(float(a[6]),)+tuple(map(int,a[7:]))+(out.read_bytes() if a[0]=='1' else b'',)
def check(d,exes,path,t,reps=1,stream=True,success=True):
 x=run(d,exes[0],path,t,reps);y=run(d,exes[1],path,t,reps)
 assert x[:5]==y[:5],(path.name,t,x[:-1],y[:-1])
 if success:assert x[0]==1
 if x[0]==1:
  assert x[-1]==y[-1] and x[7:9]==y[7:9],(path.name,t,x[:-1],y[:-1])
  if stream:assert y[5]<x[5]/2,(path.name,x[5],y[5])
 return x,y
def main():
 with tempfile.TemporaryDirectory() as td:
  d=P.Path(td);prod=[build(d,'v60',BASE),build(d,'v61',R)];exes=[prod[0],build(d,'v61-forced-test',R,True)]
  rng=np.random.default_rng(42);n=0
  for typ,dep in [(0,1),(0,2),(0,4),(0,8),(0,16),(2,8),(2,16),(3,1),(3,2),(3,4),(3,8),(4,8),(4,16),(6,8),(6,16)]:
   channels={0:1,2:3,3:1,4:2,6:4}[typ];w=8192 if dep<8 else 2048
   stride=(w*channels*dep+7)//8;h=4194304//(stride+1)+2
   x=np.arange(stride,dtype=np.uint32);rows=[]
   for j in range(h):
    # Arbitrary valid filtered bytes, all filter types, repeated row shapes.
    f=j%5;vals=((x//7+j//9+(x%19)*3+(j%17))%256).astype(np.uint8)
    rows.append(bytes([f])+vals.tobytes())
   raw=b''.join(rows);pal=bytes(rng.integers(0,256,3*(1<<dep),dtype=np.uint8)) if typ==3 else None
   trns=bytes(rng.integers(0,256,1<<dep,dtype=np.uint8)) if typ==3 else None
   for strategy in (-1,zlib.Z_FIXED,zlib.Z_DEFAULT_STRATEGY):
    p=d/f'format-{typ}-{dep}-{strategy}.png';p.write_bytes(make(w,h,dep,typ,raw,strategy,pal=pal,trns=trns))
    for t in (64,160,256):
     a,b=check(d,exes,p,t);n+=1
    print(p.name,w,h,'exact',a[5],b[5],flush=True)
  print(n,'forced-threshold stream pixel-exact all color/depth/stored/fixed/dynamic + fragmented IDAT (test-only threshold)')
  # Large smooth and detailed scenes, compare actual V60 selective path not full raster.
  for w,h in [(1920,1080),(3840,2160),(4096,4096)]:
   x=np.arange(w)[None,:];y=np.arange(h)[:,None]
   for mode in ('smooth','detail'):
    arr=np.empty((h,w,4),np.uint8)
    if mode=='smooth':
     arr[:,:,0]=(x*255//w+y//37)%256;arr[:,:,1]=(y*255//h+x//61)%256;arr[:,:,2]=((x//13+y//17)%2)*180+35
    else:
     arr[:,:,0]=rng.integers(0,256,(h,w),np.uint8);arr[:,:,1]=((x//7+y//11)%2)*190+30;arr[:,:,2]=np.clip(100+65*np.sin(x/47)+65*np.cos(y/31),0,255)
    arr[:,:,3]=(x+y)%256
    im=Image.fromarray(arr,'RGBA');ImageDraw.Draw(im).text((w//3,h//3),'Detail PNG 0123456789',fill=(0,0,0,255),stroke_width=1)
    p=d/f'{w}x{h}-{mode}.png';im.save(p,compress_level=4)
    a,b=check(d,prod,p,160,3,stream=w!=1920)
    if w==1920:assert a[5]==b[5]
    print(p.name,f'{a[6]:.3f} -> {b[6]:.3f} ms, work {a[5]}->{b[5]} bytes, exact', ('contiguous by policy' if w==1920 else 'stream'),flush=True)
  # Wide rows span multiple compactions; a periodic 32KB-scale pattern
  # forces long-distance matches across DEFLATE window boundaries.
  for w,h,dep in [(20000,64,8),(65535,9,16)]:
   stride=w*4*(dep//8);base=bytes(rng.integers(0,256,32000,dtype=np.uint8))
   raw=b''.join(bytes([j%5])+(base*((stride+31999)//32000))[:stride] for j in range(h))
   p=d/f'wide-{w}-{dep}.png';p.write_bytes(make(w,h,dep,6,raw,zlib.Z_DEFAULT_STRATEGY))
   a,b=check(d,exes,p,256);print('wide partial row',w,h,dep,'exact work',a[5],b[5])
  # Explicit invalid late filter after many successful streaming rows.
  w,h=2048,520;raw=b''.join(bytes([0 if j<h-1 else 5])+bytes(w*4) for j in range(h))
  p=d/'invalid-late-filter.png';p.write_bytes(make(w,h,8,6,raw,zlib.Z_DEFAULT_STRATEGY))
  a,b=check(d,exes,p,160,stream=False,success=False);assert a[0]==b[0]==0
  print('invalid last-row filter rejected, no successful partial thumbnail')
  # Valid 4MB raw stream for malformed/capacity guards.
  w,h=2048,520;raw=b''.join(bytes([j%5])+bytes((i+j)%256 for i in range(w*4)) for j in range(h))
  buf=make(w,h,8,6,raw,zlib.Z_DEFAULT_STRATEGY)
  ok=bad=0;rand=random.Random(44)
  for j in range(60):
   if j<30:alter=buf[:max(33,len(buf)*j//30)]
   else:
    alter=bytearray(buf);i=rand.randrange(33,len(buf));alter[i]^=1<<(j%8)
   p=d/'malformed.png';p.write_bytes(alter)
   a,b=check(d,exes,p,160,stream=False,success=False)
   if a[0]==1:ok+=1
   else:bad+=1
  print('60 guarded malformed stream cases:',ok,'exact recoveries,',bad,'same refusals')
if __name__=='__main__':main()
