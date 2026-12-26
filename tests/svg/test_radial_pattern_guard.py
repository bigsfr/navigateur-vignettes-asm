#!/usr/bin/env python3
"""Guard-page mutations of synthetic radial/pattern paint servers."""
import pathlib as P,random,subprocess as S,struct,tempfile
from test_radial_pattern import cases
R=P.Path(__file__).parent
rng=random.Random(6601)
with tempfile.TemporaryDirectory() as td:
 d=P.Path(td)
 S.run(['nasm','-f','elf64','harness_guard.asm','-o',str(d/'g.o')],cwd=R,check=True)
 S.run(['ld',str(d/'g.o'),'-o',str(d/'guard')],check=True)
 hist={}
 for i in range(240):
  data=bytearray(rng.choice(cases)[1].encode())
  if i%3==0:data=data[:rng.randrange(len(data)+1)]
  elif i%3==1:
   for _ in range(rng.randrange(1,12)):data[rng.randrange(len(data))]=rng.randrange(256)
  else:
   for _ in range(rng.randrange(1,8)):
    pos=rng.randrange(len(data)+1);data[pos:pos]=bytes([rng.randrange(256)])
  p=d/'sample.svg';p.write_bytes(data)
  q=S.run([str(d/'guard'),str(p),str(rng.choice((64,160,256))),str(i%2),str(4*1024*1024),str(32*1024*1024)],capture_output=True,timeout=5)
  assert q.returncode==0 and len(q.stdout)==128,(i,q.returncode,len(q.stdout))
  h=struct.unpack('<16q',q.stdout); assert h[0] in (0,1,2,3,4),h[0];hist[h[0]]=hist.get(h[0],0)+1
 assert hist.get(1,0)>0,hist
 print('240 targeted guard-page mutations: no crash',hist)
