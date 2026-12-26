"""V83 cross-lot concurrency test; synthetic fixtures, no physical Windows GUI test."""
from pathlib import Path
import tempfile,subprocess as S,os,sys,random
from PIL import Image
ROOT=Path(__file__).resolve().parents[2]
for p in ['tests','tests/vn','tests/fax77','tests/texture78']:
 sys.path.insert(0,str(ROOT/p))
import test_apple_apf as apf
import test_layerzip as layer
import test_symbos_sgx as sgx
import test_atari77_extra as atari
from test_g00 import tiled
from test_fax import fixture as fax
from sff import sff
from mips import ktx1,ktx2,levels
from test_otbdcx78 import otb,dcx
from test_amiga_glow import fixture as glow
from test_amiga_newicon import fixture as newicon
from test_amiga_hame import fixture as hame
from test_amiga_hame_lace import fixture as hamelace
from test_pc98_v78 import fixtures as pc98
from test_floatfits78 import pfm,fl32,fits
from bc7_block import make_any,dds
from texture_bc import dims,block,pack_container
import struct
def fixtures(d):
 def add(name,data): (d/name).write_bytes(data)
 for i,(h,w) in enumerate([(31,320),(200,320)]):add(f'a{i}.apf',apf.make(h)[0])
 for ext,m in [('ora','image/openraster'),('kra','application/x-krita')]:add('alpha.'+ext,layer.fixture(m,160,160)[0])
 for k,w,h in [(0,19,17),(2,31,17)]:add(f'c{k}.sgx',sgx.part(k,w,h,4)[0])
 for i,(ext,ctx,data,w,h,ref) in enumerate(atari.fixtures()):add(f'at{i}.{ext}',data)
 add('regions.g00',tiled(160,160,4)[0])
 add('sff.sff',sff(160,160,'stripe',True)[0])
 for i,(c,t) in enumerate([('tiff_ccitt',0),('group3',5),('group4',0)]):add(f'fax{i}.tif',fax(160,160,'lines',c,t,2)[0])
 rng=random.Random(78)
 add('commodore.hbm',b'\0\x20'+rng.randbytes(8000))
 add('apple.dhr',rng.randbytes(16384))
 add('apple.sh3',rng.randbytes(38400))
 shr=bytearray(rng.randbytes(32768));shr[32000:32200]=bytes(i%16 for i in range(200));add('apple.shr',shr)
 add('image.otb',otb(63,47,True)[0]);add('multi.dcx',dcx(160,160,2)[0])
 add('glow.info',glow(48,48,8,1,1,True)[0])
 add('raw.ff',b'farbfeld'+struct.pack('>II',160,160)+rng.randbytes(8*160*160))
 add('raw.aai',struct.pack('<II',160,160)+rng.randbytes(4*160*160))
 im=levels(512,256,5);add('mip.ktx',ktx1(im,'RGBA'));add('mip.ktx2',ktx2(im,'RGBA'))
 # V79 cross-lot additions. Small authentic artificial input, no art.
 seen=set()
 for ext,mode,src,ref,w,h in pc98():
  if ext not in seen:add('legacy.'+ext,src);seen.add(ext)
 add('newicon.info',newicon(71,61,16,1,1,True)[0])
 add('hame.ilbm',hame(0x14,2,1)[0])
 add('hamelace.ilbm',hamelace(0x18,2,1)[0])
 add('float.pfm',pfm(160,160,3,True)[0])
 add('float.fl32',fl32(160,160,4)[0])
 add('astro.fits',fits(160,160,16,True)[0])
 add('bc7.dds',dds(160,160,b''.join(make_any(i%8) for i in range(40*40))))
 gs=dims(256,128,4)
 for ver,ext,kind in [(2,'ktx2',7),(3,'pvr',3)]:
  payload=[b''.join(block(kind,i) for i in range(((w+3)//4)*((h+3)//4))) for w,h in gs]
  add(f'bc{kind}.{ext}',pack_container(ver,kind,0,gs,payload))
 # V83 fixtures: new routes and all optimized decoders.
 from test_sc6_v83 import fixture as screen
 from test_kaguya_ap83 import fixture as kaguya
 for n in (24576,27136,0x76a0,32768):add(f'v83-{n}.sc6',screen(n)[0])
 for bpp in (24,32):
  for w,h in ((1,1),(3,7),(27,19),(512,256)):add(f'v83-{w}x{h}-{bpp}.cgw',kaguya(w,h,bpp)[0])
 for w,h in ((257,255),(1920,1080)):
  im=Image.frombytes('RGB',(w,h),bytes((p//3+p%7)%251 for p in range(w*h*3)))
  im.save(d/f'v83-{w}-lossless.webp',lossless=True)
  im.save(d/f'v83-{w}-lossy.webp',quality=80)
  im.save(d/f'v83-{w}-lzw.tif',compression='tiff_lzw')
 add('v83-mode6.dds',dds(160,160,b''.join(make_any(6) for i in range(40*40))))
 # Bounded contemporary files; several larger images require distinct lane buffers.
 for i in range(12):
  w,h=1024,768
  b=bytes((p//3+p%7+i)%251 for p in range(w*h*3))
  im=Image.frombytes('RGB',(w,h),b);ext=['jpg','png','tif'][i%3]
  im.save(d/f'modern{i}.{ext}',**({'compression':'tiff_adobe_deflate'} if ext=='tif' else {}))
with tempfile.TemporaryDirectory() as td:
 d=Path(td);o=d/'probe.o';cc=d/'probe-c.o'
 S.run([os.environ.get('NASM','nasm'),'-f','elf64','-I',str(ROOT)+'/',str(ROOT/'tests/profile/probe.asm'),'-o',str(o)],cwd=ROOT,check=True)
 S.run(['cc','-O2','-pthread','-c',str(ROOT/'tests/v76_integration/memory.c'),'-o',str(cc)],check=True)
 defs={l.split()[-1] for l in S.check_output(['nm','--defined-only',str(cc)],text=True).splitlines() if l.strip()}
 und={l.split()[-1] for l in S.check_output(['nm','-u',str(o)],text=True).splitlines() if l.strip()}
 (d/'s.c').write_text('#include <stdlib.h>\n#include <stdint.h>\n'+'\n'.join(f'__attribute__((ms_abi)) uintptr_t {n}(void){{abort();}}' for n in sorted(und-defs)))
 S.run(['cc','-O2','-pthread','-no-pie',str(cc),str(d/'s.c'),str(o),'-o',str(d/'run')],check=True)
 f=d/'images';f.mkdir();fixtures(f)
 paths=sorted(f.iterdir())
 for w in [4,6,12]:
  cache=d/f'cache-{w}';cache.mkdir()
  S.run([str(d/'run'),str(cache),str(w),*map(str,paths)],cwd=d,env=dict(os.environ,NAV_PROFILE='0'),check=True,timeout=240)
