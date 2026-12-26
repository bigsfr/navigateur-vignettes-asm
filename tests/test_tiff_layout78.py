"""Generate genuine libtiff fixtures, then evaluate pure NASM tiled/separate decode.
No third-party runtime dependency. ctypes libtiff/Pillow used only as oracle.
"""
import ctypes as C,struct,os,subprocess as S,tempfile,random,math
from pathlib import Path as P
from PIL import Image
ROOT=P(__file__).resolve().parents[1]
NASM=os.environ.get('NASM','nasm')
T=C.CDLL('libtiff.so.6')
T.TIFFOpen.argtypes=[C.c_char_p,C.c_char_p];T.TIFFOpen.restype=C.c_void_p
T.TIFFClose.argtypes=[C.c_void_p]
T.TIFFSetField.argtypes=[C.c_void_p,C.c_uint32];T.TIFFSetField.restype=C.c_int
T.TIFFWriteEncodedTile.argtypes=[C.c_void_p,C.c_uint32,C.c_void_p,C.c_ssize_t];T.TIFFWriteEncodedTile.restype=C.c_ssize_t
T.TIFFWriteEncodedStrip.argtypes=T.TIFFWriteEncodedTile.argtypes;T.TIFFWriteEncodedStrip.restype=C.c_ssize_t
T.TIFFReadEncodedTile.argtypes=T.TIFFWriteEncodedTile.argtypes;T.TIFFReadEncodedTile.restype=C.c_ssize_t
T.TIFFReadEncodedStrip.argtypes=T.TIFFWriteEncodedTile.argtypes;T.TIFFReadEncodedStrip.restype=C.c_ssize_t
def fixture(path,w,h,spp,bps,comp,planar,tile,end,pred,white=False):
    mode=b'wl' if end=='<' else b'wb'
    f=T.TIFFOpen(os.fsencode(path),mode);assert f
    def tag(k,x):assert T.TIFFSetField(f,k,C.c_uint32(x)),(k,x)
    tag(256,w);tag(257,h);tag(258,bps);tag(259,comp);tag(262,0 if white else (1 if spp<=2 else 2));tag(277,spp);tag(284,planar);tag(274,1);tag(339,1)
    if spp in (2,4):v=C.c_uint16(2);assert T.TIFFSetField(f,338,C.c_int(1),C.byref(v))
    if pred==2:tag(317,2)
    if tile:tw,th=16,16;tag(322,tw);tag(323,th)
    else:tw,th=w,5;tag(278,th)
    nx=(w+tw-1)//tw;ny=(h+th-1)//th
    mask=(1<<bps)-1
    def source(x,y,s):return (x*1729+y*1297+s*4051+(x^y)*173)&mask
    def pack(v):return bytes(v) if bps==8 else struct.pack('='+str(len(v))+'H',*v)
    ref=bytearray()
    for y in range(h):
        for x in range(w):
            p=[source(x,y,s)>>(bps-8) for s in range(spp)]
            if spp<=2:
                z=255-p[0] if white else p[0];ref+=bytes([z,z,z,p[1] if spp==2 else 255])
            else:ref+=bytes([p[2],p[1],p[0],p[3] if spp==4 else 255])
    segments=[]
    for plane in range(spp if planar==2 else 1):
      for ty in range(ny):
       for tx in range(nx):
        rows=th if tile else min(th,h-ty*th);vals=[]
        for yy in range(rows):
         for xx in range(tw):
          x,y=tx*tw+xx,ty*th+yy
          vals.extend(source(x,y,s) if x<w and y<h else 0 for s in ([plane] if planar==2 else range(spp)))
        data=pack(vals);buf=C.create_string_buffer(data)
        index=plane*nx*ny+ty*nx+tx
        writer=T.TIFFWriteEncodedTile if tile else T.TIFFWriteEncodedStrip
        assert writer(f,index,buf,len(data))==len(data),(comp,index)
        segments.append(data)
    T.TIFFClose(f)
    f=T.TIFFOpen(os.fsencode(path),b'r');assert f
    reader=T.TIFFReadEncodedTile if tile else T.TIFFReadEncodedStrip
    for i,expected in enumerate(segments):
        b=C.create_string_buffer(len(expected))
        assert reader(f,i,b,len(expected))==len(expected)
        assert b.raw==expected,(comp,planar,tile,end,i)
    T.TIFFClose(f)
    return path.read_bytes(),bytes(ref)
def tags(a):
    end='<' if a[:2]==b'II' else '>'
    off=struct.unpack_from(end+'I',a,4)[0]
    n=struct.unpack_from(end+'H',a,off)[0]
    return end,{struct.unpack_from(end+'H',a,off+2+12*i)[0]:off+2+12*i for i in range(n)}
