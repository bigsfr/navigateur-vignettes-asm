"""HAM-E equivalent physical field pairs; different palette per parity."""
import itertools,tempfile,os
import test_retro_amiga as r
from test_amiga_hame import oracle

def fixture(mode,banks,comp,w=640,rows=4,reverse=False):
    pal=[(136 if i&8 else 0,136 if i&4 else 0,(136 if i&2 else 0)+(17 if i&1 else 0)) for i in range(16)]
    if reverse:pal=pal[::-1]
    even=[(i*5%256,i*7%256,i*9%256) for i in range(banks*64)]
    odd=[(b,g,rr) for rr,g,b in even]
    rgb=(even,odd)
    cookie=bytes.fromhex('a2 f5 84 dc 6d b0 7f')+bytes([mode])
    lines=[cookie+bytes(v for color in rgb[f][b*64:b*64+64] for v in color)+bytes(w//2-200) for b in range(banks) for f in (0,1)]
    expected=bytearray(bytes.fromhex('000000ff')*(w*banks*2))
    for y in range(rows):
        if mode==0x14:codes=bytes((1+x*3+y*7)%(banks*64) for x in range(w//2))
        else:
            cycle=[1,0x7f,0x9f,0xff,2,0x40,0x80,0xc0,60+(y%banks),3,0x41,0x82,0xc3]
            codes=bytes(cycle[x%len(cycle)] for x in range(w//2))
        lines.append(codes)
        bank=0;R=G=B=0
        for c in codes:
            if mode==0x14:R,G,B=rgb[y&1][c]
            elif c<60:R,G,B=rgb[y&1][bank*64+c]
            elif c<64:bank=c-60
            elif c<128:B=(c&63)<<2
            elif c<192:R=(c&63)<<2
            else:G=(c&63)<<2
            expected+=bytes([B,G,R,255])*2
    idx=[[n^15 if reverse else n for byte in row for n in (byte>>4,byte&15)] for row in lines]
    return r.ilbm_file(idx,4,pal,camg=0x8004,comp=comp),bytes(expected)

def main():
 external=os.environ.get("NO_EXTERNAL_RECOIL")!="1"
 if not external: print("NOTICE: external RECOIL unavailable; handcrafted source raster oracle only")
 with tempfile.TemporaryDirectory() as work:
    r.TMP=work;r.build();count=0
    for mode,banks,comp,w,reverse in itertools.product((0x14,0x18),(1,2,4),(0,1),(640,704),(False,True)):
        d,expected=fixture(mode,banks,comp,w,reverse=reverse)
        if external:
            rw,rh,px=oracle(d);assert px==expected,(mode,banks,comp,w,reverse,rw,rh)
        else:rw,rh=w,banks*2+4
        h,p=r.run_asm(d);assert h[0]==1 and h[1]==rw and h[2]==rh and p==expected,(mode,banks,comp,w,reverse,h)
        assert r.guard(d)[0]==0
        assert r.run_asm(d[:-3])[0][0]!=1
        count+=1
    print(count,'interlaced HAME exact against RECOIL; distinct field palettes, raw and ByteRun1; guards' if external else 'interlaced HAME source raster exact; distinct field palettes, raw and ByteRun1; guards')
if __name__=='__main__':main()
