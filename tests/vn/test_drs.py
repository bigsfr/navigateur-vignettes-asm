"""Original synthetic single/multi-frame Will WIPF. No external masks."""
import ctypes as C,os,pathlib as P,random,struct,subprocess as S,tempfile
from test import Guard,Info
ROOT=P.Path(__file__).resolve().parents[2]
def drs(w,h,typ=0,mode=None):
    magic=[bytes.fromhex(x) for x in ('b9aab3b3','abadaaba','b7b6b8b7')][typ]
    bpp=2 if typ==2 else 3
    stride=(w*bpp+3)&~3
    raw=bytes((17+i*51+i//4)%256 for i in range(stride*h))
    if mode is None:
        chunks=[raw[i:i+750] for i in range(0,len(raw),750)]
        data=b''.join(bytes([4+(len(c)+2)//3])+c for c in chunks)
    else:
        raw=(b'abc'*((len(raw)+2)//3))[:len(raw)]
        # 12 B total: first literal followed by one or three matches.
        ops=[bytes([0,3]),bytes([1,3,1]),bytes([2,3,1,0]),bytes([3,1])*3,bytes([4,1,0])*3]
        data=bytes([5])+b'abc'+ops[mode]
    expected=bytearray()
    for y in range(h):
        for x in range(w):
            i=y*stride+x*bpp
            if bpp==3:expected.extend(raw[i:i+3]+bytes([255]))
            else:
                v=int.from_bytes(raw[i:i+2],'little')
                b,g,r=v&31,(v>>5)&63,v>>11
                expected.extend([(b<<3)|(b>>2),(g<<2)|(g>>4),(r<<3)|(r>>2),255])
    return magic+struct.pack('<HH',w,h)+data,bytes(expected)
def fixtures():
    for w,h in [(1,1),(3,5),(16,3),(33,33),(160,160)]:
        for typ in range(3): yield f'{w}-{h}-{typ}.drg',*drs(w,h,typ)
    for op in range(5): yield f'op{op}.ggd',*drs(4,1,0,op)
def main():
 with tempfile.TemporaryDirectory() as d:
    o=P.Path(d)/'probe.o';so=P.Path(d)/'probe.so'
    S.run([os.environ.get('NASM','nasm'),'-f','elf64','-I',str(ROOT)+'/',str(ROOT/'tests/vn/probe.asm'),'-o',str(o)],check=True)
    S.run(['cc','-shared','-fPIC','-O2',str(ROOT/'tests/vn/probe.c'),str(o),'-o',str(so)],check=True)
    f=C.CDLL(str(so)).decode_drs;f.argtypes=[C.c_void_p,C.c_size_t,C.POINTER(Info)];f.restype=C.c_int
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
    print(len(cases),'exact DRS fixture pairs incl all five match opcodes; caps/budget/trailing')
    rng=random.Random(7101);n=0
    for name,data,px in cases:
        for k in range(min(len(data),150)):
            assert decode(data[:k])[0]!=1;n+=1
        for k in range(100):
            b=bytearray(data);pos=rng.randrange(len(b));b[pos]^=rng.randrange(1,256)
            decode(bytes(b));n+=1
    bad=bytearray(cases[0][1]);bad[0]=0
    assert decode(bytes(bad))[0]!=1
    print(n,'guarded truncations/mutations; unknown marker refused')
if __name__=='__main__':main()
