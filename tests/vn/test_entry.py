"""Full application DecodeThumb path with POSIX Win32 ABI shims, not GUI."""
import os,pathlib as P,subprocess as S,tempfile
from test import qnt,pms
from test_more import gga,ggs,vrs,pdt10,pdt11,rc8
from test_tlg import tlg5,chunk,tag
from test_hg import hg2,hg3,multihg
from test_g00 import rgb,indexed,tiled
from test_wip import wip
from test_drs import drs
from test_gal import gal
from test_lgf_vsp import lgf,vsp
from test_rct_crx import rct,crx
from test_lfg_wcg import lfg,wcg
ROOT=P.Path(__file__).resolve().parents[2]
with tempfile.TemporaryDirectory() as td:
 d=P.Path(td);o=d/'probe.o'
 S.run([os.environ.get('NASM','nasm'),'-f','elf64','-I',str(ROOT)+'/',str(ROOT/'tests/profile/probe.asm'),'-o',str(o)],cwd=ROOT,check=True)
 S.run(['cc','-O2','-pthread','-c',str(ROOT/'tests/vn/entry.c'),'-o',str(d/'probe-c.o')],check=True)
 defs={l.split()[-1] for l in S.check_output(['nm','--defined-only',str(d/'probe-c.o')],text=True).splitlines() if l.strip()}
 und={l.split()[-1] for l in S.check_output(['nm','-u',str(o)],text=True).splitlines() if l.strip()}
 (d/'stubs.c').write_text('#include <stdlib.h>\n#include <stdio.h>\n#include <stdint.h>\n'+'\n'.join(f'__attribute__((ms_abi)) uintptr_t {n}(void){{fprintf(stderr,"unexpected Win32 shim: {n}\\n");abort();}}' for n in sorted(und-defs)))
 S.run(['cc','-O2','-pthread','-no-pie',str(d/'probe-c.o'),str(d/'stubs.c'),str(o),'-o',str(d/'test')],check=True)
 paths=[]
 def add(name,pair):
  p=d/name;p.write_bytes(pair[0]);P.Path(str(p)+'.bgra').write_bytes(pair[1]);paths.append(str(p))
 for v in range(3):
  for a in (False,True):add(f'v{v}-{a}.qnt',qnt(160,160,v,a))
 raw=bytes([0,5,9,47])*6400
 add('palette.pms',pms(160,160,1,8,raw,raw))
 # RGB565 black, red, green, blue; alpha varied. escaped 0xf8/0xff literal bytes.
 import struct
 values=[0,0xf800,0x07e0,0x001f]*6400
 color=b''.join((b'\xf8' if v&255>=248 else b'')+struct.pack('<H',v) for v in values)
 a=bytes([255,0,128,255])*6400
 ap=b''.join((b'\xf8' if v>=248 else b'')+bytes([v]) for v in a)
 add('alpha.pms',pms(160,160,2,16,color,values,(ap,a)))
 add('literal.GGA',gga(160,160))
 add('literal.ggs',ggs(160,160))
 add('literal.vrs',vrs(160,160))
 add('rgb.pdt',pdt10(160,160))
 add('alpha.pdt',pdt10(160,160,alpha=bytes((i*29)%256 for i in range(160*160))))
 add('indexed.pdt',pdt11(160,160))
 add('literal.rc8',rc8(160,160))
 add('raw.TLG5',tlg5(160,160,3,4,0,'mixed')[:2])
 add('wrapped.tlg',tlg5(160,160,4,4,0,'mixed',True,chunk(b'tags',tag(b'mode',b'alpha')))[:2])
 add('opaque.tlg',tlg5(160,160,4,4,0,'mixed',True,chunk(b'tags',tag(b'mode',b'opaque')),True)[:2])
 add('old.hg2',hg2(160,160,4,0x10)[:2])
 add('modern.hg2',hg2(160,160,3,0x25)[:2])
 add('rgba.hg3',hg3(160,160,4,meta=True)[:2])
 add('tiles.g00',tiled(160,160,4))
 add('rgb.g00',rgb(160,160))
 add('indexed.G00',indexed(160,160))
 wf=[wip(160,160,8),wip(3,3,8)]
 add('album.wip',(b'WIPF'+struct.pack('<HH',2,8)+b''.join(f[0][8:32] for f in wf)+b''.join(f[0][32:] for f in wf),wf[0][1]))
 add('album.hg3',multihg(hg3(160,160,4,meta=True),hg3(4,4,3))[:2])
 for typ,ext in enumerate(('drg','ggd','dgd')):add('plain.'+ext,drs(160,160,typ))
 add('one-layer.gal',gal(160,160))
 image=(ROOT/'tests/vn/fixtures/krt-160.tlg6').read_bytes()
 add('krt.tlg6',(image,b''.join(bytes([x^y])*4 for y in range(160) for x in range(160))))
 add('rgb.wip',wip(160,160,24))
 add('indexed.WI0',wip(160,160,8))
 add('mask.msk',wip(160,160,8))
 add('will.mos',wip(160,160,24))
 add('leaf.LGF',lgf(160,160,9))
 add('leaf24.lgf',lgf(160,160,24))
 add('leaf32.lgf',lgf(160,160,32))
 add('alice.vsp',vsp(160,160))
 add('majiro.rct',rct(160,160,1))
 add('circus24.crx',crx(160,160,0,1,16,[0 if y==0 else y%4 for y in range(160)]))
 add('circus32.crx',crx(160,160,1,0,0,[0 if y==0 else y%4 for y in range(160)]))
 add('circus-palette.crx',crx(160,160,17))
 add('leaf1.lfg',lfg(160,160,1,3))
 add('leaf0.lfg',lfg(160,160,0,255))
 add('liar.wcg',wcg(160,160))
 cache=d/'cache';cache.mkdir()
 S.run([str(d/'test'),str(cache),*paths],cwd=d,env=dict(os.environ,NAV_PROFILE='0'),check=True,timeout=120)
