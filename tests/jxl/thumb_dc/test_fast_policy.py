#!/usr/bin/env python3
"""Actual NASM wrapper + job/key policy, no Windows GUI claim."""
import pathlib as p, subprocess as s, tempfile, argparse, sys, struct, random
import numpy as np
ROOT=p.Path(__file__).resolve().parents[3]
sys.path.insert(0,str(ROOT/'tests/jxl'))
import test_v56 as h
def run(c,**kw):return s.run(c,check=True,capture_output=True,**kw).stdout
def main():
 ap=argparse.ArgumentParser();ap.add_argument('--fixtures',type=p.Path,help='optional directory containing named synthetic 4K/1080p fixtures; otherwise generated');ap.add_argument('--sample',type=p.Path);a=ap.parse_args()
 with tempfile.TemporaryDirectory() as td,tempfile.TemporaryDirectory() as bd:
  t=p.Path(td);b=p.Path(bd);main=(ROOT/'main.asm').read_text();assert '%define JXL_DC_PREVIEW_EXPERIMENT 1 ; default for thumbnails only' in main
  if not a.fixtures:
   a.fixtures=t
   x=np.arange(3840)[None,:];y=np.arange(2160)[:,None]
   grad=(np.broadcast_to(x*220//3840+15,(2160,3840)),np.broadcast_to(y*220//2160+15,(2160,3840)),(x//71+y//53)%2*70+90)
   detail=(np.where((x//127+y//89)%2,230,25),np.where((x//7+y//11)%2,50,195),np.clip(100+65*np.sin(x/47)+65*np.cos(y/31),0,255))
   for name,rgb,order in [('synthetic-4k-e7-d4.jxl',grad,0),('synthetic-detail-4k-d4.jxl',detail,1)]:
    pp=t/'fixture.ppm';pp.write_bytes(b'P6\n3840 2160\n255\n'+np.stack(rgb,-1).astype(np.uint8).tobytes());run(['cjxl',str(pp),str(t/name),'-e','7','-d','4','--epf=1','--modular=0','--group_order='+str(order),'--num_threads=2'])
   from PIL import Image,ImageDraw,ImageFont
   im=Image.new('RGB',(1920,1080),'white');draw=ImageDraw.Draw(im);font=ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf',38)
   for i in range(18):draw.text((20,15+58*i),f'JXL TEST 0123456789  ligne {i:02} — ABCDEF',fill='black',font=font)
   for i in range(0,1000,30):draw.line([(920,i),(1880,i+160)],fill=(20,40,130),width=3)
   pp=t/'text.ppm';im.save(pp);run(['cjxl',str(pp),str(t/'synthetic-text-1080-nopatches-d4.jxl'),'-e','7','-d','4','--epf=1','--modular=0','--group_order=0','--patches=0','--noise=0','--num_threads=2'])
  # Compile exactly CacheKey from main.asm and the same job-policy include.
  k=main[main.index('CacheKey:'):main.index('; CachePathKey(')]
  asm='BITS 64\ndefault rel\n%define E_PATH 32\n%define E_SIZE 16\n%define E_JOB_SIZE 292\n%define E_JOB_GEN 296\nsection .text\nglobal CacheKey,ThumbJobMatches,ThumbJobCacheable\n%include "thumb_job.inc"\n'+k+'section .note.GNU-stack noalloc noexec nowrite progbits\n'
  (t/'job.asm').write_text(asm)
  (t/'job.c').write_text(r'''
#include <stdint.h>
#include <string.h>
#include <assert.h>
#include <stdio.h>
#define MS __attribute__((ms_abi))
extern MS uint64_t CacheKey(void*);
extern MS int ThumbJobMatches(void*,uint32_t,uint32_t);
extern MS int ThumbJobCacheable(void*);
static void put(uint8_t *e,int o,uint32_t x){memcpy(e+o,&x,4);}
int main(){uint8_t e[384]={0};strcpy((char*)e+32,"C:\\test\\synthetic.jxl");put(e,16,156691);put(e,24,12345);put(e,292,160);put(e,296,7);
assert(ThumbJobMatches(e,7,160));uint64_t old=CacheKey(e);
assert(!ThumbJobMatches(e,7,256));assert(!ThumbJobMatches(e,8,160));assert(CacheKey(e)==old);
put(e,376,0x4a584c44);assert(!ThumbJobCacheable(e));assert(CacheKey(e)==old);
put(e,292,256);put(e,296,8);assert(ThumbJobMatches(e,8,256));assert(CacheKey(e)!=old);assert(!ThumbJobCacheable(e));
put(e,376,0);assert(ThumbJobCacheable(e));put(e,292,160);put(e,296,9);assert(ThumbJobMatches(e,9,160));assert(CacheKey(e)==old);
puts("actual NASM key + job policy: zoom, stale generation, preview refusal, reopening same size");}
''')
  run(['nasm','-f','elf64','-I',str(ROOT)+'/',str(t/'job.asm'),'-o',str(t/'job.o')])
  run(['cc','-O2',str(t/'job.c'),str(t/'job.o'),'-o',str(t/'job')]);print(run([str(t/'job')]).decode().strip())
  # Confirm actual call sites use policy inputs, not merely a parallel model.
  for fn in ('CacheLoad:','CacheStore:'):
   part=main[main.index(fn):];assert 'call ThumbJobCurrent' in part[:650]
  assert 'call ThumbJobCacheable' in main[main.index('CacheStore:'):main.index('CacheStore:')+650]
  assert 'mov eax,[r9+E_JOB_SIZE]' in main and 'mov r8d,[r8+E_JOB_SIZE]' in main
  assert 'cmp eax,[rcx+E_JOB_SIZE]' in main and 'cmp dword [rax+16],RENDER_VERSION' in main
  assert 'call StartZoomScan\n.zdone:' in main and 'call ThumbZoomCanReuse' in main and 'call ThumbJobCurrent\n    test eax,eax\n    jz .stalejob' in main
  assert 'szJxlDCBadge' in main and 'szJxlZoomRefusal' in main and 'cmp dword [rcx+376],0x4a584c44' in main
  # Full PR11 baseline with no reduced route.
  h.HARNESS_ASM=h.HARNESS_ASM.replace('%include "jxl.inc"','%include "jxl_vardct_native.inc"\n%include "jxl.inc"');base=h.build_harness(bd)
  h.HARNESS_ASM=h.HARNESS_ASM.replace('%include "jxl_vardct_native.inc"','%define JXL_DC_PREVIEW_EXPERIMENT 1\n%include "jxl_vardct_native.inc"')
  h.HARNESS_C=h.HARNESS_C.replace('DecodeJxlNative(buf, len, 256, info)','DecodeJxlNative(buf, len, argc>5?atoi(argv[5]):256, info)')
  exe=h.build_harness(td)
  def decode(z,w,outcap=4<<20,work=32<<20):
   (t/'in.jxl').write_bytes(z);run([exe,str(t/'in.jxl'),str(t/'out.bin'),str(outcap),str(work),str(w)])
   d=(t/'out.bin').read_bytes();u=lambda i:struct.unpack_from('<I',d,8+i)[0]
   return struct.unpack_from('<q',d)[0],u(0),u(4),u(8),u(12),u(96),u(64),struct.unpack_from('<Q',d,64)[0],d[136:]
  for fn,nw,nh in [('synthetic-4k-e7-d4.jxl',3840,2160),('synthetic-detail-4k-d4.jxl',3840,2160),('synthetic-text-1080-nopatches-d4.jxl',1920,1080)]:
   path=a.fixtures/fn;z=path.read_bytes()
   for w in (64,80,160,256):
    r=decode(z,w);hh=w*nh//nw
    if w*8>nw:
     assert r[0]==4 and r[6]==71+(79<<8) and not r[-1];print(f'{fn} {w}: explicit grid refusal without raster grow');continue
    assert r[:6]==(1,nw,nh,w,hh,0x4a584c44) and len(r[-1])==w*hh*4,(fn,w,r[:-1])
    ref=run(['ffmpeg','-v','error','-i',str(path),'-vf',f'scale={w}:{hh}:flags=area','-f','rawvideo','-pix_fmt','bgra','-'])
    d=np.abs(np.frombuffer(r[-1],np.uint8).reshape(-1,4).astype(float)[:,:3]-np.frombuffer(ref,np.uint8).reshape(-1,4).astype(float)[:,:3])
    print(f'{fn} {w}x{hh} JXLD MAE {d.mean():.3f} PSNR {10*np.log10(255**2/(d**2).mean()):.2f}')
    assert (decode(z,w,work=16<<20)[0],decode(z,w,outcap=1)[0])==(3,2)
  if a.sample:
   z=a.sample.read_bytes();r,_=h.run_decode(base,bd,z,outcap=256000,worksize=49<<20);q,_=h.run_decode(exe,td,z,outcap=256000,worksize=49<<20);assert r==q and q['ret']==1 and q['diag1']!=0x4a584c44;print('private small sample identical to full baseline')
  n=0
  for w,hh in [(1,1),(8,8),(17,13),(64,48),(320,200)]:
   for fmt in ('gray','rgb24'):
    c=1 if fmt=='gray' else 3;path=t/'mod.jxl';run(['ffmpeg','-v','error','-y','-f','rawvideo','-pix_fmt',fmt,'-s',f'{w}x{hh}','-i','-','-frames:v','1','-c:v','libjxl','-distance','0','-modular','1',str(path)],input=np.arange(w*hh*c,dtype=np.uint8).tobytes());z=path.read_bytes()
    r,_=h.run_decode(base,bd,z,outcap=w*hh*4,worksize=64<<20);q,_=h.run_decode(exe,td,z,outcap=w*hh*4,worksize=64<<20);assert r==q and q;n+=1
  print(f'{n}/10 baseline Modular 8-bit unchanged')
if __name__=='__main__':main()
