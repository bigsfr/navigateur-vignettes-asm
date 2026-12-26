"""Original synthetic single/multi-frame Will WIPF. No external masks."""
import ctypes as C,os,pathlib as P,random,struct,subprocess as S,tempfile
from test import Guard,Info
ROOT=P.Path(__file__).resolve().parents[2]
def wip(w,h,depth,tokens=None,raw=None):
    n=w*h
    if raw is None:raw=bytes((i*37+i//11)%256 for i in range(n*(depth//8)))
    if tokens is None:tokens=[bytes([v]) for v in raw]
    data=bytearray()
    for i in range(0,len(tokens),8):
        batch=tokens[i:i+8]
        data.append(sum(1<<j for j,t in enumerate(batch) if isinstance(t,bytes)))
        for t in batch:
            if isinstance(t,bytes):data.extend(t)
            else:
                pos,count=t;data.extend(struct.pack('>H',(pos<<4)|(count-2)))
    palette=bytes((i*13+c*61)%256 for i in range(256) for c in range(4)) if depth==8 else b''
    expected=b''.join(bytes([palette[v*4+2],palette[v*4+1],palette[v*4],255]) for v in raw) if depth==8 else b''.join(bytes([raw[i],raw[i+n],raw[i+2*n],255]) for i in range(n))
    return struct.pack('<4sHHIIiiII',b'WIPF',1,depth,w,h,0,0,0,len(data))+palette+data,expected
def fixtures():
    for depth in (8,24):
        frames=[wip(w,h,depth) for w,h in [(7,3),(3,2),(5,5)]]
        for count in (2,3):
            selected=frames[:count]
            data=b'WIPF'+struct.pack('<HH',count,depth)+b''.join(d[8:32] for d,_ in selected)+b''.join(d[32:] for d,_ in selected)
            yield f'multi-{count}-{depth}.wip',data,selected[0][1]
    for w,h in [(1,1),(3,5),(16,3),(33,33),(160,160),(320,200)]:
        for depth in (8,24):yield f'{depth}-{w}x{h}.wip',*wip(w,h,depth)
    yield 'zero.wip',*wip(17,1,8,[(0,17)],bytes(17))
    yield 'copy.wip',*wip(18,1,8,[b'\x71',(1,17)],b'\x71'*18)
    raw=bytes((i%251 for i in range(4095)))
    yield 'wrap.wip',*wip(4112,1,8,[bytes([x]) for x in raw]+[(4095,17)],raw+raw[-1:]*17)
def main():
 with tempfile.TemporaryDirectory() as d:
    o=P.Path(d)/'probe.o';so=P.Path(d)/'probe.so'
    S.run([os.environ.get('NASM','nasm'),'-f','elf64','-I',str(ROOT)+'/',str(ROOT/'tests/vn/probe.asm'),'-o',str(o)],check=True)
    S.run(['cc','-shared','-fPIC','-O2',str(ROOT/'tests/vn/probe.c'),str(o),'-o',str(so)],check=True)
    f=C.CDLL(str(so)).decode_wip;f.argtypes=[C.c_void_p,C.c_size_t,C.POINTER(Info)];f.restype=C.c_int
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
    print(len(cases),'exact WIPF fixture pairs incl overlap/ring wrap; caps/budget/trailing')
    rng=random.Random(7101);n=0
    for name,data,px in cases[:4]+cases[-10:]:
        for k in range(min(len(data),150)):
            assert decode(data[:k])[0]!=1;n+=1
        for k in range(100):
            b=bytearray(data);pos=rng.randrange(len(b));b[pos]^=rng.randrange(1,256)
            decode(bytes(b));n+=1
    bad=bytearray(cases[0][1]);bad[4]=0
    assert decode(bytes(bad))[0]!=1
    print(n,'guarded truncations/mutations; invalid count refused')
if __name__=='__main__':main()
