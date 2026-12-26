"""Original synthetic G00 fixtures, exact raw BGRA and guarded malformed inputs."""
import ctypes as C,os,pathlib as P,random,struct,subprocess as S,tempfile
from test import Guard,Info
ROOT=P.Path(__file__).resolve().parents[2]
def pack(kind,w,h,raw,tokens=None):
    unit=3 if kind==0 else 1
    minimum=1 if kind==0 else 2
    if tokens is None:tokens=[raw[i:i+unit] for i in range(0,len(raw),unit)]
    data=bytearray()
    for i in range(0,len(tokens),8):
        batch=tokens[i:i+8]
        data.append(sum(1<<j for j,t in enumerate(batch) if isinstance(t,bytes)))
        for t in batch:
            if isinstance(t,bytes):data.extend(t)
            else:
                distance,count=t
                data.extend(struct.pack('<H',(distance<<4)|(count-minimum)))
    return struct.pack('<BHHII',kind,w,h,len(data)+8,len(raw))+data
def rgb(w,h):
    raw=bytes((i*37+i//11)%256 for i in range(w*h*3))
    return pack(0,w,h,raw),b''.join(raw[i:i+3]+b'\xff' for i in range(0,len(raw),3))
def indexed(w,h,n=256):
    pal=bytes((i*19+c*61)%256 for i in range(n) for c in range(4))
    idx=bytes((i*7+i//11)%n for i in range(w*h))
    raw=struct.pack('<H',n)+pal+idx
    return pack(1,w,h,raw),b''.join(pal[i*4:i*4+4] for i in idx)
def tiled(w,h,regions=1):
    canvas=bytearray(w*h*4)
    rects=[]
    for j,(x,y,rw,rh) in enumerate([(0,0,w-2,h-2),(1,1,1,1)]):
        pixels=bytes((17+i*31+j*19)%256 for i in range(rw*rh*4))
        for row in range(rh):
            pos=((row+y+1)*w+x+1)*4
            canvas[pos:pos+4*rw]=pixels[row*4*rw:(row+1)*4*rw]
        rects.append(struct.pack('<5H',x,y,0,rw,rh)+bytes(82)+pixels)
    tile=struct.pack('<HH',1,len(rects))+bytes(112)+b''.join(rects)
    entries=[b'']*(regions//2)+[tile]*(regions-regions//2)
    offs=4+len(entries)*8;directory=bytearray(struct.pack('<I',regions))
    for e in entries:
        directory.extend(struct.pack('<2I',offs if e else 0,len(e)));offs+=len(e)
    packet=pack(2,w,h,bytes(directory)+b''.join(entries))
    outer=struct.pack('<I',regions)+b''.join(struct.pack('<6I',1 if e else 0,1 if e else 0,w-1,h-1,0,0) for e in entries)
    return packet[:5]+outer+packet[5:],bytes(canvas)
def fixtures():
    for w,h in [(4,4),(33,29),(160,160)]:
        for n in (1,2,4):yield f'tiled-{w}-{n}.g00',*tiled(w,h,n)
    for w,h in [(1,1),(3,5),(16,3),(33,33),(160,160),(320,200)]:
        yield f'rgb-{w}x{h}.g00',*rgb(w,h)
        for n in (1,17,256):yield f'pal-{n}-{w}x{h}.g00',*indexed(w,h,n)
    raw=b'\x11\x3e\x80'*17
    yield 'copy-color.g00',pack(0,17,1,raw,[raw[:3],(1,16)]),b'\x11\x3e\x80\xff'*17
    pal=b'\x12\x35\x98\x80'
    raw=b'\x01\x00'+pal+b'\x00'*18
    yield 'copy-index.g00',pack(1,18,1,raw,[bytes([a]) for a in raw[:7]]+[(1,17)]),pal*18
def main():
 with tempfile.TemporaryDirectory() as d:
    o=P.Path(d)/'probe.o';so=P.Path(d)/'probe.so'
    S.run([os.environ.get('NASM','nasm'),'-f','elf64','-I',str(ROOT)+'/',str(ROOT/'tests/vn/probe.asm'),'-o',str(o)],check=True)
    S.run(['cc','-shared','-fPIC','-O2',str(ROOT/'tests/vn/probe.c'),str(o),'-o',str(so)],check=True)
    f=C.CDLL(str(so)).decode_g00;f.argtypes=[C.c_void_p,C.c_size_t,C.POINTER(Info)];f.restype=C.c_int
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
        assert r==1 and p==px,(name,r,i.detail)
        assert decode(data,oc=0)[0]==2
        assert decode(data,wc=0)[0]==3
        assert decode(data,budget=1)[0]==0
        assert decode(data+b'\0')[0]!=1
    print(len(cases),'exact G00 fixture pairs inc overlap, palette alpha; caps/budget/trailing')
    rng=random.Random(7100);n=0
    for name,data,px in cases[:3]+cases[-10:]:
        for k in range(min(len(data),150)):
            assert decode(data[:k])[0]!=1;n+=1
        for k in range(100):
            b=bytearray(data);pos=rng.randrange(len(b));b[pos]^=rng.randrange(1,256)
            decode(bytes(b));n+=1
    assert decode(b'\x03'+cases[0][1][1:])[0]==4
    invalid=pack(1,1,1,b'\x01\x00\x01\x02\x03\xff\x01')
    assert decode(invalid)[0]==0
    print(n,'guarded truncations/mutations; unknown type and invalid palette index refused')
if __name__=='__main__':main()
