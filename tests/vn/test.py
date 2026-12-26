"""Synthetic original-pixel fixtures, guard pages, no game assets."""
import ctypes as C,mmap,os,pathlib as P,random,struct,subprocess as S,tempfile,zlib
ROOT=P.Path(__file__).resolve().parents[2]
def qnt(w,h,version,alpha,level=6):
    # Independently generate source pixels, then encode inverse predictor.
    px=bytes((x*43+y*19+c*67+11)%256 if alpha or c<3 else 255
             for y in range(h) for x in range(w) for c in range(4))
    delta=bytearray(px)
    for y in range(h):
        for x in range(w):
            for c in range(4 if alpha else 3):
                i=(y*w+x)*4+c
                if x and y: pred=(px[i-4]+px[i-4*w])//2
                elif x: pred=px[i-4]
                elif y: pred=px[i-4*w]
                else: continue
                delta[i]=(pred-px[i])%256
    padded=(w+1)&~1
    rgb=bytes(delta[(y*w+x)*4+c] if x<w and y<h else 0
              for c in range(3) for y0 in range(0,h,2)
              for x in range(padded) for y in (y0,y0+1))
    a=bytes(delta[(y*w+x)*4+3] if x<w else 0 for y in range(h) for x in range(padded))
    rgb=zlib.compress(rgb,level); a=zlib.compress(a,level) if alpha else b''
    b=bytearray(48);b[:4]=b'QNT\0';struct.pack_into('<I',b,4,version)
    if version:struct.pack_into('<I',b,8,48)
    off=4 if version else 0
    struct.pack_into('<III',b,16+off,w,h,24)
    struct.pack_into('<II',b,32+off,len(rgb),len(a))
    return bytes(b)+rgb+a,px
def pms(w,h,version,bpp,plane,raw,alpha=None,palette_before=False):
    # Palette RGB; color values independent of decoder.
    palette=bytes((i*3+c*53)%256 for i in range(256) for c in range(3))
    if bpp==8:
        second=palette
        px=b''.join(bytes([palette[v*3+2],palette[v*3+1],palette[v*3],255]) for v in raw)
    else:
        second=alpha[0] if alpha else b''
        al=alpha[1] if alpha else bytes([255])*len(raw)
        px=bytearray()
        for v,a in zip(raw,al):
            r,g,b=v>>11,(v>>5)&63,v&31
            px+=bytes([(b<<3)|(b>>2),(g<<2)|(g>>4),(r<<3)|(r>>2),a])
    b=bytearray(48);b[:2]=b'PM';struct.pack_into('<H',b,2,version);b[6]=bpp
    struct.pack_into('<II',b,24,w,h)
    if palette_before:
        struct.pack_into('<II',b,32,48+len(second),48)
        return bytes(b)+second+plane,bytes(px)
    struct.pack_into('<II',b,32,48,48+len(plane) if second else 0)
    return bytes(b)+plane+second,bytes(px)
def fixtures():
    for w,h in [(1,1),(3,5),(4,6),(17,18),(33,33),(320,200)]:
        for v in range(3):
            for a in [False,True]:
                for l in [0,1,6]:
                    yield f'qnt-{w}-{h}-{v}-{a}-{l}.qnt',*qnt(w,h,v,a,l)
    # palette controls all families, two previous rows, escaped literals
    plane=bytes([0xfc,0,1,2,0xf8,255,1,0xff,5,0xfe,5])
    raw=[1,2]*3+[255,1]
    # row2/row3 copy eight pixels from previous rows
    for v in [1,2]:
        for before in [False,True]:
            yield f'pms8-{v}-{before}.pms',*pms(8,3,v,8,plane,raw*3,palette_before=before)
    # 16bpp: FC two words alternate 4; FD repeat3; F8 escaped; F9 packed
    # row width 8; second row diagonal upper-right/left, with repeats
    rgb=bytes([0xfc,0])+struct.pack('<HH',0x0000,0xf800)+bytes([0xfd,0])+struct.pack('<H',0x07e0)+bytes([0xf8])+struct.pack('<H',0x001f)
    row=[0,0xf800,0,0xf800,0x07e0,0x07e0,0x07e0,0x001f]
    rgb+=bytes([0xfa,0xfb,0xff,4])
    row2=[row[1],row[0]]+row[2:]
    rgb+=bytes([0xfe,6])
    values=row+row2+row
    alpha=(bytes([0xfd,4,128,0xff,5,0xfe,5]),bytes([128])*24)
    for v in [1,2]:
        for a in [None,alpha]:
            yield f'pms16-{v}-{bool(a)}.pms',*pms(8,3,v,16,rgb,values,a)
            if a:yield f'pms16-{v}-alpha-before.pms',*pms(8,3,v,16,rgb,values,a,True)
    base=0xe7;tail=[0x00,0x3f,0xff,0x80]
    hi=((base&0xe0)<<8)|((base&0x18)<<6)|((base&7)<<2)
    vals=[hi|((p&0xc0)<<5)|((p&0x3c)<<3)|(p&3) for p in tail]
    yield 'packed.pms',*pms(4,1,1,16,bytes([0xf9,3,base,*tail]),vals)
