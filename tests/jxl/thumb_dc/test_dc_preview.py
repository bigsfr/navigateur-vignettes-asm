#!/usr/bin/env python3
"""4K synthetic reduced-DC preview; quantitative, not a full-image decoder."""
import argparse,pathlib,subprocess,tempfile,time,random,statistics
import numpy as np
ROOT=pathlib.Path(__file__).resolve().parents[3]
def run(cmd,**kw):return subprocess.run(cmd,check=True,capture_output=True,**kw).stdout

def main():
 ap=argparse.ArgumentParser();ap.add_argument('--sample',type=pathlib.Path);ap.add_argument('--text1080',action='store_true');args=ap.parse_args()
 with tempfile.TemporaryDirectory() as td:
  t=pathlib.Path(td);d=ROOT/'tests/jxl/thumb_dc';o=t/'probe.o';e=t/'probe';run(['nasm','-f','elf64','-I',str(ROOT)+'/',str(d/'probe.asm'),'-o',str(o)]);run(['nasm','-f','win64','-I',str(ROOT)+'/',str(d/'probe.asm'),'-o',str(t/'probe.obj')]);run(['cc','-O2',str(d/'probe.c'),str(o),'-o',str(e)])
  refine_obj=t/'refinement.o';refine=t/'refinement';run(['nasm','-f','elf64','-I',str(ROOT)+'/',str(d/'refinement_probe.asm'),'-o',str(refine_obj)]);run(['cc','-O2',str(d/'refinement_probe.c'),str(refine_obj),'-o',str(refine)])
  x=np.arange(3840)[None,:];y=np.arange(2160)[:,None];first=None
  for pattern in range(2):
   if not pattern: R=np.broadcast_to(x*220//3840+15,(2160,3840));G=np.broadcast_to(y*220//2160+15,(2160,3840));B=(x//71+y//53)%2*70+90
   else:R=np.where((x//127+y//89)%2,230,25);G=np.where((x//7+y//11)%2,50,195);B=np.clip(100+65*np.sin(x/47)+65*np.cos(y/31),0,255)
   pp=t/f'pattern{pattern}.ppm';pp.write_bytes(b'P6\n3840 2160\n255\n'+np.stack([R,G,B],-1).astype(np.uint8).tobytes())
   for distance in (4,8):
    p=t/f'fixture{pattern}-{distance}.jxl';run(['cjxl',str(pp),str(p),'-e','7','-d',str(distance),'--epf=1','--modular=0','--group_order='+str(pattern),'--num_threads=2']);first=first or p
    if (pattern,distance) in ((0,4),(1,8)):
     r=subprocess.run([str(refine),str(p)],capture_output=True,timeout=4);assert r.returncode in (0,1);lines=r.stderr.decode().splitlines();assert sum('meta pairs=' in l and 'pairs=0 ' not in l for l in lines)==4;print('AC refinement syntax only:',lines[-1])
    for w in (80,160,256):
     h=w*2160//3840;start=time.perf_counter();q=subprocess.run([str(e),str(p),str(w)],capture_output=True,check=True,timeout=4);elapsed=(time.perf_counter()-start)*1000
     start=time.perf_counter();ref=run(['ffmpeg','-v','error','-i',str(p),'-vf',f'scale={w}:{h}:flags=area','-f','rawvideo','-pix_fmt','bgra','-']);rt=(time.perf_counter()-start)*1000
     assert len(q.stdout)==len(ref)==4*w*h
     a=np.frombuffer(q.stdout,np.uint8).reshape(-1,4).astype(float);b=np.frombuffer(ref,np.uint8).reshape(-1,4).astype(float);assert (a[:,3]==255).all();diff=abs(a[:,:3]-b[:,:3]);psnr=10*np.log10(255**2/(diff**2).mean());print(f'{pattern}/{distance} {w}x{h} MAE={diff.mean():.3f} max={diff.max():.0f} PSNR={psnr:.2f} preview={elapsed:.1f} ms reference={rt:.1f} ms');assert psnr>(40 if not pattern else 28)
  for wc,oc,expected in [(0,0,3),(5<<20,256*256*4,3),(32<<20,1,2),(32<<20,256*144*4,1)]:
   q=subprocess.run([str(e),str(first),'256',str(wc),str(oc)],capture_output=True,timeout=4);assert q.returncode==(0 if expected==1 else 1);assert q.stderr.startswith(f'rc={expected} '.encode())
  print('4 guarded capacity checks')
  b=first.read_bytes();p=t/'malformed.jxl';rng=random.Random(44);n=0
  for i in range(80):
   if i<40:c=b[:len(b)*i//40]
   else:c=bytearray(b);c[rng.randrange(len(c))]^=1<<rng.randrange(8)
   p.write_bytes(c);q=subprocess.run([str(e),str(p),'160'],capture_output=True,timeout=4);assert q.returncode in (0,1),(i,q.returncode); n+=q.returncode==0
  print(f'80 guarded truncation/mutation checks, {n} previews (AC intentionally not validated), no output on refusal')
  if args.text1080:
   from PIL import Image,ImageDraw,ImageFont
   im=Image.new('RGB',(1920,1080),'white');draw=ImageDraw.Draw(im);font=ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf',38)
   for i in range(18):draw.text((20,15+58*i),f'JXL TEST 0123456789  ligne {i:02} — ABCDEF',fill='black',font=font)
   for i in range(0,1000,30):draw.line([(920,i),(1880,i+160)],fill=(20,40,130),width=3)
   pp=t/'text1080.ppm';im.save(pp)
   for distance in (4,8):
    p=t/f'text1080-{distance}.jxl';run(['cjxl',str(pp),str(p),'-e','7','-d',str(distance),'--epf=1','--modular=0','--group_order=0','--patches=0','--noise=0','--num_threads=2']);q=subprocess.run([str(e),str(p),'160'],capture_output=True,check=True,timeout=4);ref=run(['ffmpeg','-v','error','-i',str(p),'-vf','scale=160:90:flags=area','-f','rawvideo','-pix_fmt','bgra','-']);a=np.frombuffer(q.stdout,np.uint8).reshape(-1,4).astype(float);b=np.frombuffer(ref,np.uint8).reshape(-1,4).astype(float);diff=abs(a[:,:3]-b[:,:3]);print(f'1080p text/{distance} 160x90 MAE={diff.mean():.3f} max={diff.max():.0f} PSNR={10*np.log10(255**2/(diff**2).mean()):.2f}');q=subprocess.run([str(e),str(p),'256'],capture_output=True,timeout=4);assert q.returncode==1 and q.stderr.startswith(b'rc=4 ')
   print('1080p 256x144 refused: DC grid 240x135 would be upscaled')
  if args.sample:
   q=subprocess.run([str(e),str(args.sample),'80'],capture_output=True);assert q.returncode==1;print('small sample not eligible for DC-only preview')
if __name__=='__main__':main()
