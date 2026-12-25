#!/usr/bin/env python3
"""Bit-exact AVX2 subtract-green kernel and complete VP8L comparison."""
import pathlib as P, tempfile, subprocess as S, re, statistics, struct, random, sys
import numpy as np
from PIL import Image
ROOT=P.Path(__file__).resolve().parents[2]
def run(c,**kw):return S.run(c,check=True,capture_output=True,**kw).stdout
with tempfile.TemporaryDirectory() as td:
 t=P.Path(td);old=run(['git','-C',str(ROOT),'show','29871011326a8f6fe97538191825a7d6221f7f2d:webp.inc']).decode();new=(ROOT/'webp.inc').read_text()
 # Isolate exact old scalar loop with renamed registers preserving Win64 ABI.
 a=old[old.index('.sgloop:'):old.index('    ; ---------- cross-color',old.index('.sgloop:'))]; a=a.replace('jae .tloop','jae .done'); asm='BITS 64\ndefault rel\nsection .data\n'+new[new.index('wl_subgreen_shuffle:'):new.index('section .text',new.index('wl_subgreen_shuffle:'))]+ '\nsection .text\nglobal WlInverseSubtractGreen,Scalar\n'+new[new.index('WlInverseSubtractGreen:'):new.index('; WlInverseTransforms ->')]+'''\nScalar:\n push r13\n push r14\n push rsi\n mov rsi,rcx\n mov r13,rdx\n xor r14d,r14d\n'''+a+'''\n.done:\n pop rsi\n pop r14\n pop r13\n ret\nsection .note.GNU-stack noalloc noexec nowrite progbits\n'''
 (t/'sg.asm').write_text(asm);run(['nasm','-f','elf64',str(t/'sg.asm'),'-o',str(t/'sg.o')]);run(['nasm','-f','win64',str(t/'sg.asm'),'-o',str(t/'sg.obj')]);run(['cc','-O2',str(ROOT/'tests/webp/subgreen_probe.c'),str(t/'sg.o'),'-o',str(t/'sg')]);print(run([str(t/'sg')]).decode().strip())
 # Compile complete before/after wrappers, including unchanged VP8 decoder.
 for name,src in [('old',old),('new',new)]:
  (t/f'{name}.inc').write_text(src);(t/f'{name}.asm').write_text(f'BITS 64\ndefault rel\nglobal DecodeWebpNative\n%include "{name}.inc"\n%include "vp8.inc"\nsection .note.GNU-stack noalloc noexec nowrite progbits\n');run(['nasm','-f','elf64','-I',str(t)+'/', '-I',str(ROOT)+'/',str(t/f'{name}.asm'),'-o',str(t/f'{name}.o')]);run(['cc','-O2','-no-pie',str(ROOT/'tests/webp/harness.c'),str(t/f'{name}.o'),'-o',str(t/name)])
 rng=np.random.default_rng(42)
 def save(name,w,h,mode):
  g=rng.integers(0,256,(h,w),dtype=np.uint8);x=np.arange(w)[None,:];y=np.arange(h)[:,None]
  if mode==0:rgb=np.stack([g,(g+((x//7)%5).astype(np.uint8)),(g+((y//11)%7).astype(np.uint8)),np.full((h,w),255,np.uint8)],-1)
  elif mode==1:rgb=np.stack([np.broadcast_to(x*220//w+15,(h,w)),np.broadcast_to(y*220//h+15,(h,w)),(x//71+y//53)%2*70+90,np.full((h,w),255)],-1).astype(np.uint8)
  elif mode==2:rgb=rng.integers(0,256,(h,w,4),dtype=np.uint8)
  else:rgb=np.stack([g,g,g,np.full((h,w),255,np.uint8)],-1)
  path=t/(name+'.webp');Image.fromarray(rgb,'RGBA').save(path,lossless=True,method=4,exact=True);return path
 fixtures=[save(f'case-{i}',w,h,m) for i,(w,h,m) in enumerate([(1,1,0),(7,1,0),(8,1,0),(9,1,0),(17,13,0),(63,31,2),(320,240,1),(1024,768,0),(1920,1080,0),(1920,1080,1),(3840,2160,3),(3840,2160,1)])]
 for p in fixtures:
  # Reference RGB from actual encoded file (libwebp/Pillow).
  ref=np.array(Image.open(p).convert('RGBA'))[:,:,[2,1,0,3]].tobytes(); x=p.read_bytes();i=x.index(b'VP8L')+8; first=(x[i+5]&1,(x[i+5]>>1)&3);times={'old':[],'new':[]}
  for name in ('old','new'):
   out=t/'out.bgra';r=run([str(t/name),str(p),str(out)]).decode();assert out.read_bytes()==ref,(p.name,name,r)
  print(p.name,Image.open(p).size,'first transform',first,'pixel-exact',flush=True)
  if Image.open(p).width>=1920:
   for _ in range(5):
    for name in ('old','new'):
     log=run([str(t/name),str(p),str(t/'out.bgra'),'3']).decode();m=re.search(r'ms/img=([\d.]+)',log);times[name].append(float(m.group(1)))
   print('  complete decode warm alternating median ms',statistics.median(times['old']),statistics.median(times['new']),flush=True)

 # Historical synthetic fixtures: use permitted wide/tall edge 16383 for Pillow.
 hist=t/'historical';hist.mkdir();gen=(ROOT/'tests/webp/gen.py').read_text().replace('16384','16383');(hist/'gen.py').write_text(gen)
 run([sys.executable,str(hist/'gen.py')],cwd=hist);run([sys.executable,str(ROOT/'tests/webp/gen_batch2.py')],cwd=hist)
 n=0
 for p in sorted(hist.glob('*.bgra')):
  fixture=p.with_suffix('.webp');ref=p.read_bytes();o=t/'out.bgra'
  for name in ('old','new'):
   run([str(t/name),str(fixture),str(o)]);assert o.read_bytes()==ref,(name,fixture.name)
  n+=1
 print('historical VP8L:',n,'pixel-exact against Pillow and before/after')
 # Preserve statuses and diagnostics for legacy classification even where older
 # expected_rc reflects the former unsupported VP8 implementation.
 (hist/'gen_classif.py').write_text((ROOT/'tests/webp/gen_classif.py').read_text());run([sys.executable,str(hist/'gen_classif.py')],cwd=hist)
 n=0
 for fixture in sorted((hist/'corpus_classif').glob('*.webp')):
  out=[]
  for name in ('old','new'):
   o=t/(name+'.bgra');o.unlink(missing_ok=True);r=S.run([str(t/name),str(fixture),str(o)],capture_output=True,timeout=60);out.append((r.returncode,r.stdout.split(b' ms=')[0],o.read_bytes() if o.exists() else None))
  assert out[0]==out[1],fixture.name;n+=1
 print('historical classification before/after:',n,'identical rc, diagnostics, pixels')
