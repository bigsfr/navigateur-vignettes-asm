"""Planar RGBA32; interop with FFmpeg iff, raw & ByteRun1."""
import struct,tempfile,subprocess
import test_retro_amiga as r
def fixture(w,h,comp):
    rows=[[((19*x+13*y)%256,(43*x+5*y)%256,(3*x+79*y)%256,(x*17+y*11)%256) for x in range(w)] for y in range(h)]
    body=bytearray()
    for row in rows:
        for i in range(32):
            packed=bytearray(((w+15)//16)*2)
            for x,v in enumerate(row):
                packed[x//8]|=((v[i//8]>>(i%8))&1)<<(7-x%8)
            if comp:body.append(len(packed)-1)
            body+=packed
    bmhd=struct.pack('>HHhhBBBBHBBhh',w,h,0,0,32,0,comp,0,0,1,1,w,h)
    d=r.chunk(b'FORM',b'ILBM'+r.chunk(b'BMHD',bmhd)+r.chunk(b'BODY',body))
    return d,b''.join(bytes([B,G,R,A]) for row in rows for R,G,B,A in row)
def main():
  with tempfile.TemporaryDirectory() as t:
    r.TMP=t;r.build()
    for w in (1,9,16,17,31,64):
      for comp in (0,1):
        d,expected=fixture(w,4,comp);h,buf=r.run_asm(d);assert h[0]==1 and buf==expected
        oracle=subprocess.check_output(['ffmpeg','-hide_banner','-v','error','-f','iff','-i','pipe:','-frames:v','1','-f','rawvideo','-pix_fmt','bgra','pipe:'],input=d)
        assert oracle==expected
        assert r.run_asm(d[:-3])[0][0]!=1
        assert r.guard(d)[0]==0
    print('ILBM32 RGB+A: raw/ByteRun1; 12 exact rasters (NASM vs known BGRA vs FFmpeg), 12 guard checks and 12 truncations')
if __name__=='__main__':main()
