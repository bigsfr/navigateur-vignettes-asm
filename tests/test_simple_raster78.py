"""Pure raster smoke + exact independent oracle, guard pages, production cache."""
from pathlib import Path as P
import ctypes as C,struct,os,subprocess as S,tempfile,random
ROOT=P(__file__).resolve().parents[1]
NASM=os.environ.get('NASM','nasm')
MAGICK=os.environ.get('MAGICK','magick')
with tempfile.TemporaryDirectory() as work:
    d=P(work);obj=d/'raster.o';lib=d/'raster.so'
    S.run([NASM,'-f','elf64','-I',str(ROOT)+'/',str(ROOT/'tests/simple_raster78/harness.asm'),'-o',str(obj)],cwd=ROOT,check=True)
    S.run(['gcc','-fPIC','-shared','-O2',str(ROOT/'tests/simple_raster78/guard.c'),str(obj),'-o',str(lib)],check=True)
    fn=C.CDLL(str(lib)).decode;fn.argtypes=[C.c_int,C.c_void_p,C.c_uint64,C.c_void_p,C.c_uint64,C.c_int64,C.c_void_p]
    def decode(k,a,cap=1048576,budget=300000000):
        out=C.create_string_buffer(cap);hdr=(C.c_uint32*4)()
        rc=fn(k,a,len(a),out,cap,budget,hdr)
        return rc,tuple(hdr),out.raw[:hdr[0]*hdr[1]*4] if rc==1 else b''
    paths=[];rng=random.Random(78);count=0
    for k,ext in enumerate(['ff','aai','avs','mtv']):
        for w,h in [(1,1),(3,7),(9,2),(31,17),(160,9)]:
            p=[tuple(rng.randrange(65536) for _ in range(4)) for i in range(w*h)] if k==0 else [tuple(rng.randrange(256) for _ in range(4)) for i in range(w*h)]
            if k==0:
                a=b'farbfeld'+struct.pack('>II',w,h)+b''.join(struct.pack('>4H',*v) for v in p);r=b''.join(bytes([b//257,g//257,rr//257,a//257]) for rr,g,b,a in p)
            elif k==1:
                p[0]=(10,30,50,254)
                a=struct.pack('<II',w,h)+b''.join(bytes([b,g,rr,a]) for rr,g,b,a in p);r=b''.join(bytes([b,g,rr,255 if a>=254 else a]) for rr,g,b,a in p)
            elif k==2:
                a=struct.pack('>II',w,h)+b''.join(bytes([a,rr,g,b]) for rr,g,b,a in p);r=b''.join(bytes([b,g,rr,a]) for rr,g,b,a in p)
            else:
                a=f'{w} {h}\n'.encode()+b''.join(bytes([rr,g,b]) for rr,g,b,a in p);r=b''.join(bytes([b,g,rr,255]) for rr,g,b,a in p)
            # ImageMagick arbitrary Q16 values and integer 8-bit conversion
            expected=S.check_output([MAGICK,ext.upper()+':-','-depth','8','BGRA:-'],input=a)
            if k==1:
                # Local ImageMagick reader loses non-opaque alpha (known here
                # by exact test); assert RGB only. AAI alpha validated against
                # independent source layout, including 254 opaque convention.
                assert bytes(v for i,v in enumerate(expected) if i%4!=3)==bytes(v for i,v in enumerate(r) if i%4!=3)
            else:
                assert expected==r,(k,w,h,[(i,v,expected[i])for i,v in enumerate(r)if expected[i]!=v][:6])
            rc,hdr,pix=decode(k,a)
            assert rc==1 and hdr[:2]==(w,h) and pix==r,(k,w,h,rc,hdr)
            f=d/f'sample{k}_{w}.{ext}';f.write_bytes(a);paths.append(str(f));count+=1
            assert decode(k,a,4*w*h-1)[0]==2
            assert decode(k,a,budget=1)[0]==0
            for cut in {0,1,len(a)-1,len(a)//2}:
                assert decode(k,a[:cut])[0]==0
            assert decode(k,a+b'\0')[0]==0
            for _ in range(12):
                m=bytearray(a);m[rng.randrange(len(m))]^=rng.randrange(1,256)
                rc,_,_=decode(k,bytes(m))
                assert rc in (0,1,2),rc
    print(count,'native exact + ImageMagick exact RGB for AAI / BGRA others, guards: 240 mutations, 20 capacity, 20 budget, 100 truncation/trailing refusals')
    # Production DecodeThumb/CacheLoad/CacheStore on actual synthetic files.
    appobj=d/'app.o';cobj=d/'check.o'
    S.run([NASM,'-f','elf64','-I',str(ROOT)+'/',str(ROOT/'tests/profile/probe.asm'),'-o',str(appobj)],cwd=ROOT,check=True)
    S.run(['cc','-O2','-pthread','-c',str(ROOT/'tests/profile/probe.c'),'-o',str(cobj)],check=True)
    def sym(*args):return {s.split()[-1] for s in S.check_output(['nm',*args],text=True).splitlines() if s.strip()}
    stubs=d/'stubs.c';stubs.write_text('#include <stdlib.h>\n#include <stdint.h>\n'+'\n'.join('__attribute__((ms_abi)) uintptr_t '+n+'(void){abort();}' for n in sorted(sym('-u',str(appobj))-sym('--defined-only',str(cobj)))))
    app=d/'app';S.run(['cc','-O2','-pthread','-no-pie',str(cobj),str(stubs),str(appobj),'-o',str(app)],check=True)
    cache=d/'cache';cache.mkdir()
    S.run([str(app),str(cache),*paths],cwd=d,env=dict(os.environ,NAV_PROFILE='0'),check=True,timeout=120)
