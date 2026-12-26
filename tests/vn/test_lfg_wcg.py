"""Original LFG/WCG fixture encoders and raw BGRA oracle."""
import ctypes as C,os,pathlib as P,random,struct,subprocess as S,tempfile
from test import Guard,Info
ROOT=P.Path(__file__).resolve().parents[2]
def lfg(w,h,mode=1,key=3,idx=None,stream=None):
    assert w%8==0
    if idx is None:idx=bytes((i*3+i//11)%16 for i in range(w*h))
    pal=bytes((i*7+c*5)%16 for i in range(16) for c in range(3))
    def code(a,b):return sum(((a>>k)&1)<<(2*k+1)|((b>>k)&1)<<(2*k) for k in range(4))
    if stream is None:
        if mode==1:z=[code(idx[i],idx[i+1]) for i in range(0,len(idx),2)]
        else:z=[code(idx[y*w+x],idx[y*w+x+1]) for x in range(0,w,2) for y in range(h)]
        stream=b''.join(bytes([0xff])+bytes(z[i:i+8]) for i in range(0,len(z),8))
    header=b'LEAFCODE'+bytes((pal[i]<<4)|pal[i+1] for i in range(0,48,2))+struct.pack('<hhhhBBHI',0,0,w//8-1,h-1,mode,key,0,w*h//2)
    px=b''.join(bytes([pal[i*3+2]*17,pal[i*3+1]*17,pal[i*3]*17,0 if i==key else 255]) for i in idx)
    return header+stream,px
def wcg(w,h,px=None,palette_count=None):
    if px is None:px=bytes((i*29+i//13)%256 for i in range(w*h*4))
    out=bytearray(struct.pack('<8sII',bytes([87,71,0x71,2,0x20,0,0,0x40]),w,h))
    for off in (2,0):
        words=[int.from_bytes(px[i+off:i+off+2],'little')^(0xff00 if off==2 else 0) for i in range(0,len(px),4)]
        pal=list(dict.fromkeys(words))
        if palette_count:
            # Exercise long index alphabets; rare used words placed at tail
            target=set(words);pal=[v for v in range(65536) if v not in target][:palette_count-len(target)]+pal
        ids={v:i for i,v in enumerate(pal)}
        width=3 if len(pal)<4098 else 4
        maxlen=7 if width==3 else 15
        bits=''
        i=0
        while i<len(words):
            n=1
            while i+n<len(words) and words[i+n]==words[i] and n<17:n+=1
            if n>1:bits+='0'*width+f'{n-2:04b}'
            j=ids[words[i]];length=max(1,j.bit_length())
            bits+=f'{min(maxlen,length):0{width}b}'
            if length>=maxlen:bits+='1'*(length-maxlen)+'0'
            bits+=f'{j & ((1<<max(1,length-1))-1):0{max(1,length-1)}b}'
            i+=n
        bits+='0'*((-len(bits))%8)
        stream=bytes(int(bits[i:i+8],2) for i in range(0,len(bits),8))
        out+=struct.pack('<IIHH',len(words)*2,len(stream),len(pal),7 if width==3 else 14)+struct.pack('<'+'H'*len(pal),*pal)+stream
    return bytes(out),px
def fixtures():
    for w,h in [(8,1),(16,5),(32,3),(160,160),(320,200)]:
        for mode in (0,1):
            for key in (3,255):yield f'lfg-{mode}-{key}-{w}x{h}.lfg',*lfg(w,h,mode,key)
    for w,h in [(1,1),(3,5),(16,3),(33,33),(160,160),(320,200)]:
        yield f'wcg-{w}x{h}.wcg',*wcg(w,h)
    yield 'ring.lfg',*lfg(8,4,idx=bytes([0,0])*16,stream=bytes([0])+struct.pack('<H',13))
    # RLE count17 and index extension >7 or >15
    for n in (256,4097,4098,40000):
        yield f'extended-{n}.wcg',*wcg(17,1,px=bytes([1,2,3,128])*17,palette_count=n)
def main():
 with tempfile.TemporaryDirectory() as d:
    o=P.Path(d)/'probe.o';so=P.Path(d)/'probe.so'
    S.run([os.environ.get('NASM','nasm'),'-f','elf64','-I',str(ROOT)+'/',str(ROOT/'tests/vn/probe.asm'),'-o',str(o)],check=True)
    S.run(['cc','-shared','-fPIC','-O2',str(ROOT/'tests/vn/probe.c'),str(o),'-o',str(so)],check=True)
    lib=C.CDLL(str(so));fns={k:getattr(lib,'decode_'+k) for k in ('lfg','wcg')}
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
        if ext=='lfg':assert decode(data,ext,wc=0)[0]==3
        assert decode(data,ext,budget=1)[0]==0
        assert decode(data+b'\0',ext)[0]!=1
    print(len(cases),'exact fixture pairs; LFG row/column and transparent key; WCG planes, RLE, long palette indexes; caps/budget/exact length')
    rng=random.Random(7302);n=0
    for name,data,px in cases[-10:]:
        ext=name.rsplit('.',1)[-1]
        for k in range(min(len(data),160)):
            assert decode(data[:k],ext)[0]!=1;n+=1
        for k in range(100):
            b=bytearray(data);pos=rng.randrange(len(b));b[pos]^=rng.randrange(1,256)
            decode(bytes(b),ext);n+=1
    print(n,'guarded truncations/mutations')
if __name__=='__main__':main()
