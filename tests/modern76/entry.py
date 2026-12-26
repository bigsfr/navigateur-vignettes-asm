from pathlib import Path
import tempfile,subprocess as S,sys,os
from PIL import Image
from exr import root,fixture,oracle
from dng import make,libraw_check
import io
with tempfile.TemporaryDirectory() as td:
 d=Path(td);o=d/'probe.o';cc=d/'probe-c.o'
 S.run([os.environ.get('NASM','nasm'),'-f','elf64','-I',str(root)+'/',str(root/'tests/profile/probe.asm'),'-o',str(o)],cwd=root,check=True)
 S.run(['cc','-O2','-pthread','-c',str(root/'tests/modern76/entry.c'),'-o',str(cc)],check=True)
 defs={l.split()[-1] for l in S.check_output(['nm','--defined-only',str(cc)],text=True).splitlines() if l.strip()}
 und={l.split()[-1] for l in S.check_output(['nm','-u',str(o)],text=True).splitlines() if l.strip()}
 (d/'s.c').write_text('#include <stdlib.h>\n#include <stdint.h>\n'+'\n'.join(f'__attribute__((ms_abi)) uintptr_t {n}(void){{abort();}}' for n in sorted(und-defs)))
 S.run(['cc','-O2','-pthread','-no-pie',str(cc),str(d/'s.c'),str(o),'-o',str(d/'run')],check=True)
 paths=[]
 for mode in ['RGB','L']:
  im=Image.frombytes(mode,(160,160),bytes((i//3+i//640+i%7)%251 for i in range(160*160*len(mode))))
  p=d/(mode+'.tif');im.save(p,compression='tiff_adobe_deflate');assert Image.open(p).tag_v2[259]==8
  Path(str(p)+'.bgra').write_bytes(im.convert('RGBA').tobytes('raw','BGRA'));paths.append(str(p))
 for mode in ['grayf32le','gbrpf32le']:
  for typ in ['half','float']:
   p=d/(mode+typ+'.exr');buf=fixture(mode,typ,160,160);p.write_bytes(buf);Path(str(p)+'.bgra').write_bytes(oracle(buf,mode,160,160));paths.append(str(p))
 for end in '<>':
  b,j=make(end,pw=160,ph=160);libraw_check(b,j);p=d/('II.dng' if end=='<' else 'MM.dng');p.write_bytes(b);Path(str(p)+'.bgra').write_bytes(Image.open(io.BytesIO(j)).convert('RGBA').tobytes('raw','BGRA'));paths.append(str(p))
 cache=d/'cache';cache.mkdir()
 S.run([str(d/'run'),str(cache),*paths],cwd=d,env=dict(os.environ,NAV_PROFILE='0'),check=True,timeout=60)
