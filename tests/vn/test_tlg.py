"""Original synthetic TLG5 encoder, independently generated pixels."""
import ctypes as C,os,pathlib as P,random,struct,subprocess as S,tempfile
from test import Guard,Info
ROOT=P.Path(__file__).resolve().parents[2]
def slide_encode(raw,ring,write):
    tokens=[];i=0
    while i<len(raw):
        n=0;pos=-1
        if len(raw)-i>=3:
            pos=(ring+ring[:2]).find(raw[i:i+3])
            if 0<=pos<4096 and pos!=write:
                cap=min(273,len(raw)-i,((write-pos)&4095))
                while n<cap and raw[i+n]==ring[(pos+n)&4095]:n+=1
        if n<3:n=1;tokens.append((False,raw[i:i+1]))
        elif n<18:tokens.append((True,struct.pack('<H',pos|((n-3)<<12))))
        else:tokens.append((True,struct.pack('<HB',pos|0xf000,n-18)))
        for b in raw[i:i+n]:ring[write]=b;write=(write+1)&4095
        i+=n
    out=bytearray()
    for i in range(0,len(tokens),8):
        batch=tokens[i:i+8];out.append(sum((1<<j) for j,(match,_) in enumerate(batch) if match))
        for _,raw in batch:out.extend(raw)
    return bytes(out),write
def tlg5(w,h,colors=4,bh=4,pattern=0,mode='mixed',wrapper=False,tags=b'',opaque=False):
    if pattern==1:px=bytes([37,37,37,128])*w*h
    elif pattern==2:px=bytes((x*11+y*3+c*53)%256 if c<3 else 255 for y in range(h) for x in range(w) for c in range(4))
    else:px=bytes((x*43+y*19+c*67+11)%256 if c<3 or colors==4 else 255 for y in range(h) for x in range(w) for c in range(4))
    ring=bytearray(4096);write=0;blocks=[];marks=[]
    for y0 in range(0,h,bh):
        planes=[bytearray() for _ in range(colors)]
        for y in range(y0,min(h,y0+bh)):
            prev=[0]*colors
            for x in range(w):
                i=(y*w+x)*4
                d=[(px[i+c]-(px[i-w*4+c] if y else 0))%256 for c in range(colors)]
                v=[(d[c]-prev[c])%256 for c in range(colors)];prev=d
                v[0]=(v[0]-v[1])%256;v[2]=(v[2]-v[1])%256
                for c in range(colors):planes[c].append(v[c])
        b=bytearray()
        for p in planes:
            p=bytes(p);trial=bytearray(ring);enc,wp=slide_encode(p,trial,write)
            if mode=='compressed' or (mode=='mixed' and len(enc)<len(p)):
                ring=trial;write=wp;mark=0;blob=enc
            else:mark=1;blob=p
            marks.append(mark);b.extend(bytes([mark])+struct.pack('<I',len(blob))+blob)
        blocks.append(bytes(b))
    raw=b'TLG5.0\0raw\x1a'+bytes([colors])+struct.pack('<III',w,h,bh)+b''.join(struct.pack('<I',len(b)) for b in blocks)+b''.join(blocks)
    if wrapper:raw=b'TLG0.0\0sds\x1a'+struct.pack('<I',len(raw))+raw+tags
    if colors==3 or opaque:px=b''.join(px[i:i+3]+b'\xff' for i in range(0,len(px),4))
    return raw,px,marks
def tag(k,v):return str(len(k)).encode()+b':'+k+b'='+str(len(v)).encode()+b':'+v+b','
def chunk(k,v):return k+struct.pack('<I',len(v))+v
def fixtures():
    for w,h in [(1,1),(3,5),(16,7),(33,33),(160,160)]:
        for c in (3,4):
            for mode in ('raw','mixed','compressed'):
                yield f'{w}-{h}-{c}-{mode}',*tlg5(w,h,c,4,0,mode)
    for pattern in (0,1,2):
        for bh in (1,4,16):
            for wrapper in (False,True):
                yield f'pattern-{pattern}-bh{bh}-sds{wrapper}',*tlg5(129,43,4,bh,pattern,'mixed',wrapper,chunk(b'tags',tag(b'mode',b'alpha')+tag(b'LEFT',b'30'))+chunk(b'junk',b'\x00\x01') if wrapper else b'')
    yield 'opaque-sds',*tlg5(160,160,4,4,0,'mixed',True,chunk(b'tags',tag(b'mode',b'opaque')),True)
    yield 'ring-wrap',*tlg5(137,53,4,37,1,'compressed')
def main():
 with tempfile.TemporaryDirectory() as d:
    o=P.Path(d)/'probe.o';so=P.Path(d)/'probe.so'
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
    cases=list(fixtures());mixed=0;raw=0;comp=0
    for name,data,px,marks in cases:
        r,i,p=decode(data)
        assert r==1 and p==px,(name,r,i.detail,next(((k,a,b) for k,(a,b) in enumerate(zip(p or b'',px)) if a!=b),None))
        assert decode(data,oc=0)[0]==2
        assert decode(data,wc=0)[0]==3
        assert decode(data,budget=1)[0]==0
        assert decode(data+b'\0')[0]!=1
        mixed+=len(set(marks))==2;raw+=marks.count(1);comp+=marks.count(0)
    print(len(cases),'exact fixture pairs; mixed cases',mixed,'raw/compressed planes',raw,comp)
    rng=random.Random(7001);n=0
    for name,data,px,_ in [cases[2],cases[9],cases[-4],cases[-2],cases[-1]]:
        for k in range(min(len(data),180)):
            r,i,p=decode(data[:k]);assert r!=1 or (data.startswith(b'TLG0') and p==px)
            n+=1
        for k in range(180):
            b=bytearray(data);pos=rng.randrange(len(b));b[pos]^=rng.randrange(1,256)
            decode(bytes(b));n+=1
    print(n,'guard-page truncations/mutations, no crash')
    for k in (b'addalpha',b'unknown'):
        f1=tlg5(3,3,4,4,1,'mixed',True,chunk(b'tags',tag(b'mode',k)))[0]
        assert decode(f1)[0]==4
    a=bytearray(tlg5(3,3)[0]);a[3]=ord('6');assert decode(bytes(a))[0]!=1
    a=tlg5(3,3,4,4,0,'mixed',True,chunk(b'tags',b'100:mode=1:x,'))[0];assert decode(a)[0]==0
    print('additive/unknown mode, mislabeled TLG5 and malformed SDS refused')
if __name__=='__main__':main()
