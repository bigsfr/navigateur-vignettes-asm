"""Original LGF/VSP fixtures, pixel oracle and guard pages, no game images."""
import ctypes as C,os,pathlib as P,random,struct,subprocess as S,tempfile
from test import Guard,Info
ROOT=P.Path(__file__).resolve().parents[2]
def lgf(w,h,depth):
    n=w*h
    if depth==9:
        pal=bytes((i*19+c*67)%256 for i in range(256) for c in range(4))
        raw=bytes((i*37+i//11)%256 for i in range(n))
        expected=b''.join(bytes([pal[i*4+2],pal[i*4+1],pal[i*4],255]) for i in raw)
    else:
        pal=b'';size=depth//8
        raw=bytes((i*37+i//11)%256 for i in range(n*size))
        expected=b''.join(raw[i:i+3]+b'\xff' for i in range(0,len(raw),size))
    return struct.pack('<3sBHHI',b'lgf',depth,w,h,0)+pal+raw,expected
def vsp(w,h,indices=None,streams=None):
    assert w%8==0
    if indices is None:indices=bytes((x*3+y*5+x//8)%16 for y in range(h) for x in range(w))
    pal=bytes((i*7+c*5)%16 for i in range(16) for c in range(3))
    if streams is None:
        z=bytearray()
        for x in range(0,w,8):
            for plane in range(4):
                for y in range(h):
                    v=sum(((indices[y*w+x+k]>>plane)&1)<<(7-k) for k in range(8))
                    z.extend(bytes([7,v]) if v<8 else bytes([v]))
        streams=z
    expected=b''.join(bytes([pal[i*3]*17,pal[i*3+2]*17,pal[i*3+1]*17,255]) for i in indices)
    return struct.pack('<HHHHBB',0,0,w//8,h,0,0)+pal+streams,expected
def commands():
    # 2 columns of 8 pixels, four rows, explicit independent planes:
    # literal/escaped, RLE, pair, cross plane, invert, previous column.
    cols=[
        [[0x00,0x04,0xa0,0xff],[0x12]*4,[0x99,0x77]*2,[0xff,0xfb,0x5f,0x00]],
        [[0x00,0x04,0xa0,0xff],[0x00,0x04,0xa0,0xff],[0x99,0x77,0x99,0x77],[0x00,0x04,0xa0,0xff]]
    ]
    stream=bytes([7,0,7,4,0xa0,0xff,1,3,0x12,2,1,0x99,0x77,6,3,3, 0,3,3,3,0,3,4,3])
    idx=bytes(sum(((col[p][y]>>(7-x))&1)<<p for p in range(4)) for y in range(4) for col in cols for x in range(8))
    return vsp(16,4,idx,stream)
def fixtures():
    for w,h in [(1,1),(3,5),(16,3),(33,33),(160,160),(320,200)]:
        for depth in (9,24,32):yield f'lgf-{depth}-{w}x{h}.lgf',*lgf(w,h,depth)
    for w,h in [(8,1),(16,5),(32,3),(160,160),(640,400),(640,401)]:
        yield f'vsp-{w}x{h}.vsp',*vsp(w,h)
    yield 'commands.vsp',*commands()
def main():
 with tempfile.TemporaryDirectory() as d:
    o=P.Path(d)/'probe.o';so=P.Path(d)/'probe.so'
    S.run([os.environ.get('NASM','nasm'),'-f','elf64','-I',str(ROOT)+'/',str(ROOT/'tests/vn/probe.asm'),'-o',str(o)],check=True)
    S.run(['cc','-shared','-fPIC','-O2',str(ROOT/'tests/vn/probe.c'),str(o),'-o',str(so)],check=True)
    lib=C.CDLL(str(so));fns={k:getattr(lib,'decode_'+k) for k in ('lgf','vsp')}
    for f in fns.values():f.argtypes=[C.c_void_p,C.c_size_t,C.POINTER(Info)];f.restype=C.c_int
    def decode(data,ext,oc=2*1024*1024,wc=1024*1024,budget=0):
        ins=Guard(len(data));out=Guard(oc);work=Guard(wc)
        C.memmove(ins.addr,data,len(data))
        i=Info(out=out.addr,work=work.addr,wc=wc,oc=oc,budget=budget)
        r=fns[ext](ins.addr,len(data),C.byref(i));assert r in range(5),(r,i.detail)
        p=C.string_at(out.addr,i.ow*i.oh*4) if r==1 else None
        ins.close();out.close();work.close()
        return r,i,p
    cases=list(fixtures())
    for name,data,px in cases:
        ext=name.rsplit('.',1)[-1]
        r,i,p=decode(data,ext)
        assert r==1 and p==px,(name,r,i.detail,next(((k,a,b) for k,(a,b) in enumerate(zip(p or b'',px)) if a!=b),None))
        assert decode(data,ext,oc=0)[0]==2
        if ext=='vsp':assert decode(data,ext,wc=0)[0]==3
        assert decode(data,ext,budget=1)[0]==0
        assert decode(data+b'\0',ext)[0]!=1
    print(len(cases),'exact fixture pairs; opaque, palette, VSP all opcodes; caps/budget/exact length')
    rng=random.Random(7300);n=0
    for name,data,px in cases[-10:]:
        ext=name.rsplit('.',1)[-1]
        for k in range(min(len(data),160)):
            assert decode(data[:k],ext)[0]!=1;n+=1
        for k in range(100):
            b=bytearray(data);pos=rng.randrange(len(b));b[pos]^=rng.randrange(1,256)
            decode(bytes(b),ext);n+=1
    # bad references to unavailable data
    for op in (0,3,4,5):
        d=bytearray(vsp(8,1)[0]);d[58:]=bytes([op,0]);assert decode(bytes(d),'vsp')[0]!=1
    print(n,'guarded truncations/mutations; uninitialized references refused')
if __name__=='__main__':main()
