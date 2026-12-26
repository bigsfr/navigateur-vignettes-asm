"""Independent synthetic D.O. fixtures and guarded NASM execution."""
import ctypes as C,os,pathlib as P,random,struct,subprocess as S,tempfile
from test import Guard,Info
ROOT=P.Path(__file__).resolve().parents[2]
def bgra(raw):return b''.join(raw[i:i+3]+b'\xff' for i in range(0,len(raw),3))
def gga(w,h,raw=None):
    if raw is None:raw=bytes((i*37+i//11)%256 for i in range(w*h*3))
    stream=b''.join(bytes([(1<<len(raw[i:i+8]))-1])+raw[i:i+8] for i in range(0,len(raw),8))
    return struct.pack('<hhHHI',0,0,w,h,len(raw))+stream,bgra(raw)
def gga_packets(w,h,tokens,expect):
    # Explicit LZ tokens with absolute ring positions, independent expected raw.
    s=bytearray()
    for i in range(0,len(tokens),8):
        batch=tokens[i:i+8];s.append(sum((1<<j) for j,t in enumerate(batch) if isinstance(t,int)))
        for t in batch:
            if isinstance(t,int):s.append(t)
            else:
                off,n=t;s.extend([off&255,((off>>4)&0xf0)|(n-3)])
    assert len(expect)==w*h*3
    return struct.pack('<hhHHI',0,0,w,h,len(expect))+s,bgra(expect)
def ggs(w,h,values=None):
    if values is None:values=bytes((i*17+i//23)%256 for i in range(w*h*3))
    stream=bytearray()
    for c in range(3):
        q=values[c::3]
        for i in range(0,len(q),251):
            part=q[i:i+251];stream.append(len(part)+4);stream.extend(part)
    return struct.pack('<hhHH',0,0,w,h)+stream,bgra(values)
def vrs(w,h,idx=None):
    if idx is None:idx=bytes((i*19+i//17)%256 for i in range(w*h))
    pal=bytes((i*13+c*61)%256 for i in range(256) for c in range(3))
    stream=bytearray()
    for i in range(0,len(idx),319):
        part=idx[i:i+319]
        if len(part)<64:stream.append(len(part))
        else:stream.extend([0,len(part)-64])
        stream.extend(part)
    return vrs_stream(w,h,pal,stream,idx)
def vrs_stream(w,h,pal,stream,idx):
    return b'DO\0\0'+struct.pack('<HHI',w,h,0)+pal+stream,b''.join(bytes([pal[i*3],pal[i*3+2],pal[i*3+1],255]) for i in idx)
def flags_msb(tokens):
    out=bytearray()
    for i in range(0,len(tokens),8):
        batch=tokens[i:i+8]
        out.append(sum(128>>j for j,(literal,_) in enumerate(batch) if literal))
        for _,raw in batch:out.extend(raw)
    return bytes(out)
def pdt10(w,h,raw=None,alpha=None,color_stream=None,alpha_stream=None):
    if raw is None:raw=bytes((i*37+i//11)%256 for i in range(w*h*3))
    if color_stream is None:color_stream=flags_msb([(True,raw[i:i+3]) for i in range(0,len(raw),3)])
    if alpha is not None and alpha_stream is None:alpha_stream=flags_msb([(True,bytes([a])) for a in alpha])
    header=bytearray(32);header[:5]=b'PDT10';struct.pack_into('<II',header,12,w,h)
    if alpha is not None:struct.pack_into('<I',header,28,32+len(color_stream))
    struct.pack_into('<I',header,8,32+len(color_stream)+len(alpha_stream or b''))
    return bytes(header)+color_stream+(alpha_stream or b''),b''.join(raw[i:i+3]+bytes([alpha[i//3] if alpha is not None else 255]) for i in range(0,len(raw),3))
def pdt11(w,h,idx=None,stream=None,offsets=None):
    if idx is None:idx=bytes((i*29+i//13)%256 for i in range(w*h))
    if stream is None:stream=flags_msb([(True,bytes([a])) for a in idx])
    if offsets is None:offsets=[1]*16
    palette=bytes((i*31+c*69)%256 for i in range(256) for c in range(4))
    header=bytearray(32);header[:5]=b'PDT11';struct.pack_into('<III',header,8,1120+len(stream),w,h)
    return bytes(header)+palette+struct.pack('<16I',*offsets)+stream,b''.join(palette[i*4:i*4+3]+b'\xff' for i in idx)
def rc8(w,h,idx=None,stream=None):
    if idx is None:idx=bytes((i*29+i//13)%256 for i in range(w*h))
    if stream is None:
        o=bytearray(idx[:1])
        for i in range(1,len(idx),65663):
            p=idx[i:i+65663];n=len(p)
            if n<128:o.append(n-1)
            else:o.extend(bytes([127])+struct.pack('<H',n-128))
            o.extend(p)
        stream=bytes(o)
    palette=bytes((i*31+c*69)%256 for i in range(256) for c in range(3))
    return struct.pack('<I4sIII',0x9a925a98,b'8_00',w,h,len(stream))+palette+stream,b''.join(bytes([palette[i*3+2],palette[i*3+1],palette[i*3],255]) for i in idx)
def fixtures():
    for w,h in [(1,1),(3,5),(16,3),(33,33),(160,160),(320,200)]:
        yield f'lit-{w}-{h}.gga',*gga(w,h)
        yield f'lit-{w}-{h}.ggs',*ggs(w,h)
        yield f'lit-{w}-{h}.vrs',*vrs(w,h)
        yield f'lit-{w}-{h}.pdt',*pdt10(w,h)
        yield f'alpha-{w}-{h}.pdt',*pdt10(w,h,alpha=bytes((i*29)%256 for i in range(w*h)))
        yield f'pal-{w}-{h}.pdt',*pdt11(w,h)
        yield f'lit-{w}-{h}.rc8',*rc8(w,h)
    # Ring prefill, overlap and cross-wrap at 0xfff.
    yield 'zero.gga',*gga_packets(3,2,[(0,18)],bytes(18))
    yield 'overlap.gga',*gga_packets(7,1,[3,7,9,(0xfee,18)],bytes([3,7,9])*7)
    seed=bytes(range(18))
    yield 'wrap.gga',*gga_packets(12,1,[*seed,(0xfee,18)],seed*2)
    # 12 pixels per channel: each uses literals, repeat or copy+aligned skip.
    b=bytes([10,20,30,40,40,40,10,20,30,0,0,0])
    g=bytes([5]*12)
    r=bytes([7,8,7,8,7,8,0,0,0,7,8,7])
    sb=bytes([8,10,20,30,40,0,2,40,1,3,18,3,9])
    sg=bytes([0,12,5])
    sr=bytes([6,7,8,2,4,6,0,4,9,0,1,3,27])
    raw=bytes(x for t in zip(b,g,r) for x in t)
    yield 'commands.ggs',struct.pack('<hhHH',0,0,4,3)+sb+sg+sr,bgra(raw)
    pal=bytes((i*7+c*31)%256 for i in range(256) for c in range(3))
    # short literal3, short repeat4, LZ distance7 count3;
    # then extended repeat65 and extended reference distance1 count12.
    stream=bytes([3,2,4,6,0x43,0x90,6,0x40,0,0x80,0,2])
    idx=bytes([2,4,6]+[6]*4+[2,4,6]+[6]*65+[6]*12)
    yield 'commands.vrs',*vrs_stream(len(idx),1,pal,stream,idx)
    # PDT10 overlapping color reference and alpha reference: 17 pixels.
    color=bytes([10,20,30]);raw=color*17
    stream=flags_msb([(True,color),(False,struct.pack('<H',15))])
    ast=flags_msb([(True,b'\x80'),(False,bytes([14,0]))])
    yield 'copy.pdt',*pdt10(17,1,raw,bytes([128])*17,stream,ast)
    # PDT11 zero prefix gap, then literal and reference. Palette X ignored.
    offsets=[3,1]+[1]*14;idx=bytes([0,0,0,9,9,9])
    stream=flags_msb([(False,bytes([0x10])),(True,b'\x09'),(False,bytes([1]))])
    yield 'copy11.pdt',*pdt11(6,1,idx,stream,offsets)
    # RC8 all 16 shift-table vectors at width 16; independent expected
    # source locations from explicit (row lookback, x displacement) pairs.
    vec=[(0,-1),(0,-2),(0,-3),(0,-4),(1,3),(1,2),(1,1),(1,0),(1,-1),(1,-2),(1,-3),(2,2),(2,1),(2,0),(2,-1),(2,-2)]
    initial=bytes(range(64));out=bytearray(initial)
    stream=bytearray([initial[0],62]);stream.extend(initial[1:])
    for ctl,(rows,dx) in enumerate(vec):
        dist=16*rows-dx
        stream.append(0x80|(ctl<<3))
        for _ in range(3):out.append(out[-dist])
    yield 'vectors.rc8',*rc8(16,7,bytes(out),bytes(stream))
    yield 'longcopy.rc8',*rc8(1,64,b'\xa5'*64,bytes([0xa5,0x87])+struct.pack('<H',53))

def main():
 with tempfile.TemporaryDirectory() as d:
    o=P.Path(d)/'probe.o';so=P.Path(d)/'probe.so'
    S.run([os.environ.get('NASM','nasm'),'-f','elf64','-I',str(ROOT)+'/',str(ROOT/'tests/vn/probe.asm'),'-o',str(o)],check=True)
    S.run(['cc','-shared','-fPIC','-O2',str(ROOT/'tests/vn/probe.c'),str(o),'-o',str(so)],check=True)
    f=C.CDLL(str(so)).decode_more;f.argtypes=[C.c_void_p,C.c_size_t,C.POINTER(Info),C.c_char_p];f.restype=C.c_int
    def decode(data,ext,oc=512*1024,wc=1024*1024,budget=0):
        ins=Guard(len(data));out=Guard(oc);work=Guard(wc)
        C.memmove(ins.addr,data,len(data))
        i=Info(out=out.addr,work=work.addr,wc=wc,oc=oc,budget=budget)
        r=f(ins.addr,len(data),C.byref(i),ext.encode());assert r in range(5),(r,i.detail)
        p=C.string_at(out.addr,i.ow*i.oh*4) if r==1 else None
        ins.close();out.close();work.close()
        return r,i,p
    cases=list(fixtures())
    for name,data,px in cases:
        ext=name.rsplit('.',1)[-1]
        r,i,p=decode(data,ext)
        assert r==1 and p==px,(name,r,i.detail,next(((k,a,b) for k,(a,b) in enumerate(zip(p or b'',px)) if a!=b),None))
        assert decode(data,ext.upper())[2]==px
        assert decode(data,'bin')[0]==4
        assert decode(data,ext,oc=0)[0]==2
        assert decode(data,ext,wc=0)[0]==3
        assert decode(data,ext,budget=1)[0]==0
        assert decode(data+b'\0',ext)[0]!=1
    print(len(cases),'exact fixture pairs incl uppercase; caps/budget/extension/trailing refusal')
    rng=random.Random(6902);n=0
    for name,data,px in cases[-9:]:
        ext=name.rsplit('.',1)[-1]
        for k in range(min(len(data),200)):
            assert decode(data[:k],ext)[0]!=1;n+=1
        for k in range(150):
            b=bytearray(data);pos=rng.randrange(len(b));b[pos]^=rng.randrange(1,256)
            decode(bytes(b),ext);n+=1
    print(n,'guard-page truncations/mutations, no crash')
    a=bytearray(pdt11(3,3)[0]);struct.pack_into('<I',a,28,1121)
    assert decode(bytes(a),'pdt')[0]==4
    a=bytearray(rc8(3,3)[0]);a[4]=ord('T')
    assert decode(bytes(a),'rc8')[0]==4
    print('PDT11 alpha and non-RC8 signatures refused')
if __name__=='__main__':main()
