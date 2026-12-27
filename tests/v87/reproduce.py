#!/usr/bin/env python3
"""Cloud x86-64 AVX2, Linux; NASM + cc; Python3, numpy, Pillow.
Usage: python reproduce.py V85_SOURCE V86_SOURCE EMPTY_OUTPUT
Full probe uses actual production DecodeThumb/CacheStore with Win32 test shims:
NOT a native Windows UI run. Does not read anything except the source and its own generated fixtures.
"""
from pathlib import Path
import csv, hashlib, io, os, random, re, statistics, subprocess as S, sys, time
from PIL import Image
import numpy as np
old,new,work=[Path(v).resolve() for v in sys.argv[1:4]]
assert work.is_dir() and not list(work.iterdir())
here=Path(__file__).parent.resolve()
def dig(b):return hashlib.sha256(b).hexdigest()
def compile(s,label):
 def run(*args,**kwargs):return S.run(args,check=True,**kwargs)
 run('nasm','-f','elf64','-I',str(s)+'/',str(here/'probe.asm'),'-o',str(work/(label+'-p.o')))
 run('cc','-O2','-no-pie',str(here/'reference.c'),str(work/(label+'-p.o')),'-o',str(work/(label+'-probe')))
 run(str(work/(label+'-probe')))
 run('nasm','-f','elf64','-I',str(s)+'/', 'harness_vp8.asm','-o',str(work/(label+'.o')),cwd=s/'tests/webp')
 run('cc','-O2','-no-pie',str(s/'tests/webp/harness.c'),str(work/(label+'.o')),'-o',str(work/(label+'-raw')))
 run(sys.executable,str(s/'tests/photo84/build.py'),str(s),str(work/(label+'-pipeline')))
def fixtures():
 folder=work/'fixtures';folder.mkdir()
 dims=[(n,max(1,(n*11)%42)) for n in range(1,66)]+[(300,241),(1280,720),(1920,1080),(1919,1081),(2048,2048),(799,601)]
 rng=np.random.default_rng(20261226)
 for i,(w,h) in enumerate(dims):
  x=np.arange(w,dtype='uint16')[None,:];y=np.arange(h,dtype='uint16')[:,None];a=np.stack(np.broadcast_arrays((x*3+y*2)%256,(x+3*y)%256,(x//3+y//2)%256),axis=2).astype('uint8');a^=rng.integers(0,8,(h,w,1),dtype='uint8')
  im=Image.fromarray(a)
  if i%5==1:im.putalpha(Image.fromarray(((x+y)%256).astype('uint8')))
  im.save(folder/f'{w}x{h}.webp',quality=[25,65,90][i%3],method=2)
 return folder
def test(folder):
 labels=['base','candidate'];allf=sorted(folder.glob('*.webp'));assert len(allf)==71
 for f in allf:
  checks=[]
  for lab in labels:
   dest=work/(lab+'.bgra')
   result=S.check_output([work/(lab+'-raw'),f,dest],text=True)
   checks.append((result.split(' ms=')[0],dig(dest.read_bytes())))
  assert checks[0]==checks[1],f
 # End-to-end representation includes alpha data used by the app: caches
 # compared cold/warm via pixel digests; dump for full pixel-byte comparison.
 def suite(label,size,pair,files,keepdump=False):
  cache=work/f'cache-{label}-{size}-{pair}';cache.mkdir()
  dump=work/f'dump-{label}-{size}-{pair}';dump.mkdir()
  env=dict(os.environ,PHOTO84_DUMP=str(dump))
  txt=S.check_output([work/(label+'-pipeline')/'entry',cache,'ok','1',str(size),*files],env=env,text=True)
  rows=list(csv.DictReader(io.StringIO(txt)));assert len(rows)==len(files)*2
  for x in rows:
   assert x['ok']=='1' and x['acquired']==x['released'] and x['invalid_release']==x['live_bitmaps']=='0'
   if x['pass']=='1':assert int(x['route'])==ord('C')
  hashes={p.name:dig(p.read_bytes()) for p in dump.iterdir()}
  return hashes,rows
 for size in (64,160,256):
  a,ra=suite('base',size,0,allf);b,rb=suite('candidate',size,0,allf)
  assert len(a)==71 and a==b
  disk=lambda lab:{f.name:dig(f.read_bytes()) for f in (work/f"cache-{lab}-{size}-0").iterdir()}
  assert len(disk("base"))==71 and disk("base")==disk("candidate")
  keys=('name','ok','pass','digest','route','w','h','srcw','srch','reason','detail','diag0','diag1')
  assert [tuple(x[k] for k in keys) for x in ra]==[tuple(x[k] for k in keys) for x in rb]
 files=[folder/(v+'.webp') for v in ['300x241','799x601','1280x720','1919x1081','1920x1080','2048x2048']]
 rows=[]
 for pair in range(1,10):
  for lab in (labels if pair%2 else labels[::-1]):
   hs,rs=suite(lab,160,pair,files)
   rows += [(r['name'],pair,lab,r['pass'],int(r['ns'])/1e6) for r in rs]
 with (work/'pipeline.csv').open('w') as f:
  wr=csv.writer(f);wr.writerow(['case','pair','version','warm','milliseconds']);wr.writerows(rows)
 for file in files:
  a,b=[statistics.median(v for name,p,l,k,v in rows if name==file.name and l==lab and k=='0') for lab in labels]
  print(f'{file.name}: {a:.3f} -> {b:.3f} ms ({(b/a-1)*100:+.1f}%)',flush=True)
 samples=[]
 for p in range(11):
  for lab in (labels if p%2 else labels[::-1]):
   x=float(S.check_output([work/(lab+'-probe'),'24']))
   samples.append((p,lab,x))
 with (work/'conversion.csv').open('w') as f:
  wr=csv.writer(f);wr.writerow(['pair','version','ms_per_1080p_conversion']);wr.writerows(samples)
 print('Conversion medians:',*[statistics.median(x for _,l,x in samples if l==lab) for lab in labels])
 print('PASS: 71 raw images; 213 cold BGRA dumps; 426 cold/warm rows per version')
if __name__=='__main__':
 for s,l in [(old,'base'),(new,'candidate')]:compile(s,l)
 test(fixtures())
