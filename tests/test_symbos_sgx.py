"""SymbOS uncompressed graphics: NASM, independently constructed pixels, cache."""
from pathlib import Path as P
import tempfile,struct,os,subprocess as S,random
import test_retro_misc as t
from PIL import Image
pal4=[0xffffff,0,0xaaaaaa,0x555555]
pal16=[0xffff80,0,0xff8000,0x800000,0x00ffff,0x000080,0x8080ff,0x0000ff,0xffffff,0x008000,0x00ff00,0xff00ff,0xffff00,0x808080,0xff8080,0xff0000]
def part(kind,w,h,seed):
    stride=(w+3)//4 if kind<2 else ((w+3)//4)*2
    b=bytearray(stride*h); lines=[]
    for y in range(h):
        r=bytearray()
        for x in range(w):
            v=(13*x+7*y+seed)%(16 if kind==2 else 4)
            r+=struct.pack('<I',0xff000000|(pal16 if kind==2 else pal4)[v])
            if kind==2:b[y*stride+x//2]|=v<<(4 if x%2==0 else 0)
            else:b[y*stride+x//4]|=((v&1)<<4|(v>>1))<<(3-x%4)
        lines.append(bytes(r))
    head=bytes([stride,w,h]) if not kind else struct.pack('<BBHHH',64,5 if kind==2 else 0,stride,w,h)
    return head+bytes(b),lines
if __name__=='__main__':
 with tempfile.TemporaryDirectory() as work:
     t.TMP=work;t.build();paths=[];oracle=os.environ.get('RECOIL2PNG')
     def trial(name,data,w,h,pix,external=True):
         t.expect_ok(name,'s',data,w,h,pix)
         p=P(work)/(name+'.sgx');p.write_bytes(data);paths.append(str(p))
         if oracle and external:
             target=p.with_suffix('.png')
             S.run([oracle,'-o',str(target),str(p)],check=True)
             pic=Image.open(target).convert('RGBA')
             assert pic.size==(w,h) and pic.tobytes('raw','BGRA')==pix,name
     for k,w,h in [(0,4,1),(0,17,7),(1,29,5),(2,24,11)]:
         d,r=part(k,w,h,0);trial('case%d_%d'%(k,w),d,w,h,b''.join(r),k!=1)
     a,ra=part(0,8,7,0);b,rb=part(0,9,7,1);c,rc=part(2,17,5,3)
     d=a+b+b'\xff\0\0'+c+b'\0\0\0';p=b''.join(x+y for x,y in zip(ra,rb))+b''.join(rc)
     trial('blocks',d,17,12,p,False)
     hdr=bytearray(128);hdr[18]=2;hdr[64:67]=len(d).to_bytes(3,'little');hdr[67:69]=sum(hdr[:67]).to_bytes(2,'little')
     trial('amsdos',bytes(hdr)+d,17,12,p,False)
     for bad in [b'',b'\xff\0\0',b'\0\0\0',a[:4],d+b'\0',b'\x41\0\0',b'\x40\x05\x01\0\x01\0\x01\0\xff',a+b'\xff\0\0'+c,bytes(hdr)+d[:-1]]:
         assert t.guard('s',bad)[0]==0
         assert t.run_asm('s',bad)[0][0]==0
     rng=random.Random(75)
     for _ in range(100):
         m=bytearray(d);m[rng.randrange(len(m))]^=rng.randrange(1,256);assert t.guard('s',m)[0]==0
     assert not t.FAILS,t.FAILS
     # Invoke production DecodeThumb/CacheLoad/CacheStore on synthetic corpus.
     import subprocess as S
     root=P(__file__).resolve().parents[1]; d=P(work); objs=d/'app.o'
     S.run([t.NASM,'-f','elf64','-I',str(root)+'/',str(root/'tests/profile/probe.asm'),'-o',str(objs)],cwd=root,check=True)
     cobj=d/'check.o';S.run(['cc','-O2','-pthread','-c',str(root/'tests/profile/probe.c'),'-o',str(cobj)],check=True)
     def sym(*args):return {s.split()[-1] for s in S.check_output(['nm',*args],text=True).splitlines() if s.strip()}
     stubs=d/'stubs.c';stubs.write_text('#include <stdlib.h>\n#include <stdint.h>\n'+'\n'.join('__attribute__((ms_abi)) uintptr_t '+n+'(void){abort();}' for n in sorted(sym('-u',str(objs))-sym('--defined-only',str(cobj)))))
     app=d/'app';S.run(['cc','-O2','-pthread','-no-pie',str(cobj),str(stubs),str(objs),'-o',str(app)],check=True)
     cache=d/'cache';cache.mkdir()
     S.run([str(app),str(cache),*paths],cwd=d,env=dict(os.environ,NAV_PROFILE='0'),check=True,timeout=120)
