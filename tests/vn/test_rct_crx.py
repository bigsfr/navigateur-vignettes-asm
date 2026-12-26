"""Original RCT/CRX synthetic fixtures and guarded NASM execution."""
import ctypes as C,os,pathlib as P,random,struct,subprocess as S,tempfile,zlib
from test import Guard,Info
ROOT=P.Path(__file__).resolve().parents[2]
def rct(w,h,version=0,raw=None,stream=None):
    if raw is None:raw=bytes((i*37+i//11)%256 for i in range(w*h*3))
    if stream is None:
        tokens=[raw[:3]];left=raw[3:]
        while left:
            n=min(len(left)//3,65663)
            tokens.append(bytes([n-1]) if n<128 else bytes([127])+struct.pack('<H',n-128))
            tokens.append(left[:n*3]);left=left[n*3:]
        stream=b''.join(tokens)
    return struct.pack('<I4sIII',0x9a925a98,b'TC0'+bytes([48+version]),w,h,len(stream))+(b'\0\0' if version else b'')+stream,b''.join(raw[i:i+3]+b'\xff' for i in range(0,len(raw),3))
def crx(w,h,depth=0,mode=1,flags=0,filters=None):
    n=w*h
    if depth<2:
        step=3+depth
        bgra=bytes((i*23+i//13)%256 for i in range(n*step))
        expected=b''.join(bgra[i:i+step]+(b'\xff' if step==3 else b'') for i in range(0,len(bgra),step))
        if depth==1 and mode!=1:
            raw=b''.join(bytes([bgra[i+3]^(255 if mode==0 else 0)])+bgra[i:i+3] for i in range(0,len(bgra),4))
        else:raw=bgra
        if filters is None:filters=[0]*h
        packed=bytearray()
        for y in range(h):
            f=filters[y];packed.append(f)
            for x in range(w*step):
                i=y*w*step+x
                pred=0
                if f==0 and x>=step:pred=raw[i-step]
                if f==1:pred=raw[i-w*step]
                if f==2 and x>=step:pred=raw[i-w*step-step]
                if f==3 and x<(w-1)*step:pred=raw[i-w*step+step]
                packed.append((raw[i]-pred)%256)
        pal=b''
    else:
        raw=bytes((i*29+i//13)%depth for i in range(n))
        pal=b'\xff\x00\xff'+bytes((i*37+c*71)%256 for i in range(1,depth) for c in range(3))
        expected=b''.join(b'\xff\xff\xff\xff' if i==0 else bytes([pal[i*3+2],pal[i*3+1],pal[i*3],255]) for i in raw)
        packed=raw
    stream=zlib.compress(packed)
    return struct.pack('<4shhHHHHHH',b'CRXG',0,0,w,h,2,flags,depth,mode)+pal+(struct.pack('<I',len(stream)) if flags else b'')+stream,expected
def fixtures():
    for w,h in [(1,1),(3,5),(16,3),(33,33),(160,160),(320,200)]:
        for v in (0,1):yield f'rct-{v}-{w}x{h}.rct',*rct(w,h,v)
        for depth,mode in [(0,1),(1,0),(1,1),(1,2),(17,0),(256,0)]:
            yield f'crx-{depth}-{mode}-{w}x{h}.crx',*crx(w,h,depth,mode,16,[(0 if y==0 else y%4) for y in range(h)])
    # First literal pixel and horizontal overlap length 16.
    yield 'copy.rct',*rct(17,1,raw=b'\x11\x55\x80'*17,stream=b'\x11\x55\x80\x83'+struct.pack('<H',12))
    # Vertical row reference (offset index 9 -> one row above).
    a=bytes(range(12));stream=a[:3]+bytes([2])+a[3:]+bytes([0x80+9*4+3])+struct.pack('<H',0)
    yield 'vertical.rct',*rct(4,2,raw=a+a,stream=stream)
def main():
 with tempfile.TemporaryDirectory() as d:
    o=P.Path(d)/'probe.o';so=P.Path(d)/'probe.so'
    S.run([os.environ.get('NASM','nasm'),'-f','elf64','-I',str(ROOT)+'/',str(ROOT/'tests/vn/probe.asm'),'-o',str(o)],check=True)
    S.run(['cc','-shared','-fPIC','-O2',str(ROOT/'tests/vn/probe.c'),str(o),'-o',str(so)],check=True)
    lib=C.CDLL(str(so));fns={k:getattr(lib,'decode_'+k) for k in ('rct','crx')}
    for f in fns.values():f.argtypes=[C.c_void_p,C.c_size_t,C.POINTER(Info)];f.restype=C.c_int
    def decode(data,ext,oc=512*1024,wc=1024*1024,budget=0):
        ins=Guard(len(data));out=Guard(oc);work=Guard(wc)
        C.memmove(ins.addr,data,len(data))
        i=Info(out=out.addr,work=work.addr,wc=wc,oc=oc,budget=budget)
        r=fns[ext](ins.addr,len(data),C.byref(i));assert r in range(5),(r,i.detail)
        p=C.string_at(out.addr,i.ow*i.oh*4) if r==1 else None
        ins.close();out.close();work.close()
        return r,i,p
    cases=list(fixtures())
    for name,data,px in cases:
        ext=name.rsplit('.',1)[-1];r,i,p=decode(data,ext)
        assert r==1 and p==px,(name,r,i.detail,next(((k,a,b) for k,(a,b) in enumerate(zip(p or b'',px)) if a!=b),None))
        assert decode(data,ext,oc=0)[0]==2
        assert decode(data,ext,wc=0)[0]==3
        assert decode(data,ext,budget=1)[0]==0
        assert decode(data+b'\0',ext)[0]!=1
    print(len(cases),'exact fixture pairs; RCT clear 0/1 and references, CRX2 filters and alpha; caps/budget/exact length')
    rng=random.Random(7301);n=0
    for name,data,px in cases[-10:]:
        ext=name.rsplit('.',1)[-1]
        for k in range(min(len(data),160)):
            assert decode(data[:k],ext)[0]!=1;n+=1
        for k in range(100):
            b=bytearray(data);pos=rng.randrange(len(b));b[pos]^=rng.randrange(1,256)
            decode(bytes(b),ext);n+=1
    a=bytearray(rct(3,3)[0]);a[5]=ord('S');assert decode(bytes(a),'rct')[0]==4
    a=bytearray(rct(3,3,1)[0]);a[20]=1;assert decode(bytes(a),'rct')[0]==4
    a=bytearray(crx(3,3)[0]);a[12]=1;assert decode(bytes(a),'crx')[0]==4
    a=bytearray(crx(3,3)[0]);a[12]=3;assert decode(bytes(a),'crx')[0]==4
    print(n,'guarded truncations/mutations; encrypted/overlay/RCT or CRX1/3 refused')
if __name__=='__main__':main()
