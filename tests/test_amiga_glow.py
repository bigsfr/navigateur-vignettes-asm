"""OS3.5 FORM ICON: independent reference, handcrafted PackBits bitstream, no artwork."""
import itertools,random,struct,tempfile
import test_retro_amiga as r
from test_amiga_icon import fixture as classic
import os
if os.environ.get("NO_EXTERNAL_AMIGAINFO")!="1": import amigainfo as ref
else: ref=None

def packunits(values,depth):
    # Independent encoder: alternating repeat and literal packets.
    bits=''
    i=0
    while i<len(values):
        n=1
        while i+n<len(values) and values[i+n]==values[i] and n<128:n+=1
        if n>=2:
            bits+=f'{257-n:08b}{values[i]:0{depth}b}';i+=n
        else:
            group=values[i:i+min(5,len(values)-i)]
            bits+=f'{len(group)-1:08b}'+''.join(f'{v:0{depth}b}' for v in group);i+=len(group)
    bits+='0'*(-len(bits)%8)
    return int(bits,2).to_bytes(len(bits)//8,'big')

def fixture(w,h,depth,imgc,palc,transparent,meta=False):
    rng=random.Random(w*101+h+depth)
    n=2**depth
    palette=[((i*37+9)%256,(i*13+2)%256,(i*23+4)%256) for i in range(n)]
    idx=[rng.randrange(n) for _ in range(w*h)]
    idx[:min(w*h,7)]=[n-1]*min(w*h,7)
    idx[-1]=0
    img=packunits(idx,depth) if imgc else bytes(idx)
    pal=bytes(v for rgb in palette for v in rgb)
    pal=packunits(list(pal),8) if palc else pal
    body=struct.pack('>6B2H',n-1,n-1,2+transparent,imgc,palc,depth,len(img)-1,len(pal)-1)+img+pal
    face=struct.pack('>4BH',w-1,h-1,0,0x11,n*3-1)
    ext=r.chunk(b'FORM',b'ICON'+r.chunk(b'FACE',face)+r.chunk(b'IMAG',body))
    # Generate independent classic fallback using earlier tested constructor.
    base,_=classic(17,11,1,2,meta)
    if meta:
        b=bytearray(base)
        # optional selected image, then tool strings and drawer-data2
        struct.pack_into('>I',b,26,1);struct.pack_into('>I',b,50,1);struct.pack_into('>I',b,54,1);struct.pack_into('>I',b,70,1)
        b+=base[134:]+struct.pack('>I',5)+b'test\0'+struct.pack('>I',8)+struct.pack('>I',5)+b'X=Yz\0'+struct.pack('>I',4)+b'xxx\0'+bytes(6)
        base=bytes(b)
    expected=b''.join(bytes([B,G,R,255]) if not transparent or i!=n-1 else bytes(4) for i in idx for R,G,B in [palette[i]])
    return base+ext,expected

def main():
  if ref is None: print("NOTICE: external amigainfo unavailable; handcrafted source raster oracle only")
  with tempfile.TemporaryDirectory() as work:
    r.TMP=work;r.build();count=0
    for depth,c,p,alpha,meta in itertools.product((1,2,3,4,5,6,7,8),(0,1),(0,1),(0,1),(0,1)):
        d,expected=fixture(19,13,depth,c,p,alpha,meta)
        if ref is not None:
            oracle=ref.to_image(ref.load(d)).convert('RGBA').tobytes('raw','BGRA')
            assert oracle==expected,(depth,c,p,alpha,meta)
        got=r.run_asm(d);assert got and got[0][0]==1 and got[1]==expected,(depth,c,p,alpha,meta,got and got[0])
        assert r.guard(d)[0]==0
        count+=1
    d,expected=fixture(160,160,8,1,1,True,True)
    h,p=r.run_asm(d);assert h[0]==1 and p==expected
    if ref is not None:
        generated=ref.save(ref.load(d));h,p=r.run_asm(generated);assert h[0]==1 and p==expected
        assert r.guard(generated)[0]==0
        print("amigainfo writer roundtrip exact")
    off=d.index(b'FORM',134)
    # Truncate modern FORM after its identifier (otherwise a classic-only fallback remains valid).
    for cut in range(off+12,len(d),max(1,(len(d)-off)//64)):
        got=r.run_asm(d[:cut]);assert got and got[0][0]!=1,cut
    # True malformed palette/pixel flags, unknown compression and truncated IFF.
    im=d.index(b'IMAG',off)+8
    for off2,value in ((im+2,0),(im+3,2),(im+4,2),(im+5,0),(im+5,9)):
        data=bytearray(d);data[off2]=value;assert r.run_asm(data)[0][0]!=1
        assert r.guard(data)[0]==0
    print(count,'exact against amigainfo + memory guards; 160 x160 RLE; malformed FORM controls' if ref is not None else 'source raster exact + memory guards; 160 x160 RLE; malformed FORM controls')
if __name__=='__main__':main()
