"""Generate new deterministic synthetic images. Explicit empty output directory only.
Windows later: use VIGNETTES_START=<directory> and VIGNETTES_WORKERS; never personal images.
Pillow is a fixture generator, not the application runtime."""
from pathlib import Path
import sys
from PIL import Image,ImageDraw
def make(out):
 out=Path(out).resolve()
 out.mkdir(parents=True,exist_ok=False)
 for i in range(12):
  size=(4096,4096) if i%3!=2 else (3072,3072)
  mode='RGBA' if i%3==0 else 'RGB'
  im=Image.new(mode,size,(i*17,80,160,240) if mode=='RGBA' else (i*17,80,160))
  draw=ImageDraw.Draw(im)
  for y in range(0,size[1],32):
   for x in range(0,size[0],64):
    color=((x//64*11+i*7)%256,(y//32*13+i*11)%256,(x//16+y//8)%256)
    if mode=='RGBA':color+=((x//32+y//32+i*21)%256,)
    draw.rectangle((x,y,x+63,y+31),fill=color)
  if i%3==0:im.save(out/f'large-{i:02}.png',compress_level=1)
  elif i%3==1:im.save(out/f'large-{i:02}.jpg',quality=91)
  else:im.save(out/f'large-{i:02}.tif',compression='tiff_adobe_deflate')
 for i in range(12):
  im=Image.new('RGB',(160,160),((i*17)%256,90,120))
  ImageDraw.Draw(im).ellipse((10+i,20,140,130),fill=(255,128,i*13))
  im.save(out/f'control-{i:02}.png')
 print('24 synthetic files',sum(p.stat().st_size for p in out.iterdir()),'bytes')
if __name__=='__main__':make(sys.argv[1])
