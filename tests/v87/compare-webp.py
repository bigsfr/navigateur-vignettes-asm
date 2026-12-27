"""Cloud-only comparison of both complete production DecodeThumb routes via test shims."""
import csv, subprocess, io, os, hashlib, statistics, sys
from pathlib import Path
w=Path.cwd()
old,new,inputs=map(Path,sys.argv[1:]);files=sorted(inputs.glob('*.webp'));assert len(files)==71
def run(exe,tag,size,paths):
 cache=w/('cache-'+tag);dump=w/('dump-'+tag);cache.mkdir();dump.mkdir()
 cmd=[str(exe),str(cache),'ok','1',str(size),*map(str,paths)]
 rows=list(csv.DictReader(io.StringIO(subprocess.check_output(cmd,text=True,env={**os.environ,'PHOTO84_DUMP':str(dump)}))))
 assert len(rows)==len(paths)*2
 for r in rows: assert r['ok']=='1' and r['acquired']==r['released'] and r['invalid_release']==r['live_bitmaps']=='0'
 dig=lambda d:{p.name:hashlib.sha256(p.read_bytes()).digest() for p in d.iterdir()}
 return dig(cache),dig(dump),rows
keys='name rep pass route ok w h srcw srch reason detail diag0 diag1 bytes digest'.split()
assert (inputs/'1920x1080.webp').is_file()
for size in [64,160,256]:
 a,b=[run(x,f'{v}{size}',size,files) for v,x in enumerate((old,new))]
 assert a[:2]==b[:2] and all([r[k] for k in keys]==[s[k] for k in keys] for r,s in zip(a[2],b[2]))
print('213 cold byte-identical BGRA outputs and cache files; 426 cold/warm rows per version.',flush=True)
rows=[]
for pair in range(9):
 for v in ([0,1] if pair%2==0 else [1,0]):
  r=run([old,new][v],f'pair-{pair}-{v}',160,[inputs/'1920x1080.webp'])[2]
  rows.extend([(pair,v,int(j['pass']),int(j['ns'])) for j in r])
with open('webp.csv','w') as f:
 c=csv.writer(f);c.writerow(('pair','version (0=V85,1=V87)','warm','ns'));c.writerows(rows)
for warm in (0,1):
 a,b=[[r[3]/1e6 for r in rows if r[1]==v and r[2]==warm] for v in (0,1)]
 print('1080p; warm=',warm,'ms',round(statistics.median(a),3),round(statistics.median(b),3),'paired wins',sum(x>y for x,y in zip(a,b)),'/ 9',flush=True)
