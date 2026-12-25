#!/usr/bin/env python3
"""Exercise the explicit DC-preview build of DecodeJxlNative, not the GUI."""
import argparse,pathlib,subprocess,tempfile,sys
import numpy as np
ROOT=pathlib.Path(__file__).resolve().parents[3];sys.path.insert(0,str(ROOT/'tests/jxl'))
import test_v56 as h

def main():
 ap=argparse.ArgumentParser();ap.add_argument('--sample',type=pathlib.Path);a=ap.parse_args()
 with tempfile.TemporaryDirectory() as td:
  t=pathlib.Path(td);x=np.arange(3840)[None,:];y=np.arange(2160)[:,None];R=np.broadcast_to(x*220//3840+15,(2160,3840));G=np.broadcast_to(y*220//2160+15,(2160,3840));B=(x//71+y//53)%2*70+90;pp=t/'generated.ppm';q=t/'generated.jxl';pp.write_bytes(b'P6\n3840 2160\n255\n'+np.stack([R,G,B],-1).astype(np.uint8).tobytes());subprocess.run(['cjxl',str(pp),str(q),'-e','7','-d','4','--epf=1','--modular=0','--group_order=0','--num_threads=2'],check=True,capture_output=True);z=q.read_bytes();base_asm=h.HARNESS_ASM;orig_c=h.HARNESS_C
  h.HARNESS_ASM=base_asm.replace('%include "jxl.inc"','%include "jxl_vardct_native.inc"\n%include "jxl.inc"');base=h.build_harness(td);refsmall=None
  if a.sample:refsmall,_=h.run_decode(base,td,a.sample.read_bytes(),outcap=256000,worksize=49<<20);assert refsmall and refsmall['ret']==1
  h.HARNESS_ASM=base_asm.replace('%include "jxl.inc"','%define JXL_DC_PREVIEW_EXPERIMENT 1\n%include "jxl_vardct_native.inc"\n%include "jxl.inc"')
  for w in (80,160,256):
   h.HARNESS_C=orig_c.replace('DecodeJxlNative(buf, len, 256, info)',f'DecodeJxlNative(buf, len, {w}, info)');exe=h.build_harness(td);hh=w*2160//3840
   for cap,work,expected in [(4<<20,16<<20,3),(4<<20,32<<20,1),(1024,32<<20,2)]:
    r,rc=h.run_decode(exe,td,z,outcap=cap,worksize=work);assert r and r['ret']==expected and r['srcw']==3840 and r['srch']==2160 and r['outw']==w and r['outh']==hh,(w,cap,work,r and r['ret']);
    if expected==3:assert r['workneed']==32<<20
    if expected==1:
     assert r['diag1']==0x4a584c44 and r['detail']==71+(80<<8);ref=subprocess.run(['ffmpeg','-v','error','-i',str(q),'-vf',f'scale={w}:{hh}:flags=area','-f','rawvideo','-pix_fmt','bgra','-'],capture_output=True,check=True).stdout;diff=np.abs(np.frombuffer(r['bgra'],np.uint8).astype(int)-np.frombuffer(ref,np.uint8).astype(int));assert diff.max()<=17
   if a.sample:
    r,_=h.run_decode(exe,td,a.sample.read_bytes(),outcap=256000,worksize=49<<20);assert r==refsmall
   print(f'actual wrapper {w}x{hh}, exact capacities, JXLD tag, baseline sample unchanged')
if __name__=='__main__':main()
