"""OTB/DCX independent raster samples, ImageMagick and bounded real app cache."""
from pathlib import Path as P
import ctypes as C,os,struct,subprocess as S,random,tempfile
ROOT=P(__file__).resolve().parents[1]
NASM=os.environ.get('NASM','nasm');MAGICK=os.environ.get('MAGICK','magick')
def otb(w,h,long=False):
    a=bytearray((w+7)//8*h);r=bytearray()
    for y in range(h):
        for x in range(w):
            k=(x*3+y*7+(x^y)//4)%2
            a[y*((w+7)//8)+x//8]|=k<<(7-x%8)
            c=0 if k else 255;r+=bytes([c,c,c,255])
    head=b'\x10'+struct.pack('>HHB',w,h,1) if long else bytes([0,w,h,1])
    return head+bytes(a),bytes(r)
def pcx(w,h,seed):
    stride=(w+1)&~1;hdr=bytearray(128);hdr[:4]=bytes([10,5,1,8])
    struct.pack_into('<HH',hdr,8,w-1,h-1);hdr[65]=3;struct.pack_into('<HH',hdr,66,stride,1)
    data=bytearray();r=bytearray()
    for y in range(h):
        pixels=[((x*13+y*17+seed)%256,(x*7+y*11+seed)%256,(x*19+y*23+seed)%256) for x in range(w)]
        for rr,g,b in pixels:r+=bytes([b,g,rr,255])
        for c in range(3):
            for v in [p[c] for p in pixels]+[0]*(stride-w):
                if v>=192:data.append(193)
                data.append(v)
    return bytes(hdr)+bytes(data),bytes(r)
def dcx(w,h,pages):
    a,r=pcx(w,h,13);head=bytearray(4100);struct.pack_into('<II',head,0,0x3ade68b1,4100)
    if pages>1:
        for i in range(1,pages):
            struct.pack_into('<I',head,4+4*i,4100+len(a))
            a+=pcx(3+i,2+i,23+i)[0]
    return bytes(head)+a,r
if __name__=='__main__':
 with tempfile.TemporaryDirectory() as work:
     d=P(work);obj=d/'raster.o';lib=d/'raster.so'
     S.run([NASM,'-f','elf64','-I',str(ROOT)+'/',str(ROOT/'tests/otbdcx78/harness.asm'),'-o',str(obj)],cwd=ROOT,check=True)
     S.run(['gcc','-fPIC','-shared','-O2',str(ROOT/'tests/otbdcx78/guard.c'),str(obj),'-o',str(lib)],check=True)
     fn=C.CDLL(str(lib)).decode;fn.argtypes=[C.c_int,C.c_void_p,C.c_uint64,C.c_void_p,C.c_uint64,C.c_int64,C.c_void_p]
     def decode(k,a,cap=1048576,budget=300000000):
         out=C.create_string_buffer(cap);hdr=(C.c_uint32*4)()
         rc=fn(k,a,len(a),out,cap,budget,hdr)
         return rc,tuple(hdr),out.raw[:hdr[0]*hdr[1]*4] if rc==1 else b''
     paths=[];rng=random.Random(78);mut=0;bad=0;caps=0
     for k,ext in enumerate(['otb','dcx']):
         for i,(w,h,param) in enumerate([(1,1,0),(3,7,0),(9,2,1),(31,17,1),(300,9,1)] if k==0 else [(1,1,1),(3,7,2),(9,2,3),(31,17,2),(160,9,1)]):
             a,r=otb(w,h,bool(param)) if k==0 else dcx(w,h,param)
             f=d/f'sample{k}_{w}.{ext}';f.write_bytes(a);paths.append(str(f))
             expected=S.check_output([MAGICK,str(f)+'[0]','-depth','8','BGRA:-'])
             assert expected==r,(k,w,h,len(expected),len(r),expected[:16],r[:16])
             rc,hdr,pix=decode(k,a)
             assert rc==1 and hdr[:2]==(w,h) and pix==r,(k,w,h,rc,hdr,pix[:16],r[:16])
             assert decode(k,a,4*w*h-1)[0]==2;caps+=1
             if k==0:assert decode(k,a,budget=1)[0]==0
             # DCX allows later pages to be truncated only if first frame and
             # directory remain self-consistent. Malformed tests target header.
             for cut in {0,1,2,len(a)//2}:
                 if cut>=4100 and k:continue
                 assert decode(k,a[:cut])[0]==0
                 bad+=1
             if not k:
                 for inv in [a[:-1],a+b'\0',bytes([0xff])+a[1:]]:
                     assert decode(k,inv)[0]==0;bad+=1
             else:
                 for pos,value in [(0,0),(4,1),(8,4099),(12,4100)]:
                     m=bytearray(a);struct.pack_into('<I',m,pos,value)
                     assert decode(k,bytes(m))[0]==0;bad+=1
             for _ in range(20):
                 m=bytearray(a);m[rng.randrange(len(m))]^=rng.randrange(1,256)
                 rc,_,_=decode(k,bytes(m));assert rc in (0,1,2,3,4),rc;mut+=1
     print(len(paths),'pixel-exact independent + ImageMagick; mutations',mut,'refusals',bad,'capacity',caps)
     # Production cold/warm.
     appobj=d/'app.o';cobj=d/'check.o'
     S.run([NASM,'-f','elf64','-I',str(ROOT)+'/',str(ROOT/'tests/profile/probe.asm'),'-o',str(appobj)],cwd=ROOT,check=True)
     S.run(['cc','-O2','-pthread','-c',str(ROOT/'tests/profile/probe.c'),'-o',str(cobj)],check=True)
     def sym(*args):return {s.split()[-1] for s in S.check_output(['nm',*args],text=True).splitlines() if s.strip()}
     stubs=d/'stubs.c';stubs.write_text('#include <stdlib.h>\n#include <stdint.h>\n'+'\n'.join('__attribute__((ms_abi)) uintptr_t '+n+'(void){abort();}' for n in sorted(sym('-u',str(appobj))-sym('--defined-only',str(cobj)))))
     app=d/'app';S.run(['cc','-O2','-pthread','-no-pie',str(cobj),str(stubs),str(appobj),'-o',str(app)],check=True)
     cache=d/'cache';cache.mkdir()
     S.run([str(app),str(cache),*paths],cwd=d,env=dict(os.environ,NAV_PROFILE='0'),check=True,timeout=120)
