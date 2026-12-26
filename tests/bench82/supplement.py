"""Generate additional reference-shaped JXL/AVIF/HEIF-JPEG synthetic fixtures.
These are benchmarks of exact supported subsets, not conformance claims.
Then invoke run.py --fixtures <directory> --reuse-build (copy the same bench
binary into a new work folder). No user files or downloaded images."""
import hashlib,io,json,pathlib,subprocess as S,sys
import numpy as np
from PIL import Image,ImageDraw
R=pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0,str(R/'tests/heif_jpeg'))
from fixture import make as make_heif
from run import make_image
d=pathlib.Path(sys.argv[1]).resolve();d.mkdir(parents=True,exist_ok=True)
m=[]
def add(name,w,h,desc,fn):
 p=d/name
 try:
  fn(p);assert p.stat().st_size>0
 except (S.CalledProcessError,OSError,AssertionError) as e:
  if p.exists():p.unlink()
  print('encoder skipped',name,type(e).__name__);return
 m.append(dict(name=name,w=w,h=h,description=desc,targets=[160],bytes=p.stat().st_size,sha256=hashlib.sha256(p.read_bytes()).hexdigest()))
def ff(*a):S.run(['ffmpeg','-hide_banner','-loglevel','error','-y','-threads','1',*map(str,a)],check=True,timeout=60)
for w,h in [(64,48),(320,200),(3840,2160)]:
 y,x=np.indices((h,w),dtype=np.uint32);c=lambda z:np.full_like(x,z)
 for k in ('flat','grad'):
  rgb=np.stack((c(123),c(80),c(170)) if k=='flat' else (x*255//max(1,w-1),y*255//max(1,h-1),c(128)),-1).astype(np.uint8)
  src=d/'input.ppm';Image.fromarray(rgb).save(src)
  for mod,dist,eff in [(0,4,7),(1,0,3)]:
   if w==3840 and mod:continue
   name=f'{w}x{h}-{k}-mod{mod}.jxl'
   add(name,w,h,f'JXL {k} modular={mod} d={dist} effort={eff}',lambda p:ff('-i',src,'-frames:v','1','-c:v','libjxl','-effort',eff,'-distance',dist,'-modular',mod,'-threads','1',p))
  src.unlink()
for w,h in [(64,48),(320,200),(640,480)]:
 src=d/'input.png';im=make_image(w,h);ImageDraw.Draw(im).ellipse([w//5,h//5,4*w//5,4*h//5],fill=(220,40,40));im.save(src)
 for fmt in ('yuv420p','yuv444p'):
  add(f'{w}x{h}-{fmt}.avif',w,h,f'AVIF libaom still-picture {fmt} CRF30',lambda p:ff('-i',src,'-frames:v','1','-c:v','libaom-av1','-still-picture','1','-cpu-used','8','-pix_fmt',fmt,'-crf','30','-threads','1',p))
 src.unlink()
for w,h in [(320,200),(1920,1080)]:
 buf=io.BytesIO();make_image(w,h).save(buf,'JPEG',quality=85);jpg=buf.getvalue()
 add(f'{w}x{h}-paired.jpg',w,h,'JPEG Q85 pair',lambda p:p.write_bytes(jpg))
 add(f'{w}x{h}-paired.heif',w,h,'HEIF primary JPEG item (not HEVC)',lambda p:p.write_bytes(make_heif(jpg,w,h)))
(d/'manifest.json').write_text(json.dumps(m,indent=2))
