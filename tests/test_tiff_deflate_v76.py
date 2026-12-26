"""Generate fixtures in a private directory; compare NASM with Pillow/libtiff pixels."""
from pathlib import Path
import tempfile,subprocess,struct,zlib,random,sys,io,os
from PIL import Image
root=Path(__file__).resolve().parents[1]
def fixture(end,tag,pred,level,spp,w,h,rps):
    u=lambda f,*a:struct.pack(end+f,*a)
    rng=random.Random(741); pixels=bytes(rng.randrange(256) for _ in range(w*h*spp))
    strips=[]
    for y in range(0,h,rps):
        chunk=bytearray(pixels[y*w*spp:(y+rps)*w*spp])
        if pred==2:
            for j in range(len(chunk)-1, -1, -1):
                if j%(w*spp)>=spp:chunk[j]=(chunk[j]-chunk[j-spp])&255
        strips.append(zlib.compress(chunk,level))
    n=len(strips); tags=[(256,4,[w]),(257,4,[h]),(258,3,[8]*spp),(259,3,[tag]),(262,3,[1 if spp==1 else 2]),(273,4,[0]*n),(277,3,[spp]),(278,4,[rps]),(279,4,list(map(len,strips))),(284,3,[1]),(317,3,[pred])]
    def header():
        base=8+2+12*len(tags)+4; ext=bytearray(); directory=bytearray()
        for key,kind,values in tags:
            val=u(('H' if kind==3 else 'I')*len(values),*values)
            if len(val)>4:
                off=base+len(ext);ext+=val
                val=u('I',off)
            directory+=u('HHI',key,kind,len(values))+val.ljust(4,b'\0')
        return (b'II' if end=='<' else b'MM')+u('HIH',42,8,len(tags))+directory+u('I',0)+ext
    start=len(header()); off=start; offsets=[]
    for strip in strips: offsets.append(off);off+=len(strip)
    tags[5]=(273,4,offsets)
    return bytes(header())+b''.join(strips),start,offsets
def run():
  count=neg=0
  with tempfile.TemporaryDirectory() as td:
    d=Path(td)
    exe=d/'h'; subprocess.run([os.environ.get('NASM','nasm'),'-f','elf64','tests/harness.asm','-o',str(d/'h.o')],cwd=root,check=True)
    subprocess.run(['ld',str(d/'h.o'),'-o',str(exe)],check=True)
    def decode(data):
      (d/'f').write_bytes(data);subprocess.run([str(exe),'a',str(d/'f'),str(d/'o'),'160'],check=True,timeout=10)
      raw=(d/'o').read_bytes();return struct.unpack('<8Q',raw[:64]),raw[64:]
    for end in ['<','>']:
      for tag in [8,32946]:
       for pred in [1,2]:
        for level in [0,1,9]:
         for spp in [1,3]:
          data,offset,offsets=fixture(end,tag,pred,level,spp,117,43,20)
          info,px=decode(data); im=Image.open(io.BytesIO(data)).convert('RGBA')
          assert info[:4]==(1,117,43,117) and px==im.tobytes('raw','BGRA'),(end,tag,pred,level,spp,info)
          count+=1
          bad=bytearray(data);bad[offsets[1]-1]^=1
          for malformed in [bad,data[:-2],data[:offset]+b'\xff'+data[offset+1:]]:
            assert decode(malformed)[0][0]!=1
            neg+=1
    print(f'{count} exact libtiff pixel tests; {neg} invalid streams rejected.')
if __name__=='__main__':run()
