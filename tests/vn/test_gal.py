"""Original synthetic single/multi-frame Will WIPF. No external masks."""
import ctypes as C,os,pathlib as P,random,struct,subprocess as S,tempfile
from test import Guard,Info
ROOT=P.Path(__file__).resolve().parents[2]
def gal(w,h,v=107,z=0,a=True):
    import zlib
    pk=lambda n:struct.pack('<I',n)
    head=b'Gale'+str(v).encode('ascii')
    if v>=103:
        hd=bytearray(40)
        struct.pack_into('<5I',hd,0,v,w,h,24,1)
        hd[22]=z
        head+=pk(40)+hd
    else:head+=bytes(9)
    frame=pk(2)+b'F0'+bytes(13)+struct.pack('<4I',1,w,h,24)
    layer=struct.pack('<iiBiIBI',0,0,1,-1,255,a,3)+b'lay'
    if v==107:layer+=bytes(1)
    out=bytearray();stride=(w*3+3)&~3;astride=(w+3)&~3
    pix=bytes((17+i*61+i//3)%256 for i in range(stride*h))
    alpha=bytes((41+i*17)%256 for i in range(astride*h)) if a else b''
    for y in range(h):
        for x in range(w):
            i=y*stride+3*x
            out.extend(pix[i:i+3]+bytes([alpha[y*astride+x] if a else 255]))
    if v>=103 and not z:
        pix=zlib.compress(pix);alpha=zlib.compress(alpha) if a else b''
    return head+frame+layer+pk(len(pix))+pix+pk(len(alpha))+alpha,bytes(out)
def fixtures():
    for v in range(100,108):
        for z in ([1] if v<103 else [0,1]):
            for a in (False,True):yield f'{v}-{z}-{a}.gal',*gal(7,11,v,z,a)
def main():
 with tempfile.TemporaryDirectory() as d:
    o=P.Path(d)/'probe.o';so=P.Path(d)/'probe.so'
    S.run([os.environ.get('NASM','nasm'),'-f','elf64','-I',str(ROOT)+'/',str(ROOT/'tests/vn/probe.asm'),'-o',str(o)],check=True)
    S.run(['cc','-shared','-fPIC','-O2',str(ROOT/'tests/vn/probe.c'),str(o),'-o',str(so)],check=True)
    f=C.CDLL(str(so)).decode_gal;f.argtypes=[C.c_void_p,C.c_size_t,C.POINTER(Info)];f.restype=C.c_int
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
        assert decode(data,wc=0)[0] in (1,3)
        assert decode(data,budget=1)[0]==0
        assert decode(data+b'\0')[0]!=1
    print(len(cases),'exact GAL fixtures unshuffled one layer and optional alpha; caps/budget/trailing')
    rng=random.Random(7101);n=0
    for name,data,px in cases:
        for k in range(min(len(data),150)):
            assert decode(data[:k])[0]!=1;n+=1
        for k in range(100):
            b=bytearray(data);pos=rng.randrange(len(b));b[pos]^=rng.randrange(1,256)
            decode(bytes(b));n+=1
    bad=bytearray(cases[0][1]);bad[0]=0
    assert decode(bytes(bad))[0]!=1
    a=bytearray(gal(7,11)[0]);a[32]=1;assert decode(bytes(a))[0]==4
    print(n,'guarded truncations/mutations; shuffled input refused')
if __name__=='__main__':main()