with tempfile.TemporaryDirectory() as work:
    d=P(work);obj=d/'raster.o';lib=d/'raster.so'
    S.run([NASM,'-f','elf64','-I',str(ROOT)+'/',str(ROOT/'tests/harness_anieps.asm'),'-o',str(obj)],cwd=ROOT,check=True)
    S.run(['gcc','-fPIC','-shared','-O2',str(ROOT/'tests/tiff_layout78/guard.c'),str(obj),'-o',str(lib)],check=True)
    fn=C.CDLL(str(lib)).decode;fn.argtypes=[C.c_void_p,C.c_uint64,C.c_void_p,C.c_uint64,C.c_uint64,C.c_int64,C.c_void_p]
    def decode(a,cap=1048576,wc=1048576,budget=300000000):
        out=C.create_string_buffer(cap);hdr=(C.c_uint32*5)()
        rc=fn(a,len(a),out,cap,wc,budget,hdr)
        return rc,tuple(hdr),out.raw[:hdr[0]*hdr[1]*4] if rc==1 else b''
    paths=[];rng=random.Random(78);mut=bad=0;caps=works=0;oracle=0
    cases=[]
    # all compression tags, tiled contig/separate + planar strips, both endian,
    # 8-bit RGB(A) and 16-bit unsigned data; predictor2 on valid compressors.
    for comp in [1,5,8,32946,32773]:
      for tile,planar,spp,bps,end in [(True,1,3,8,'<'),(True,2,4,8,'>'),(False,2,3,8,'<'),(True,1,1,16,'>'),(True,2,3,16,'<'),(False,2,2,16,'>')]:
       cases.append((19,21,spp,bps,comp,planar,tile,end,2 if comp in (5,8,32946) else 1,False))
    cases +=[(1,1,1,8,1,1,True,'<',1,True),(17,5,2,8,1,2,False,'>',1,True),(32,16,4,8,8,1,True,'>',2,False)]
    for i,args in enumerate(cases):
        w,h,spp,bps,comp,planar,tile,end,pred,white=args
        f=d/f'sample_{i}{"_alpha" if spp in (2,4) else "_opaque"}.tif';a,r=fixture(f,*args);paths.append(str(f))
        rc,hdr,pix=decode(a)
        assert rc==1 and hdr[:2]==(w,h) and pix==r,(i,args,rc,hdr,pix[:24],r[:24])
        # Pillow/libtiff is exact for 8-bit images except potentially gray-alpha
        # white inversion conventions; raw source independent reference above.
        if bps==8 and not (white and spp==2):
            im=Image.open(f).convert('RGBA')
            assert im.size==(w,h) and im.tobytes('raw','BGRA')==r,(i,args,im.tobytes('raw','BGRA')[:24],r[:24])
            oracle+=1
        assert decode(a,4*w*h-1)[0]==2;caps+=1
        assert decode(a,budget=1)[0]==0
        if hdr[4]:
            assert decode(a,wc=hdr[4]-1)[0]==3
            works+=1
        for cut in {0,1,7,len(a)//2}:
            assert decode(a[:cut])[0]==0;bad+=1
        e,dd=tags(a)
        # invalidate the count (offset array) and first offset.
        for tag in [324 if tile else 273,325 if tile else 279]:
            m=bytearray(a);struct.pack_into(e+'I',m,dd[tag]+4,0)
            assert decode(bytes(m))[0]==0;bad+=1
            m=bytearray(a);struct.pack_into(e+'H',m,dd[tag]+2,1)
            assert decode(bytes(m))[0]==0;bad+=1
        if comp in (8,32946):
            def val(tag):
                off=dd[tag];kind,n=struct.unpack_from(e+'HI',a,off+2)
                width=2 if kind==3 else 4
                pos=off+8 if width*n<=4 else struct.unpack_from(e+'I',a,off+8)[0]
                return int.from_bytes(a[pos:pos+width],'little' if e=='<' else 'big')
            off,n=val(324 if tile else 273),val(325 if tile else 279)
            m=bytearray(a);m[off+n-1]^=1
            assert decode(bytes(m))[0]==0;bad+=1
        for _ in range(10):
            m=bytearray(a);m[rng.randrange(len(m))]^=rng.randrange(1,256)
            rc,_,_=decode(bytes(m));assert rc in (0,1,2,3,4),rc;mut+=1
    print(len(paths),'libtiff-written exact independent pixels;',oracle,'Pillow/libtiff BGRA exact; mutations',mut,'refusals',bad,'outcap',caps,'workcap',works)
    # Production cold/warm.
    appobj=d/'app.o';cobj=d/'check.o'
    S.run([NASM,'-f','elf64','-I',str(ROOT)+'/',str(ROOT/'tests/profile/probe.asm'),'-o',str(appobj)],cwd=ROOT,check=True)
    # Add a test-only assertion for semantic-alpha cache round-trip.
    probe=(ROOT/'tests/profile/probe.c').read_text()
    probe=probe.replace('size_t n=b->w*b->h*4;unsigned idx=j-2;', 'size_t n=b->w*b->h*4;unsigned idx=j-2; assert(g32(e,300)==(strstr(argv[j],"_alpha.tif")!=0));')
    source=d/'probe.c';source.write_text(probe)
    S.run(['cc','-O2','-pthread','-c',str(source),'-o',str(cobj)],check=True)
    def sym(*args):return {s.split()[-1] for s in S.check_output(['nm',*args],text=True).splitlines() if s.strip()}
    stubs=d/'stubs.c';stubs.write_text('#include <stdlib.h>\n#include <stdint.h>\n'+'\n'.join('__attribute__((ms_abi)) uintptr_t '+n+'(void){abort();}' for n in sorted(sym('-u',str(appobj))-sym('--defined-only',str(cobj)))))
    app=d/'app';S.run(['cc','-O2','-pthread','-no-pie',str(cobj),str(stubs),str(appobj),'-o',str(app)],check=True)
    cache=d/'cache';cache.mkdir()
    S.run([str(app),str(cache),*paths],cwd=d,env=dict(os.environ,NAV_PROFILE='0'),check=True,timeout=120)
