"""Genuine KiriKiri encoder, using synthetic images only; independent BGRA oracle.
Build tests/vn/tlg6_fixture.cpp with the separately downloaded krt_tlg source
and set KRT_TLG_FIXTURE to the resulting test-only generator executable.
"""
import ctypes as C,os,pathlib as P,random,subprocess as S,tempfile
from test import Guard,Info
ROOT=P.Path(__file__).resolve().parents[2]
def main():
 with tempfile.TemporaryDirectory() as d:
    d=P.Path(d);o=d/'probe.o';so=d/'probe.so'
    S.run([os.environ.get('NASM','nasm'),'-f','elf64','-I',str(ROOT)+'/',str(ROOT/'tests/vn/probe.asm'),'-o',str(o)],check=True)
    S.run(['cc','-shared','-fPIC','-O2',str(ROOT/'tests/vn/probe.c'),str(o),'-o',str(so)],check=True)
    f=C.CDLL(str(so)).decode_tlg;f.argtypes=[C.c_void_p,C.c_size_t,C.POINTER(Info)];f.restype=C.c_int
    def decode(data,oc=512*1024,wc=1024*1024,budget=0):
        ins=Guard(len(data));out=Guard(oc);work=Guard(wc)
        C.memmove(ins.addr,data,len(data))
        i=Info(out=out.addr,work=work.addr,wc=wc,oc=oc,budget=budget)
        r=f(ins.addr,len(data),C.byref(i));assert r in range(5),(r,i.detail)
        p=C.string_at(out.addr,i.ow*i.oh*4) if r==1 else None
        ins.close();out.close();work.close()
        return r,i,p
    cases=0;n=0;rng=random.Random(761)
    for w,h in [(1,1),(3,5),(8,8),(9,9),(16,17),(31,23),(160,160),(320,200)]:
     for pat in range(6):
      for a in range(2):
        p=d/'ref.tlg6';arg=(w,h,a,pat,(a+pat)%2)
        S.run([os.environ['KRT_TLG_FIXTURE'],str(p),*map(str,arg)],check=True)
        data=p.read_bytes();px=P.Path(str(p)+'.bgra').read_bytes()
        r,i,got=decode(data)
        assert r==1 and px==got,(arg,r,i.detail, next(((j,px[j],got[j]) for j in range(len(px)) if px[j]!=got[j]),None) if got else None)
        assert decode(data,oc=0)[0]==2 and decode(data,wc=0)[0]==3
        assert decode(data,budget=1)[0]!=1
        cases+=1
        if w==9 or (w==160 and pat==3):
            for k in range(min(len(data),180)):
                cut=decode(data[:k]);n+=1
                if cut[0]==1:
                    assert data[:4]==b'TLG0' and k==15+int.from_bytes(data[11:15],'little') and cut[2]==px, (arg,k)
            for k in range(200):
                b=bytearray(data);pos=rng.randrange(len(b));b[pos]^=rng.randrange(1,256);decode(bytes(b));n+=1
    print(cases,'exact BGRA genuine KiriKiri TLG6; '+str(n)+' guard-page truncations and mutations')
if __name__=='__main__':main()
