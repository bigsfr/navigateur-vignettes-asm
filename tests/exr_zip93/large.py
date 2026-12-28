#!/usr/bin/env python3
"""Large synthetic OpenEXR with genuine FFmpeg encodes; report budget limits.
No external pixel content; compare V93 ZIP to V92 raw when raw file <=64MiB.
"""
from pathlib import Path as P
import os,subprocess as S,sys,tempfile,struct,hashlib,time
import numpy as np
R=P(__file__).resolve().parents[2];B=P(sys.argv[1]).resolve();H=P(__file__).resolve().parent;nasm=os.environ.get('NASM','nasm')
with tempfile.TemporaryDirectory(prefix='exr93-large-') as name:
 d=P(name)
 def build(base,path):
  obj=path.with_suffix('.o');S.run([nasm,'-f','elf64','-I',str(base)+'/',str(H/'guard.asm'),'-o',str(obj)],cwd=base,check=True);S.run(['cc','-O2','-Wall','-Wextra','-Werror','-no-pie',str(H/'guard.c'),str(obj),'-o',str(path)],check=True)
 old=d/'v92';new=d/'v93';build(B,old);build(R,new)
 def enc(path,w,h,typ,comp,source):
  S.run(['ffmpeg','-hide_banner','-loglevel','error','-y','-threads','1','-f','rawvideo','-pixel_format','gbrpf32le','-video_size',f'{w}x{h}','-i',str(source),'-vf','setsar=1','-frames:v','1','-threads','1','-pix_fmt','gbrpf32le','-c:v','exr','-compression',comp,'-format',typ,'-f','image2',str(path)],check=True)
 def decode(path,exe):
  out=d/'result.bin';t=time.monotonic();S.run([str(exe),str(path),str(out),str(64*1024*1024),str(16*1024*1024),'0'],check=True,timeout=20);elapsed=(time.monotonic()-t)*1000;b=out.read_bytes();hdr=struct.unpack('<8Q',b[:64]);return hdr,hashlib.sha256(b[64:]).hexdigest(),elapsed
 for w,h in ((1920,1080),(3840,2160)):
  x=np.arange(w)[None,:];y=np.arange(h)[:,None];source=d/'rgb.raw'
  with source.open('wb') as f:
   for i in range(3):
    z=((x//4+y//3+i*73)%1024).astype(np.float32)/1023;f.write(z.astype('<f4').tobytes())
  for typ in ('half','float'):
   ref=d/'uncompressed.exr';z=d/'compressed.exr';enc(z,w,h,typ,'zip16',source);sample=2 if typ=='half' else 4;ph=None
   if w*h*sample*3+1000000<64*1024*1024:
    enc(ref,w,h,typ,'none',source);ph,pdigest,tm=decode(ref,old);assert ph[:5]==(1,w,h,w,h);print(w,h,typ,'V92 plain bytes',ref.stat().st_size,'mono ms',round(tm,2),flush=True)
   hh,digest,tm=decode(z,new);print(w,h,typ,'ZIP bytes',z.stat().st_size,'rc',hh[0],'detail',hh[6],'workNeed',hh[5],'mono ms',round(tm,2),'budget',hh[7],flush=True)
   if hh[0]==1:
    assert hh[1:5]==(w,h,w,h)
    if ph:assert digest==pdigest
    # Independent linear-light -> 8-bit sRGB oracle, including 4K FLOAT
    # where a complete raw EXR would exceed the application's file limit.
    raw=np.memmap(source,dtype='<f4',mode='r',shape=(3,h,w));render=np.memmap(d/'result.bin',dtype=np.uint8,mode='r',offset=64,shape=(h,w,4));worst=0
    for top in range(0,h,128):
     end=min(h,top+128)
     for c,plane in enumerate((1,0,2)):
      x=np.asarray(raw[plane,top:end,:],dtype=np.float64)
      if typ=='half':x=x.astype(np.float16).astype(np.float64)
      expected=np.rint(255*np.where(x<=0.0031308,12.92*x,1.055*np.power(x,1/2.4)-0.055)).astype(np.int16)
      worst=max(worst,int(np.max(np.abs(render[top:end,:,c].astype(np.int16)-expected))))
     assert np.all(render[top:end,:,3]==255)
    assert worst<=1,(w,h,typ,worst);print('  independent full raster sRGB max error',worst,flush=True);del raw,render
   else:assert hh[0]==0 and hh[6]==33,hh
   for p in (ref,z):
    if p.exists():p.unlink()
 print('Large EXR: success/cap/budget explicitly reported, successful comparisons exact vs V92 plain where available.')
