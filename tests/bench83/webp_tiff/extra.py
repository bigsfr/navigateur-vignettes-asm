from pathlib import Path
import numpy as np
from PIL import Image
import csv, subprocess, statistics, filecmp
root=Path.cwd();rng=np.random.default_rng(8326);cases=[]
for w,h,k in [(321,241,'noise'),(511,303,'gradient'),(256,256,'flat'),(44,55,'alpha')]:
 a=rng.integers(0,256,(h,w,4),dtype=np.uint8)
 if k=='gradient':
  yy,xx=np.indices((h,w));a[...,0]=xx%256;a[...,1]=yy%256;a[...,2]=(xx+yy)%256
 if k=='flat':a[...]=[37,109,215,255]
 im=Image.fromarray(a);im=im if k=='alpha' else im.convert('RGB')
 for e,opts in [('tif',dict(compression='tiff_lzw')),('l.webp',dict(lossless=True)),('v.webp',dict(quality=87))]:
  p=root/f'{k}-{e}';im.save(p,format='TIFF' if e=='tif' else 'WEBP',**opts); cases.append(p)
# Extension is required, rename TIFF inputs.
for i,p in enumerate(cases):
 if p.name.endswith('-tif'):
  dest=p.with_suffix('.tif');p.rename(dest);cases[i]=dest
for t in (64,160,256):
 result=[]
 for b in ['aa','dd']:
  cache=root/f'extra-{t}-{b}';cache.mkdir();cmd=[str(root/b/'bench'),str(cache)]
  for p in cases:cmd += ['0',str(t),str(p)]
  rows=list(csv.DictReader([l for l in subprocess.check_output(cmd,text=True).splitlines() if l.startswith('sample,')]))
  result.append([(r['name'],r['ok'],r['pass'],r['digest']) for r in rows])
 assert result[0]==result[1] and len(result[0])==len(cases)*2 and all(r[1]=='1' for r in result[0])
 a=root/f'extra-{t}-aa';d=root/f'extra-{t}-dd'
 assert sorted(x.name for x in a.iterdir())==sorted(x.name for x in d.iterdir())
 assert all(x.read_bytes()==(d/x.name).read_bytes() for x in a.iterdir())
print('36 extra cold + 36 warm results identical; 36 thumbnail cache snapshots identical byte-for-byte.')
