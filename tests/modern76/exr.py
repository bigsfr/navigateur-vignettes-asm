"""FFmpeg independently encodes/decodes true scan-line OpenEXRs; no component is linked into the app."""
from pathlib import Path
import tempfile,subprocess as S,sys,struct as st,math,os
root=Path(__file__).resolve().parents[2]
def ff(args,buf):return S.run(['ffmpeg','-hide_banner','-loglevel','error','-threads','1']+args,input=buf,stdout=S.PIPE,check=True).stdout
def fixture(fmt,typ,w,h,comp='none'):
 vals=[-0.1,0.,0.0004,0.015625,0.042,0.125,0.25,0.5,0.75,0.875,1.0,2.0]
 n=w*h;planes=1 if fmt.startswith('gray') else 3
 raw=b''.join(st.pack('<f',vals[(i+i//w+5*p)%len(vals)]) for p in range(planes) for i in range(n))
 buf=ff(['-f','rawvideo','-pixel_format',fmt,'-video_size',f'{w}x{h}','-i','pipe:','-vf','setsar=1','-frames:v','1','-threads','1','-pix_fmt',fmt,'-c:v','exr','-compression',comp,'-format',typ,'-f','image2pipe','pipe:'],raw)
 return buf
def oracle(buf,fmt,w,h):
 with tempfile.NamedTemporaryFile(suffix='.exr') as image:
  image.write(buf);image.flush()
  raw=ff(['-i',image.name,'-frames:v','1','-pix_fmt',fmt,'-c:v','rawvideo','-threads','1','-f','rawvideo','pipe:'],buf)
 n=w*h;v=st.unpack('<%df'%(len(raw)//4),raw);gr=fmt.startswith('gray')
 def byte(x):
  x=max(0,min(1,x));return round(255*(12.92*x if x<=0.0031308 else 1.055*x**(1/2.4)-0.055))
 return b''.join(bytes([byte(v[i if gr else n+i]),byte(v[i]),byte(v[i if gr else 2*n+i]),255]) for i in range(n))
def run():
 with tempfile.TemporaryDirectory() as td:
  d=Path(td);harness=d/'h';S.run([os.environ.get('NASM','nasm'),'-f','elf64','tests/harness.asm','-o',str(d/'h.o')],cwd=root,check=True);S.run(['ld',str(d/'h.o'),'-o',str(harness)],check=True)
  def decode(data):
   (d/'f').write_bytes(data);S.run([str(harness),'x',str(d/'f'),str(d/'o'),'160'],check=True,timeout=10)
   out=(d/'o').read_bytes();return st.unpack('<8Q',out[:64]),out[64:]
  good=bad=0;worst=0
  for size in [(1,1),(161,31),(160,160)]:
   w,h=size
   for fmt in ['grayf32le','gbrpf32le']:
    for typ in ['half','float']:
     data=fixture(fmt,typ,w,h);hdr,out=decode(data);assert hdr[:4]==(1,w,h,w),(size,fmt,typ,hdr)
     exp=oracle(data,fmt,w,h);assert len(exp)==len(out)
     err=max(abs(a-b) for a,b in zip(out,exp));assert err<=1,(err,w,h,fmt,typ)
     good+=1;worst=max(err,worst)
     for b in [data[:7],data[:len(data)//2],data[:-1],data[:4]+st.pack('<I',0x202)+data[8:],fixture(fmt,typ,w,h,'zip1')]:
      assert decode(b)[0][0]!=1;bad+=1
  print(f'{good} true FFmpeg OpenEXR fixtures -> max sRGB8 pixel difference {worst}; {bad} unsupported/truncated rejected.')
if __name__=='__main__':run()
