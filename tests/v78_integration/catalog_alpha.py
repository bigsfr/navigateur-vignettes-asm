from pathlib import Path
import tempfile,subprocess as S,os,sys,struct
ROOT=Path(__file__).resolve().parents[2];sys.path.insert(0,str(ROOT/'tests'))
from test_otbdcx78 import otb,dcx
from test_amiga_glow import fixture as glow
def fixtures(d):
 def add(name,data,ref):
  p=d/name;p.write_bytes(data);Path(str(p)+'.bgra').write_bytes(ref);paths.append(str(p))
 paths=[]
 w=h=160
 pixels=[((x*13)%256,(y*11)%256,(x+3*y)%256,(x+y*5)%256) for y in range(h) for x in range(w)]
 ff=b'farbfeld'+struct.pack('>II',w,h)+b''.join(struct.pack('>4H',*(p*257 for p in v)) for v in pixels)
 add('alpha.ff',ff,b''.join(bytes([b,g,r,a]) for r,g,b,a in pixels))
 add('alpha.aai',struct.pack('<II',w,h)+b''.join(bytes([b,g,r,a]) for r,g,b,a in pixels),b''.join(bytes([b,g,r,255 if a>=254 else a]) for r,g,b,a in pixels))
 add('alpha.avs',struct.pack('>II',w,h)+b''.join(bytes([a,r,g,b]) for r,g,b,a in pixels),b''.join(bytes([b,g,r,a]) for r,g,b,a in pixels))
 add('rgb.mtv',f'{w} {h}\n'.encode()+b''.join(bytes([r,g,b]) for r,g,b,a in pixels),b''.join(bytes([b,g,r,255]) for r,g,b,a in pixels))
 add('mono.otb',*otb(w,h,False));add('multi.dcx',*dcx(w,h,3))
 add('palette.info',*glow(w,h,8,1,1,1,1))
 return paths
with tempfile.TemporaryDirectory() as td:
 d=Path(td);o=d/'probe.o';cc=d/'probe-c.o'
 S.run([os.environ.get('NASM','nasm'),'-f','elf64','-I',str(ROOT)+'/',str(ROOT/'tests/profile/probe.asm'),'-o',str(o)],cwd=ROOT,check=True)
 S.run(['cc','-O2','-pthread','-c',str(ROOT/'tests/v78_integration/catalog_alpha.c'),'-o',str(cc)],check=True)
 defs={l.split()[-1] for l in S.check_output(['nm','--defined-only',str(cc)],text=True).splitlines() if l.strip()}
 und={l.split()[-1] for l in S.check_output(['nm','-u',str(o)],text=True).splitlines() if l.strip()}
 (d/'s.c').write_text('#include <stdlib.h>\n#include <stdint.h>\n'+'\n'.join(f'__attribute__((ms_abi)) uintptr_t {n}(void){{abort();}}' for n in sorted(und-defs)))
 S.run(['cc','-O2','-pthread','-no-pie',str(cc),str(d/'s.c'),str(o),'-o',str(d/'run')],check=True)
 cache=d/'cache';cache.mkdir();S.run([str(d/'run'),str(cache),*fixtures(d)],cwd=d,env=dict(os.environ,NAV_PROFILE='0'),check=True,timeout=240)
