"""Independent synthetic HG-X encoder, expected pixels and strict guard tests."""
import ctypes as C,os,pathlib as P,random,struct,subprocess as S,tempfile,zlib
from test import Guard,Info
ROOT=P.Path(__file__).resolve().parents[2]
def gamma(n):
    b=[int(c) for c in bin(n)[2:]];return [0]*(len(b)-1)+b
def hg_data(w,h,bpp,version,pattern=0,depth=0,tight=False,level=6):
    stride=w*bpp if tight else (w*bpp+3)&~3
    # desired crop and stored rows differ in orientation for new formats
    maximum=(1<<depth)-1 if 0<depth<8 else 255
    pixels=bytes((0 if pattern==1 else (x*29+y*17+c*59+3)%(maximum+1)) if c<3 else (255 if pattern==1 else (x*37+y*41)%256) for y in range(h) for x in range(w) for c in range(bpp))
    rows=[pixels[y*w*bpp:(y+1)*w*bpp] for y in range(h)]
    if version!=0x10:rows.reverse()
    if version==0x10 and bpp==4:
        rows=[bytes(v^255 if i%4==3 else v for i,v in enumerate(row)) for row in rows]
    raw=b''.join(row+b'\0'*(stride-len(row)) for row in rows)
    # transpose inverse differences: first row horizontal, rest vertical.
    delta=bytearray(raw)
    for i in range(len(raw)-1,stride-1,-1):delta[i]=(raw[i]-raw[i-stride])%256
    for i in range(stride-1,bpp-1,-1):delta[i]=(raw[i]-raw[i-bpp])%256
    delta.extend(b'\0'*((-len(delta))%4))
    # Signed zigzag and 2-bit planes across successive bytes.
    zig=[(a*2 if a<128 else (255-a)*2+1) for a in delta]
    planes=bytes(sum(((zig[i+j]>>k)&3)<<(2*j) for j in range(4)) for k in (6,4,2,0) for i in range(0,len(zig),4))
    sparse=bytearray();bits=[]
    copy=planes[0]!=0;bits.append(int(copy));bits.extend(gamma(len(planes)));i=0
    while i<len(planes):
        j=i+1
        while j<len(planes) and (planes[j]!=0)==copy:j+=1
        bits.extend(gamma(j-i))
        if copy:sparse.extend(planes[i:j])
        i=j;copy=not copy
    ctl=bytearray((len(bits)+7)//8)
    for i,v in enumerate(bits):ctl[i//8]|=v<<(i%8)
    d=zlib.compress(bytes(sparse),level);c=zlib.compress(bytes(ctl),level)
    lens=struct.pack('<4I',len(d),len(sparse),len(c),len(ctl))
    out=bytearray()
    for i in range(0,len(pixels),bpp):
        out.extend(v*255//maximum for v in pixels[i:i+3])
        out.append(pixels[i+3] if bpp==4 else 255)
    return lens,d+c,bytes(out),len(sparse)
def hg2(w,h,bpp,version,pattern=0,depth=0,tight=False,level=6):
    lens,body,pix,n=hg_data(w,h,bpp,version,pattern,depth,tight,level)
    size={0x10:48,0x20:80,0x25:88}[version]
    h1=bytearray(size);struct.pack_into('<4sIIIIHH',h1,0,b'HG-2',12,version,w,h,bpp*8,depth)
    h1[32:48]=lens
    if version!=0x10:
        struct.pack_into('<8I',h1,48,size-48,0,w,h,0,0,int(bpp==4 and not pattern),0)
    return bytes(h1)+body,pix,n
def hg3(w,h,bpp,pattern=0,tight=False,level=6,meta=False):
    lens,body,pix,n=hg_data(w,h,bpp,0x300,pattern,0,tight,level)
    head=struct.pack('<4s4I',b'HG-3',12,0x300,0,0)
    std=struct.pack('<8s2I10I',b'stdinfo\0',56,40,w,h,bpp*8,0,0,w,h,int(bpp==4 and not pattern),0,0)
    payload=struct.pack('<2I',0,h)+lens+body
    tag=struct.pack('<8s2I',b'img0000\0',16+len(payload) if meta else 0,len(payload))+payload
    if meta:tag+=struct.pack('<8s3I',b'cptype\0\0',20,4,0)+struct.pack('<8s3I',b'imgmode\0',0,4,0)
    return head+std+tag,pix,n
def multihg(*frames):
    blobs=[]
    for i,(data,_,_) in enumerate(frames):
        part=bytearray(data[12:])
        struct.pack_into('<II',part,0,len(part) if i+1<len(frames) else 0,i)
        blobs.append(part)
    return frames[0][0][:12]+b''.join(blobs),frames[0][1],frames[0][2]
def fixtures():
    for bpp in (3,4):
        for count in (2,3):
            yield f'multi-{bpp}-{count}.hg3',*multihg(*[hg3(3+i,5,bpp,meta=i%2==0) for i in range(count)])
    for w,h in [(1,1),(3,5),(16,7),(33,33),(160,160)]:
        for bpp in (3,4):
            for ver in (0x10,0x20,0x25):
                yield f'{w}-{h}-{bpp}-{ver}.hg2',*hg2(w,h,bpp,ver)
            yield f'{w}-{h}-{bpp}.hg3',*hg3(w,h,bpp,meta=True)
    for ver in (0x10,0x20,0x25):
        yield f'zero-{ver}.hg2',*hg2(7,11,3,ver,pattern=1,level=0)
        yield f'opaque-{ver}.hg2',*hg2(7,11,4,ver,pattern=1)
    yield 'zero.hg3',*hg3(7,11,3,pattern=1)
    yield 'opaque.hg3',*hg3(7,11,4,pattern=1)
    for depth in (1,4,7):
        yield f'depth{depth}.hg2',*hg2(13,17,4,0x10,depth=depth)
    # tight stride length distinguishable from padded width: 7x11 RGB24
    yield 'tight.hg2',*hg2(7,11,3,0x20,tight=True)
    yield 'tight.hg3',*hg3(7,11,3,tight=True,level=1)
def main():
 with tempfile.TemporaryDirectory() as d:
    o=P.Path(d)/'probe.o';so=P.Path(d)/'probe.so'
    S.run([os.environ.get('NASM','nasm'),'-f','elf64','-I',str(ROOT)+'/',str(ROOT/'tests/vn/probe.asm'),'-o',str(o)],check=True)
    S.run(['cc','-shared','-fPIC','-O2',str(ROOT/'tests/vn/probe.c'),str(o),'-o',str(so)],check=True)
    f=C.CDLL(str(so)).decode_hg;f.argtypes=[C.c_void_p,C.c_size_t,C.POINTER(Info)];f.restype=C.c_int
    def decode(data,oc=512*1024,wc=1024*1024,budget=0):
        ins=Guard(len(data));out=Guard(oc);work=Guard(wc)
        C.memmove(ins.addr,data,len(data))
        i=Info(out=out.addr,work=work.addr,wc=wc,oc=oc,budget=budget)
        r=f(ins.addr,len(data),C.byref(i));assert r in range(5),(r,i.detail)
        p=C.string_at(out.addr,i.ow*i.oh*4) if r==1 else None
        ins.close();out.close();work.close()
        return r,i,p
    cases=list(fixtures())
    for name,data,px,_ in cases:
        r,i,p=decode(data)
        assert r==1 and p==px,(name,r,i.detail,next(((k,a,b) for k,(a,b) in enumerate(zip(p or b'',px)) if a!=b),None))
        assert decode(data,oc=0)[0]==2
        assert decode(data,wc=0)[0]==3
        assert decode(data,budget=1)[0]==0
        assert decode(data+b'\0')[0]!=1
    print(len(cases),'exact fixture pairs; zero-data planes',sum(n==0 for _,_,_,n in cases))
    rng=random.Random(7002);n=0
    for name,data,px,_ in cases[:4]+[cases[7],cases[-4],cases[-2],cases[-1]]:
        for k in range(min(len(data),180)):
            assert decode(data[:k])[0]!=1;n+=1
        for k in range(180):
            b=bytearray(data);pos=rng.randrange(len(b));b[pos]^=rng.randrange(1,256)
            decode(bytes(b));n+=1
    print(n,'guard-page truncations/mutations, no crash')
    a=bytearray(hg3(3,3,4)[0]);struct.pack_into('<I',a,12,16);assert decode(bytes(a))[0]!=1
    a=bytearray(hg3(3,3,4)[0]);a[76:84]=b'img_jpg\0';assert decode(bytes(a))[0]==4
    a=bytearray(hg3(3,3,4)[0]);struct.pack_into('<I',a,92,1);assert decode(bytes(a))[0]==4
    a=bytearray(hg3(3,3,4)[0]);struct.pack_into('<I',a,64,0);assert decode(bytes(a))[0]==4
    print('HG3 invalid frame offset, JPEG, partial slices, inconsistent opaque alpha refused')
if __name__=='__main__':main()