class Info(C.Structure):
    _fields_=[('w',C.c_uint32),('h',C.c_uint32),('ow',C.c_uint32),('oh',C.c_uint32),('out',C.c_void_p),('work',C.c_void_p),('wc',C.c_uint64),('scale',C.c_uint32),('fmt',C.c_uint32),('oc',C.c_uint64),('need',C.c_uint64),('detail',C.c_uint64),('budget',C.c_int64),('deadline',C.c_uint64),('diag',C.c_uint64*4)]
class Guard:
    def __init__(self,n):
        pg=mmap.PAGESIZE;cap=max(pg,((n+pg-1)//pg)*pg)
        self.mm=mmap.mmap(-1,cap+pg)
        self.addr=C.addressof(C.c_char.from_buffer(self.mm))+cap-n
        self.end=self.addr+n
        assert C.CDLL(None).mprotect(C.c_void_p(self.end),C.c_size_t(pg),0)==0
    def close(self):
        self.mm.close()
def main():
    with tempfile.TemporaryDirectory() as d:
        o=P.Path(d)/'probe.o';so=P.Path(d)/'probe.so'
        S.run([os.environ.get('NASM','nasm'),'-f','elf64','-I',str(ROOT)+'/',str(ROOT/'tests/vn/probe.asm'),'-o',str(o)],check=True)
        S.run(['cc','-shared','-fPIC','-O2',str(ROOT/'tests/vn/probe.c'),str(o),'-o',str(so)],check=True)
        lib=C.CDLL(str(so));f=lib.decode;f.argtypes=[C.c_void_p,C.c_size_t,C.POINTER(Info)];f.restype=C.c_int
        def decode(data,oc=512*1024,wc=1024*1024,budget=0):
            ins=Guard(len(data));out=Guard(oc);work=Guard(wc)
            C.memmove(ins.addr,data,len(data))
            i=Info(out=out.addr,work=work.addr,wc=wc,oc=oc,budget=budget)
            r=f(ins.addr,len(data),C.byref(i));assert r in range(5),(r,i.detail)
            p=C.string_at(out.addr,i.ow*i.oh*4) if r==1 else None
            ins.close();out.close();work.close()
            return r,i,p
        cases=list(fixtures())
        for name,data,px in cases:
            r,i,p=decode(data)
            assert r==1 and p==px,(name,r,i.detail, next(((k,a,b) for k,(a,b) in enumerate(zip(p or b'',px)) if a!=b),None))
            assert decode(data,oc=0)[0]==2
            assert decode(data,wc=0)[0]==3
            assert decode(data,budget=1)[0]==0
        print(len(cases),'exact fixtures; out/work caps and budget refusals')
        rng=random.Random(6901);seeds=[cases[20],cases[40],cases[-1],cases[-3],cases[-8]]
        n=0
        for name,data,px in seeds:
            for k in range(min(len(data),160)):
                assert decode(data[:k])[0]!=1
                n+=1
            for k in range(100):
                b=bytearray(data);pos=rng.randrange(len(b));b[pos]^=rng.randrange(1,256)
                decode(bytes(b));n+=1
        print(n,'guard-page truncations and mutations; no crashes')
        # strict QNT no trailing bytes or bad Adler (RGB/alpha)
        data,px=qnt(9,11,2,True)
        for i in [-1,48+struct.unpack_from('<I',data,36)[0]-1]:
            b=bytearray(data);b[i]^=1;assert decode(bytes(b))[0]==0
        assert decode(data+b'\0')[0]==0
        print('QNT Adler and exact length rejection OK')
        # Regression of shared helper: legacy still accepts trailer,
        # strict consumes precisely the compressed data before Adler.
        for n in [1,300,16384]:
            raw=bytes((k*7+k//11)%256 for k in range(n))
            for lev in [0,1,6]:
                blob=zlib.compress(raw,lev)
                for name,payload in [('inflate_legacy',blob),('inflate_strict',blob[:-4])]:
                    fun=getattr(lib,name)
                    fun.argtypes=[C.c_void_p,C.c_size_t,C.c_void_p,C.c_size_t,C.c_void_p,C.POINTER(Info)]
                    fun.restype=C.c_int
                    out=C.create_string_buffer(n);tables=C.create_string_buffer(8192);i=Info(budget=300000000)
                    assert fun(payload,len(payload),out,n,tables,C.byref(i))==1 and out.raw==raw
                i=Info(budget=300000000)
                assert lib.inflate_strict(blob,len(blob),out,n,tables,C.byref(i))==0
        print('18 shared inflate compatibility cases exact; 9 strict trailer refusals')
if __name__=='__main__':main()
