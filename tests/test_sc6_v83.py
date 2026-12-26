"""Usage: python3 tests/test_sc6_v83.py /path/to/retro_misc_harness"""
from pathlib import Path
import tempfile, struct, random, subprocess, sys
def fixture(n):
    h=192 if n==24576 else 212
    rng=random.Random(n)
    ix=rng.randbytes(512*h)
    palette=[(0,0,0),(0,0,0),(1,6,1),(3,7,3)]
    data=bytearray(n)
    for i in range(len(ix)//4):
        a,b,c,d=ix[4*i:4*i+4];data[i]=((a&3)<<6)|((b&3)<<4)|((c&3)<<2)|(d&3)
    if n>=0x76a0:
        palette=[(7,0,0),(0,7,0),(0,0,7),(7,7,7)]
        for i,(r,g,b) in enumerate(palette): data[0x7680+2*i:0x7682+2*i]=bytes([r*16+b,g])
    colors=[bytes([round(b*255/7),round(g*255/7),round(r*255/7),255]) for r,g,b in palette]
    return struct.pack('<BHHH',254,0,n-1,0)+data,b''.join(colors[x&3] for x in ix),h
if __name__=='__main__':
    with tempfile.TemporaryDirectory() as tmp:
        def run(data):
            a=Path(tmp)/'img.sc6';o=Path(tmp)/'out'
            a.write_bytes(data);subprocess.run([sys.argv[1],'q',str(a),str(o),'160'],check=True)
            s=o.read_bytes();return struct.unpack('<10q',s[:80]),s[80:]
        for n in (24576,27136,0x76a0,32768):
            data,expected,h=fixture(n)
            hdr,out=run(data);assert hdr[:5]==(1,512,h,512,h) and out==expected
            hdr,out=run(data[7:]);assert hdr[:5]==(1,512,h,512,h) and out==expected
            for bad in (data[:-1],data+b'x',b'\0'+data[1:],data[:1]+b'\1'+data[2:],data[:5]+b'\1'+data[6:]):
                hdr,out=run(bad)
                assert hdr[0]==0 and not out
    print('SC6: 8 exact BGRA (4 BSAVE + 4 raw) + 20 invalid refused')
