import pathlib,sys,ctypes as C,struct,statistics,subprocess,tempfile,time,numpy as np
import argparse
ap=argparse.ArgumentParser();ap.add_argument('--fixtures',type=pathlib.Path,required=True);ap.add_argument('--nasm',type=pathlib.Path,required=True);ap.add_argument('--link',type=pathlib.Path,required=True);ap.add_argument('--sample',type=pathlib.Path);a=ap.parse_args()
ROOT=pathlib.Path(__file__).resolve().parents[3]
d=ROOT
sys.path.insert(0,str(ROOT/'tests'/'jxl'/'native_vardct'))
import test_windows as tw
import test_v56 as h
nasm=a.nasm;link=a.link
def wrapper(fn,data,w,oc=4<<20,wc=32<<20,repeat=1):
 src=tw.Guard(len(data));C.memmove(src.ptr,data,len(data));src.readonly();out=tw.Guard(oc);work=tw.Guard(wc,False);info=C.create_string_buffer(128);times=[];last=None
 for i in range(repeat):
  C.memset(info,0,128);C.memset(out.ptr,0xa5,oc)
  for off,val in ((16,out.ptr),(24,work.ptr if wc else 0),(32,wc),(48,oc)):struct.pack_into('<Q',info,off,val)
  start=time.perf_counter_ns();ret=fn(src.ptr,len(data),w,C.byref(info));times.append((time.perf_counter_ns()-start)/1e6)
  sw,sh,ow,oh=struct.unpack_from('<4I',info);need=struct.unpack_from('<Q',info,56)[0];detail=struct.unpack_from('<I',info,64)[0];diag=struct.unpack_from('<I',info,96)[0]
  size=ow*oh*4 if ret==1 else 0;assert size<=oc;pixels=C.string_at(out.ptr,size)
  assert C.string_at(out.ptr+size,oc-size)==b'\xa5'*(oc-size)
  r=(ret,sw,sh,ow,oh,need,detail,diag,pixels)
  if last is not None:assert last==r
  last=r
 return last,times
with tempfile.TemporaryDirectory(dir=d) as td:
 t=pathlib.Path(td);asm=h.HARNESS_ASM.replace('section .note.GNU-stack noalloc noexec nowrite progbits','').replace('%include "jxl.inc"','%include "jxl_vardct_native.inc"\n%include "jxl.inc"')
 old,oh=tw.dll(nasm,link,t,'full',asm,'DecodeJxlNative');new,nh=tw.dll(nasm,link,t,'fast',asm.replace('%include "jxl_vardct_native.inc"','%define JXL_DC_PREVIEW_EXPERIMENT 1\n%include "jxl_vardct_native.inc"'),'DecodeJxlNative')
 for fn,sw,sh,target in [('synthetic-4k-e7-d4.jxl',3840,2160,256),('synthetic-detail-4k-d4.jxl',3840,2160,256),('synthetic-text-1080-nopatches-d4.jxl',1920,1080,160)]:
  p=a.fixtures/fn;z=p.read_bytes()
  for w in (64,80,160,256):
   hh=w*sh//sw;r,times=wrapper(new,z,w,repeat=11 if w==target else 1)
   if w*8>sw:assert r[0]==4 and r[6]==71+(79<<8);print(fn,w,'explicit grid refusal',flush=True);continue
   assert r[:5]==(1,sw,sh,w,hh) and r[7]==0x4a584c44
   assert wrapper(new,z,w,wc=16<<20)[0][0]==3
   assert wrapper(new,z,w,oc=1)[0][0]==2
   ref=tw.run(['ffmpeg','-v','error','-i',str(p),'-vf',f'scale={w}:{hh}:flags=area','-f','rawvideo','-pix_fmt','bgra','-'])
   delta=np.abs(np.frombuffer(r[-1],np.uint8).reshape(-1,4).astype(float)[:,:3]-np.frombuffer(ref,np.uint8).reshape(-1,4).astype(float)[:,:3])
   print(fn,f'{w}x{hh}',f'MAE {delta.mean():.3f} PSNR {10*np.log10(255**2/(delta**2).mean()):.2f}',f'Haswell wrapper median {statistics.median(times[1:] or times):.2f}ms',flush=True)
 if a.sample:
  z=a.sample.read_bytes();r,_=wrapper(old,z,256,256000,49<<20);q,_=wrapper(new,z,256,256000,49<<20);assert r==q and q[0]==1; print('sample full path exactly baseline',flush=True)
 for w,hh in [(1,1),(8,8),(17,13),(64,48),(320,200)]:
  for fmt in ['gray','rgb24']:
   c=1 if fmt=='gray' else 3;p=t/'mod.jxl';tw.run(['ffmpeg','-v','error','-y','-f','rawvideo','-pix_fmt',fmt,'-s',f'{w}x{hh}','-i','-','-frames:v','1','-c:v','libjxl','-distance','0','-modular','1',str(p)],input=np.arange(w*hh*c,dtype=np.uint8).tobytes());z=p.read_bytes();assert wrapper(old,z,256,w*hh*4,64<<20)[0]==wrapper(new,z,256,w*hh*4,64<<20)[0]
 print('10/10 Modular8 unchanged',flush=True)
 # DLLs are intentionally kept until process exit; TempDirectory cleanup on Windows requires freeing.
 import _ctypes
 del old,new;_ctypes.FreeLibrary(oh);_ctypes.FreeLibrary(nh)
