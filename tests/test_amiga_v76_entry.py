"""Full application DecodeThumb path with POSIX Win32 ABI shims, not GUI."""
import os,pathlib as P,subprocess as S,tempfile
from test_ilbm24 import fixture
from test_retro_amiga import ilbm_file, expected
from test_ilbm_linepalette import fixture as line
from test_ilbm_pchg import fixture as pchg
ROOT=P.Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as td:
 d=P.Path(td);o=d/'probe.o'
 S.run([os.environ.get('NASM','nasm'),'-f','elf64','-I',str(ROOT)+'/',str(ROOT/'tests/profile/probe.asm'),'-o',str(o)],cwd=ROOT,check=True)
 S.run(['cc','-O2','-pthread','-c',str(ROOT/'tests/retro_amiga/entry-amiga.c'),'-o',str(d/'probe-c.o')],check=True)
 defs={l.split()[-1] for l in S.check_output(['nm','--defined-only',str(d/'probe-c.o')],text=True).splitlines() if l.strip()}
 und={l.split()[-1] for l in S.check_output(['nm','-u',str(o)],text=True).splitlines() if l.strip()}
 (d/'stubs.c').write_text('#include <stdlib.h>\n#include <stdio.h>\n#include <stdint.h>\n'+'\n'.join(f'__attribute__((ms_abi)) uintptr_t {n}(void){{fprintf(stderr,"unexpected Win32 shim: {n}\\n");abort();}}' for n in sorted(und-defs)))
 S.run(['cc','-O2','-pthread','-no-pie',str(d/'probe-c.o'),str(d/'stubs.c'),str(o),'-o',str(d/'test')],check=True)
 paths=[]
 def add(name,pair):
  p=d/name;p.write_bytes(pair[0]);P.Path(str(p)+'.bgra').write_bytes(pair[1]);paths.append(str(p))
 from test_ilbm32 import fixture as rgba32
 from test_amiga_deep import image
 from test_amiga_icon import fixture as icon
 from test_ilbm_pchg_huffman import compress
 import struct
 for c in (0,1):
  add('rgba'+str(c)+'.ilbm',rgba32(160,160,c))
  for ext,order in [('deep',(1,2,3,4)),('iff',(3,2,1))]:
   mk,p,ref=image(order,c);add('draw'+str(c)+'.'+ext,(mk(p),ref))
 for rev in (0,1):
  add('classic'+str(rev)+'.info',icon(160,160,rev,2,rev))
 for k in (1,2):
  dat,ref=pchg(k);off=dat.index(b'PCHG');size=int.from_bytes(dat[off+4:off+8],'big')
  hdr=dat[off+8:off+28];from test_retro_amiga import chunk
  cp=chunk(b'PCHG',b'\x00\x01'+hdr[2:]+compress(dat[off+28:off+8+size]));body=dat[8:off]+cp+dat[off+8+size+(size&1):]
  add('changes'+str(k)+'.iff',(b'FORM'+struct.pack('>I',len(body))+body,ref))
 cache=d/'cache';cache.mkdir()
 S.run([str(d/'test'),str(cache),*paths],cwd=d,env=dict(os.environ,NAV_PROFILE='0'),check=True,timeout=120)
