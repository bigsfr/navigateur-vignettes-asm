"""Cloud Win64-ABI DecodeThumb pipeline: logical canvas reference and old/new
full-frame GIF A/B. No native Windows timings. Synthetic files only.
Usage: python tests/gif_pipeline_ab.py OLD_PROBE NEW_PROBE CANVAS_CASES NEW_WORK
"""
from pathlib import Path
import collections,csv,hashlib,io,os,statistics,subprocess,sys
from PIL import Image
import numpy as np
old,new,cases,w=map(lambda x:Path(x).resolve(),sys.argv[1:]);w.mkdir()
def run(exe,name,images):
 cache=w/('cache-'+name);cache.mkdir();dump=w/('dump-'+name);dump.mkdir()
 rows=list(csv.DictReader(io.StringIO(subprocess.check_output([str(exe),str(cache),'ok','1','160',*map(str,images)],text=True,env={**os.environ,'PHOTO84_DUMP':str(dump)}))))
 assert len(rows)==len(images)*2
 for r in rows:assert r['ok']=='1' and r['acquired']==r['released'] and r['invalid_release']==r['live_bitmaps']=='0'
 raw={p.name:hashlib.sha256(p.read_bytes()).digest() for p in dump.iterdir()}
 return rows,raw
pairs=[(p.with_suffix('.gif'),p) for p in sorted(cases.glob('*.png'))]; assert pairs
r,h=run(new,'canvas',[p for pair in pairs for p in pair])
for a,b in pairs:
 x,y=[next(v for k,v in h.items() if k.startswith(p.name+'-')) for p in (a,b)]
 assert x==y,(a.name,b.name)
print('canvas GIF vs independent PNG:',len(pairs),'pairs exact, cold and warm',flush=True)
files=[]
for i,(width,height) in enumerate([(320,240),(800,600),(1280,720),(1920,1080)]):
 x=np.arange(width,dtype=np.uint16)[None,:];y=np.arange(height,dtype=np.uint16)[:,None]
 im=Image.fromarray(((x//3+y//4+(x^y)%11)%256).astype('uint8'),'P')
 im.putpalette([x for k in range(256) for x in (k,k*7%256,255-k)])
 f=w/f'{width}x{height}.gif';im.save(f,optimize=False,interlace=True,**({"transparency":0} if i%2 else {}));files.append(f)
data=[];reference=None
for pair in range(9):
 for v in ([0,1] if pair%2==0 else [1,0]):
  r,h=run((old,new)[v],f'{pair}-{v}',files)
  if reference is None:reference=h
  assert h==reference
  data.extend((pair,v,x['name'],int(x['pass']),int(x['ns'])) for x in r)
with (w/'measurements.csv').open('w') as f:
 c=csv.writer(f);c.writerow(('pair','version','name','warm','ns'));c.writerows(data)
for p in files:
 a,b=[[r[4]/1e6 for r in data if r[1]==v and r[2]==p.name and r[3]==0] for v in (0,1)]
 print(p.name,'cold ms',statistics.median(a),statistics.median(b),'wins',sum(x>y for x,y in zip(a,b)),'/9')
