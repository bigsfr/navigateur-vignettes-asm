from pathlib import Path
from PIL import Image
import csv, subprocess,statistics,os
root=Path.cwd()
cases=['a.tif','l.webp','v.webp']
for name in list(cases):
 p=Path(name)
 for n in [12,max(24,p.stat().st_size//2)]:
  q=Path('cut'+str(n)+name);q.write_bytes(p.read_bytes()[:n]);cases.append(str(q))
for w,h in [(1,1),(3,7),(33,29),(257,255)]:
 im=Image.new('RGB',(w,h)); im.putdata([((x*13+y*3)%256,(x*x+y*19)%256,(x*7+y*y)%256) for y in range(h) for x in range(w)])
 for ext,opts in [('tif',dict(compression='tiff_lzw')),('l.webp',dict(lossless=True)),('v.webp',dict(quality=80))]:
  q='%dx%d-%s.%s'%(w,h,ext.split('.')[0],ext.split('.')[-1]);im.save(q,**opts);cases.append(q)
tim={};outputs={}
for i in range(8):
 for b in (('aa','dd') if i%2==0 else ('dd','aa')):
  cache=root/('final-cache-%s-%d'%(b,i));cache.mkdir(exist_ok=False)
  args=[str(root/b/'bench'),str(cache)]
  for name in cases:args.extend([str(i),'160',str(root/name)])
  result=subprocess.run(args,capture_output=True,text=True,check=True)
  rows=csv.DictReader([x for x in result.stdout.splitlines() if x.startswith('sample,')])
  for r in rows:
   key=(r['name'],r['pass']);v=tuple(r[k] for k in ('ok','outw','outh','digest','reason','detail'))
   assert outputs.setdefault(key,v)==v,(key,v,outputs[key])
   if r['pass']=='miss':tim.setdefault((r['name'],b),[]).append(int(r['cpu_ns']))
print('Compared',len(cases),'cases;',len(outputs),'case/states, 8 AB pairs')
for name in cases[:3]:
 a,c=[statistics.median(tim[(name,b)])/1e6 for b in ('aa','dd')]; print(name,round(a,3),round(c,3),round(a/c,3),outputs[(name,'miss')])
