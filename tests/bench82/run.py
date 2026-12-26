"""Reproducible synthetic-format DecodeThumb phase benchmark.
Usage: python3 tests/bench82/run.py --work /absolute/directory --reps 7
Requires NASM, Linux C compiler, numpy, Pillow; ffmpeg optional for JPEG XL.
The V81 app remains unchanged. Never points at user photos."""
import argparse,csv,gzip,hashlib,io,json,os,pathlib,random,re,shutil,statistics,struct as st,subprocess as S,sys,time
import numpy as np
from PIL import Image,features
R=pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0,str(R/'tests/texture78'))
from texture_bc import pack_container,dims,block
from bc7_block import dds
def run(*a,**kw):return S.run(list(map(str,a)),check=True,**kw)
def make_image(w,h,alpha=False):
 x=np.arange(w,dtype=np.uint32)[None,:];y=np.arange(h,dtype=np.uint32)[:,None]
 a=np.empty((h,w,4 if alpha else 3),np.uint8)
 a[:,:,0]=(x*255//w+y//37)&255
 a[:,:,1]=(y*255//h+x//61)&255
 a[:,:,2]=((x//13+y//17)%2)*180+35
 if alpha:a[:,:,3]=(x*3+y*5)&255
 return Image.fromarray(a)
def build(d):
 o=d/'probe.o';co=d/'bench.o'
 run('nasm','-f','elf64','-I',str(R)+'/',R/'tests/profile/probe.asm','-o',o,cwd=R)
 run('cc','-O2','-pthread','-c',R/'tests/bench82/bench.c','-o',co)
 def names(*args):return {l.split()[-1] for l in S.check_output(['nm',*map(str,args)],text=True).splitlines() if l.strip()}
 stub=d/'stubs.c'
 stub.write_text('#include <stdlib.h>\n#include <stdio.h>\n#include <stdint.h>\n'+'\n'.join(f'__attribute__((ms_abi)) uintptr_t {x}(void){{fprintf(stderr,"unexpected Win32 shim: {x}\\n");abort();}}' for x in sorted(names('-u',o)-names('--defined-only',co))))
 run('cc','-O2','-pthread','-no-pie',co,stub,o,'-o',d/'bench')
 return d/'bench'
def fixtures(d):
 d.mkdir(parents=True,exist_ok=True)
 manifest=[]
 def add(name,w,h,encoder,description,targets=(160,)):
  p=d/name
  try:
   if not p.exists():encoder(p)
   assert p.stat().st_size>0
   manifest.append(dict(name=name,w=w,h=h,description=description,targets=list(targets),bytes=p.stat().st_size,sha256=hashlib.sha256(p.read_bytes()).hexdigest()))
  except (OSError,S.CalledProcessError,AssertionError,ValueError) as e:
   if p.exists():p.unlink()
   print('encoder skipped',name,type(e).__name__,flush=True)
 for w,h in [(320,200),(1920,1080),(3840,2160)]:
  tag=f'{w}x{h}';im=make_image(w,h);rgba=make_image(w,h,True)
  for ext,kw,desc in [
   ('jpg',{'quality':85},'JPEG baseline Q85'),
   ('png',{'compress_level':6},'PNG RGB8 deflate6'),
   ('bmp',{},'BMP RGB24'),
   ('webp',{'lossless':True,'method':2},'WEBP lossless'),
  ]:
   add(f'{tag}.{ext}',w,h,lambda p,im=im,kw=kw:im.save(p,**kw),desc)
  add(f'{tag}-alpha.png',w,h,lambda p:rgba.save(p,compress_level=6),'PNG RGBA8 deflate6')
  if w<3840:
   add(f'{tag}-progressive.jpg',w,h,lambda p:im.save(p,quality=85,progressive=True),'JPEG progressive Q85')
   add(f'{tag}-lossy.webp',w,h,lambda p:im.save(p,quality=85,method=2),'WEBP lossy Q85')
   add(f'{tag}-lzw.tif',w,h,lambda p:im.save(p,compression='tiff_lzw'),'TIFF RGB8 LZW')
   add(f'{tag}-raw.tif',w,h,lambda p:im.save(p,compression='raw'),'TIFF RGB8 raw')
   add(f'{tag}.gif',w,h,lambda p:im.quantize(128).save(p),'GIF palette128')
   add(f'{tag}.tga',w,h,lambda p:rgba.save(p),'TGA RGBA32 raw')
   add(f'{tag}.ppm',w,h,lambda p:im.save(p),'PPM P6')
   add(f'{tag}.jp2',w,h,lambda p:im.save(p,irreversible=False),'JP2 lossless')
   add(f'{tag}.avif',w,h,lambda p:im.save(p,quality=85,speed=8,max_threads=1),'AVIF Q85')
  svg=f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}"><rect width="{w}" height="{h}" fill="#9ad"/><circle cx="{w//2}" cy="{h//2}" r="{h//3}" fill="red"/></svg>'.encode()
  add(f'{tag}.svg',w,h,lambda p:p.write_bytes(svg),'SVG simple two shapes')
  add(f'{tag}.svgz',w,h,lambda p:p.write_bytes(gzip.compress(svg,mtime=0)),'SVGZ simple two shapes')
  for order in ('RGBA','BGRA'):
   raw=rgba.tobytes('raw',order)
   for ver,ext in [(1,'ktx'),(2,'ktx2'),(3,'pvr')]:
    if w==320 and ver==3:continue
    add(f'{tag}-{order}.{ext}',w,h,lambda p,ver=ver:p.write_bytes(pack_container(ver,0,0,[(w,h)],[raw],order)),f'{ext} {order}8 base only', (160,256) if w==3840 and ver==1 else (160,))
  if w<=1920:
   for kind,dx in [(1,71),(3,77),(7,98)]:
    # Tile 64 independently generated blocks, varying palette/indices/modes.
    tiles=[block(kind,j) for j in range(64)]
    n=((w+3)//4)*((h+3)//4)
    payload=(b''.join(tiles)*((n+63)//64))[:n*len(tiles[0])]
    add(f'{tag}-bc{kind}.dds',w,h,lambda p:p.write_bytes(dds(w,h,payload,dx)),f'DDS BC{kind}')
    if kind==7:
     add(f'{tag}-bc7.ktx2',w,h,lambda p:p.write_bytes(pack_container(2,7,0,[(w,h)],[payload])),f'KTX2 BC7 base only')
 # Mip selection comparison: same image, independently generated lower levels.
 gs=dims(2048,1024,5);images=[make_image(w,h,True) for w,h in gs]
 for order in ('RGBA','BGRA'):
  payloads=[a.tobytes('raw',order) for a in images]
  add(f'2048x1024-mips-{order}.ktx2',2048,1024,lambda p:p.write_bytes(pack_container(2,0,0,gs,payloads,order)),f'KTX2 {order}8 five mips',(160,256))
  add(f'2048x1024-base-{order}.ktx2',2048,1024,lambda p:p.write_bytes(pack_container(2,0,0,gs[:1],payloads[:1],order)),f'KTX2 {order}8 base only',(160,256))
 # Complex moderate SVG: same geometry layout, varying colors, no undefined features.
 w,h=1920,1080
 parts=[f'<rect x="{(i*101)%w}" y="{(i*53)%h}" width="43" height="27" fill="#{(i*31973)&0xffffff:06x}"/>' for i in range(800)]
 svg=('<svg xmlns="http://www.w3.org/2000/svg" width="1920" height="1080">'+''.join(parts)+'</svg>').encode()
 add('1920x1080-complex.svg',w,h,lambda p:p.write_bytes(svg),'SVG 800 rectangles')
 if shutil.which('ffmpeg'):
  for w,h in [(320,200),(1920,1080)]:
   im=make_image(w,h);tmp=d/'jxl-input.ppm';im.save(tmp)
   for modular,distance in [(1,0),(0,4)]:
    add(f'{w}x{h}-m{modular}.jxl',w,h,lambda p:run('ffmpeg','-hide_banner','-loglevel','error','-y','-threads','1','-i',tmp,'-c:v','libjxl','-effort','3','-distance',str(distance),'-modular',str(modular),'-threads','1',p,timeout=60),f'JXL modular={modular} distance={distance}')
   tmp.unlink()
 (d/'manifest.json').write_text(json.dumps(manifest,indent=2))
 return manifest
def summarize(raw,manifest,where):
 with raw.open() as f:rows=list(csv.DictReader(f))
 groups={}
 for r in rows:groups.setdefault((r['name'],int(r['target']),r['pass']),[]).append(r)
 fields=['wall_ns','cpu_ns','profile_us','lookup_us','read_us','decode_residual_us','resize_us','gdi_shim_us','enqueue_us','sys_read_ns','sys_read_bytes','sys_read_calls','store_ns']
 info={a['name']:a for a in manifest}
 out=[]
 for (name,target,phase),rr in sorted(groups.items()):
  ok=[r for r in rr if r['ok']=='1'];n=len(rr)
  base=dict(name=name,description=info[name]['description'],src_w=info[name]['w'],src_h=info[name]['h'],target=target,phase=phase,reps=n,accepted=len(ok),file_bytes=info[name]['bytes'],routes=';'.join(sorted({chr(int(r['route'])) if int(r['route']) else '?' for r in rr})),reason=';'.join(sorted({r['reason'] for r in rr if r['ok']=='0'})),detail=';'.join(sorted({r['detail'] for r in rr if r['ok']=='0'})))
  if ok:
   assert len({r['digest'] for r in ok})==1,(name,target,phase)
   base['digest']=ok[0]['digest']
   for key in fields:base[key+'_median']=statistics.median(int(r[key]) for r in ok)
   base['wall_ns_min']=min(int(r['wall_ns']) for r in ok);base['wall_ns_max']=max(int(r['wall_ns']) for r in ok)
  out.append(base)
 headers=list(dict.fromkeys(k for r in out for k in r))
 with (where/'summary.csv').open('w',newline='') as f:w=csv.DictWriter(f,fieldnames=headers);w.writeheader();w.writerows(out)
 return out
def main():
 ap=argparse.ArgumentParser();ap.add_argument('--work',type=pathlib.Path,required=True);ap.add_argument('--reps',type=int,default=7);ap.add_argument('--only',default='');ap.add_argument('--fixtures',type=pathlib.Path);ap.add_argument('--reuse-build',action='store_true');args=ap.parse_args()
 d=args.work.resolve();d.mkdir(parents=True,exist_ok=True)
 fixture_dir=(args.fixtures or d/'fixtures').resolve()
 assert 3<=args.reps<=30
 if args.fixtures:
  manifest=json.loads((fixture_dir/'manifest.json').read_text())
  for r in manifest:assert hashlib.sha256((fixture_dir/r['name']).read_bytes()).hexdigest()==r['sha256']
 else:manifest=fixtures(fixture_dir)
 exe=d/'bench' if args.reuse_build else build(d)
 # One selected logical CPU, if allowed. No system tuning or cache dropping.
 try:
  affinity=sorted(os.sched_getaffinity(0));os.sched_setaffinity(0,{affinity[0]});cpu_pinned=affinity[0]
 except (OSError,AttributeError):cpu_pinned=None
 cases=[(r,t) for r in manifest if re.search(args.only,r['name']) for t in r['targets']]
 assert cases
 jobs=[]
 # Unique path per target/repetition, same source bytes; OS page cache is
 # explicitly warmed by the native probe before each measured miss.
 p=d/'cases';p.mkdir(exist_ok=True)
 for rep in range(args.reps):
  rr=list(cases);random.Random(8200+rep).shuffle(rr)
  for row,target in rr:
   folder=p/f'{rep}-{target}';folder.mkdir(exist_ok=True);name=folder/row['name']
   if not name.exists():os.link(fixture_dir/row['name'],name)
   jobs.extend([str(rep),str(target),str(name)])
 cache=d/'cache'
 assert not cache.exists(),'Choose a new work directory for a fresh app cache'
 cache.mkdir()
 # Capture all stdout in durable file; only CSV sample rows are parsed.
 with (d/'run.log').open('w') as f:run(exe,cache,*jobs,stdout=f,stderr=S.STDOUT,timeout=600)
 lines=[x for x in (d/'run.log').read_text().splitlines() if x.startswith('sample,')]
 assert lines and lines[0].startswith('sample,name,')
 (d/'samples.csv').write_text('\n'.join(lines)+'\n')
 results=summarize(d/'samples.csv',manifest,d)
 cpu=next((x.split(':',1)[1].strip() for x in pathlib.Path('/proc/cpuinfo').read_text().splitlines() if x.startswith('model name')),'unknown')
 meta=dict(cpu=cpu,logical_cpu_pinned=cpu_pinned,os=os.uname().sysname,kernel=os.uname().release,python=sys.version.split()[0],pillow=Image.__version__,numpy=np.__version__,nasm=S.check_output(['nasm','-v'],text=True).strip(),reps=args.reps,source_main_sha256=hashlib.sha256((R/'main.asm').read_bytes()).hexdigest(),texture_source_sha256=hashlib.sha256((R/'modern_texture.inc').read_bytes()).hexdigest())
 (d/'environment.json').write_text(json.dumps(meta,indent=2))
 print('PASS',len(cases),'distinct format/size/target cases;',sum(1 for r in results if r['phase']=='miss' and r['accepted']==args.reps),'supported all repetitions;',len(lines)-1,'samples; cold/warm exact whenever supported')
if __name__=='__main__':main()
