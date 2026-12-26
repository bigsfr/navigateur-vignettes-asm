"""NewIcons: synthetic normal IM1 streams with reference reader.
First-line complete palette, line-flush pixels, standard ASCII and zero RLE."""
import itertools,random,struct,tempfile
import os
if os.environ.get("NO_EXTERNAL_AMIGAINFO")!="1": import amigainfo as oracle
else: oracle=None
import test_retro_amiga as r
from test_amiga_icon import fixture as classic

def enc(values,depth,rle):
    bits=''.join(f'{v:0{depth}b}' for v in values)
    bits+='0'*(-len(bits)%7)
    vals=[int(bits[i:i+7],2) for i in range(0,len(bits),7)]
    a=bytearray();i=0
    while i<len(vals):
        v=vals[i]
        if v==0 and rle:
            n=1
            while n<47 and i+n<len(vals) and vals[i+n]==0:n+=1
            a.append(0xd0+n);i+=n
        else:
            a.append(v+(0x20 if v<80 else 0x51));i+=1
    return bytes(a)
def fixture(w,h,n,alpha,rle,meta=False):
    rnd=random.Random(w*h+n)
    # Large palette can fit first line with long zero runs.
    palette=[(i*9%256,i*13%256,i*15%256) if i<min(n,24) else (0,0,0) for i in range(n)]
    p=bytes(c for rgb in palette for c in rgb)
    encpal=enc(p,8,rle)
    assert len(encpal)<=118,(n,len(encpal))
    bits=max(1,(n-1).bit_length())
    idx=[rnd.randrange(n) for _ in range(w*h)]
    idx[:min(20,len(idx))]=[0]*min(len(idx),20)
    lines=[b"*** DON'T EDIT THE FOLLOWING LINES!! ***",b'IM1='+bytes([66 if alpha else 67,w+33,h+33,(n>>6)+33,(n&63)+33])+encpal]
    # line groups multiple of 7 / bitdepth to ensure no accidental extra pixel
    # at boundaries under independent decoder. Last group padded only.
    block=91 if bits<=7 else 85
    for i in range(0,len(idx),block):lines.append(b'IM1='+enc(idx[i:i+block],bits,rle))
    base,_=classic(13,11,1,2,meta);base=bytearray(base)
    struct.pack_into('>I',base,54,1)
    if meta:struct.pack_into('>I',base,50,1);base+=struct.pack('>I',5)+b'tool\0'
    base+=struct.pack('>I',(len(lines)+1)*4)
    for line in lines:base+=struct.pack('>I',len(line)+1)+line+b'\0'
    if meta:base+=bytes(6)
    expected=b''.join(bytes([B,G,R,255]) if not alpha or i else bytes(4) for i in idx for R,G,B in [palette[i]])
    return bytes(base),expected
def main():
 if oracle is None: print("NOTICE: external amigainfo unavailable; handcrafted source raster oracle only")
 with tempfile.TemporaryDirectory() as work:
    r.TMP=work;r.build();count=0
    for n,alpha,rle,meta in itertools.product((2,4,8,16,24,64,128,256),(0,1),(0,1),(0,1)):
        if n>24 and not rle:continue
        d,expected=fixture(31,23,n,alpha,rle,meta)
        if oracle is not None:
            ref=oracle.to_image(oracle.load(d)).convert('RGBA').tobytes('raw','BGRA')
            assert ref==expected,(n,alpha,rle,meta)
        h,p=r.run_asm(d);assert h[0]==1 and p==expected,(n,alpha,rle,meta,h)
        assert r.guard(d)[0]==0
        count+=1
    d,expected=fixture(93,93,256,1,1,True)
    h,p=r.run_asm(d);assert h[0]==1 and p==expected
    for offset,value in ((4,65),(5,32),(6,127),(7,32),(8,97),(9,0x80)):
        pos=d.index(b'IM1=')+offset
        bad=bytearray(d);bad[pos]=value
        assert r.run_asm(bad)[0][0]!=1
        assert r.guard(bad)[0]==0
    # Corrupted indices (color 3 for palette of length 3) must not be output.
    d,_=fixture(4,4,3,1,0,False)
    first=d.index(b'IM1=');second=d.index(b'IM1=',first+4)
    bad=bytearray(d);bad[second+4]=0xc1
    assert r.run_asm(bad)[0][0]!=1
    print(count,'NewIcons exact vs independent oracle and guards; 93x93 with 256-colour palette; 7 malformed controls' if oracle is not None else 'NewIcons source raster exact and guards; 93x93 with 256-colour palette; 7 malformed controls')
if __name__=='__main__':main()
