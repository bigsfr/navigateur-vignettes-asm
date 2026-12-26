"""ILBM24 direct arithmetic RGB oracle; no third-party artwork."""
import sys, pathlib,struct,tempfile,subprocess
import test_retro_amiga as r
def chunk(k,d):return k+struct.pack('>I',len(d))+d+b'\0'*(len(d)%2)
def fixture(w,h,mask,br):
    body=b''; ref=bytearray()
    for y in range(h):
        line=[((0,0,0) if x==0 else ((19*x+13*y)%256,(43*x+5*y)%256,(3*x+79*y)%256))+(255 if (not mask or (x+y)%3!=1) else 0,) for x in range(w)]
        for R,G,B,A in line: ref+=bytes((B,G,R,A))
        for p in range(24+mask):
            row=bytearray(2*((w+15)//16))
            for x,v in enumerate(line):
                if (v[p//8]>>(p%8))&1:row[x//8]|=128>>(x%8)
            body+=(bytes([len(row)-1]) if br else b'')+row
    hd=struct.pack('>HHhhBBBBHBBhh',w,h,0,0,24,mask,br,0,0,1,1,w,h)
    return chunk(b'FORM',b'ILBM'+chunk(b'BMHD',hd)+chunk(b'BODY',body)),bytes(ref)
def main():
  with tempfile.TemporaryDirectory() as tmp:
    r.TMP=tmp;r.build()
    for w in [1,9,16,19,64]:
      for m in [0,1]:
        for b in [0,1]:
          d,ref=fixture(w,4,m,b);ans=r.run_asm(d);assert ans and ans[0][0]==1 and ans[1]==ref,(w,m,b,ans)
          assert r.run_asm(d[:-3])[0][0]!=1
    d,ref=fixture(19,4,0,0)
    if 'write' in sys.argv:pathlib.Path('proofs/ilbm24.iff').write_bytes(d)
    f=pathlib.Path(tmp,'iff24.iff');f.write_bytes(d)
    b=subprocess.check_output(['ffmpeg','-v','error','-i',str(f),'-f','rawvideo','-pix_fmt','bgra','-'])
    assert b==ref
    print('20 RGB/mask/ByteRun1 pixel-exact, 20 truncated inputs rejected; independent FFmpeg RGB24 exact.')
if __name__=='__main__':main()
