"""Known colours across changed/unchanged lines; PCHG 1.2 layout."""
import struct,tempfile,sys
from pathlib import Path
import test_retro_amiga as r
def fixture(fmt):
    pal=[(1,2,3)]*32;idx=[[0,17,1]]*5
    if fmt==1:
        records=b'\1\1'+struct.pack('>HH',0x0123,0x1abc)+b'\1\0'+struct.pack('>H',0x1f00)
        changes=[(17,34,51),(170,187,204),(255,0,0)]
    else:
        def color(i,c):return struct.pack('>HBBBB',i,0,c[0],c[2],c[1])
        changes=[(1,77,234),(7,222,6),(188,43,61)]
        records=b'\0\2'+color(0,changes[0])+color(17,changes[1])+b'\0\1'+color(1,changes[2])
    payload=struct.pack('>HHhHHHHHI',0,fmt,1,3,2,0,17,2,3)+bytes.fromhex('a0000000')+records
    d=r.ilbm_file(idx,5,pal,extra=[r.chunk(b'PCHG',payload)])
    output=bytearray()
    for y,row in enumerate(idx):
        if y==1:pal[0],pal[17]=changes[:2]
        if y==3:pal[1]=changes[2]
        for i in row:
            R,G,B=pal[i];output+=bytes([B,G,R,255])
    return d,output
def main():
  with tempfile.TemporaryDirectory() as t:
    r.TMP=t;r.build()
    for f in (1,2):
        d,p=fixture(f);h,v=r.run_asm(d);assert h[0]==1 and v==p,(h,v,p)
        if 'write' in sys.argv:Path('proofs/pchg'+str(f)+'.ilbm').write_bytes(d)
        at=d.index(b'PCHG')+8
        for offset in (0,2,8,16):
            raw=bytearray(d);raw[at+offset]^=1;assert r.run_asm(raw)[0][0]!=1
    print('PCHG raw RGB444/888 exact; base palette, negative controls and persistent updates OK.')
if __name__=='__main__':main()
