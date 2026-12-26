"""Synthetic line palettes; independent known RGB444 values, mask and interlace."""
import tempfile, struct
from pathlib import Path
import test_retro_amiga as r
def fixture(fmt,lace=0):
    colors=[[((i+2*y)%16,(i*3+y)%16,(i+y*5)%16) for i in range(16)] for y in range(3 if fmt==b'SHAM' and lace else 5)]
    idx=[[x%16 for x in range(19)] for y in range(5)]
    mask=[[not (x and x%4==0) for x in range(19)] for y in range(5)]
    tab=b''.join(struct.pack('>H',R<<8|G<<4|B) for row in colors for R,G,B in row)
    data=r.ilbm_file(idx,6 if fmt==b'SHAM' else 4,masking=1,mask=mask,camg=(0x800 if fmt==b'SHAM' else 0)|lace,extra=[r.chunk(fmt,(b'\0\0' if fmt==b'SHAM' else b'')+tab)])
    pixels=b''.join(bytes([17*B,17*G,17*R,255 if mask[y][x] else 0]) for y,row in enumerate(idx) for x,i in enumerate(row) for R,G,B in [colors[y//2 if fmt==b'SHAM' and lace else y][i]])
    return data,pixels
def main():
  import sys
  with tempfile.TemporaryDirectory() as t:
    r.TMP=t;r.build()
    for f in (b'SHAM',b'CTBL'):
      for lace in (0,4):
        d,p=fixture(f,lace);h,v=r.run_asm(d);assert h[0]==1 and v==p
        if 'write' in sys.argv:Path('proofs/'+f.decode()+str(lace)+'.iff').write_bytes(d)
    d,p=fixture(b'SHAM');i=d.index(b'SHAM');d=bytearray(d);d[i+9]=1;assert r.run_asm(d)[0][0]!=1
    print('SHAM v0 progressive/laced; CTBL progressive/laced; mask and RGB exact; bad SHAM version refused.')
if __name__=='__main__':main()
