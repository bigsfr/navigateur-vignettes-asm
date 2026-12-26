"""Synthetic conforming ORA with three real PNG layers; oversized variant."""
from pathlib import Path
import tempfile,subprocess as S,os,zipfile,io,struct,zlib
from PIL import Image,ImageDraw
ROOT=Path(__file__).resolve().parents[2]
def png(im):
 b=io.BytesIO();im.save(b,format='PNG');return b.getvalue()
def fixture(path,oversize=False):
 layers=[]
 for i,box in enumerate([(10,10,110,110),(50,40,130,130),(70,75,154,148)]):
  a=Image.new('RGBA',(160,160));ImageDraw.Draw(a).rectangle(box,fill=[(210,30,50,128),(40,200,60,150),(30,70,230,200)][i]);layers.append(a)
 merged=Image.new('RGBA',(160,160))
 for a in layers:merged=Image.alpha_composite(merged,a)
 pngs=[png(a) for a in layers]
 if oversize:
  # Valid private ancillary PNG chunk, no effect on pixels. This is not a
  # decompression bomb: the oversized payload is STORED, not compressed.
  data=b'A'*(65*1024*1024)
  chunk=b'laRg'+data;pngs[0]=pngs[0][:-12]+struct.pack('>I',len(data))+chunk+struct.pack('>I',zlib.crc32(chunk))+pngs[0][-12:]
  with Image.open(io.BytesIO(pngs[0])) as im:assert im.tobytes()==layers[0].tobytes()
 xml='<image w="160" h="160" name="Synthetic"><stack>'+''.join(f'<layer name="Layer{i}" src="data/layer{i}.png" opacity="1.0" visibility="visible" composite-op="svg:src-over" x="0" y="0"/>' for i in [2,1,0])+'</stack></image>'
 with zipfile.ZipFile(path,'w') as z:
  z.writestr('mimetype','image/openraster');z.writestr('stack.xml',xml,compress_type=zipfile.ZIP_DEFLATED)
  z.writestr('mergedimage.png',png(merged));z.writestr('Thumbnails/thumbnail.png',png(Image.new('RGBA',(160,160),(255,255,255,255))))
  for i,raw in enumerate(pngs):z.writestr(f'data/layer{i}.png',raw)
 with zipfile.ZipFile(path) as z:
  assert z.testzip() is None
  assert Image.open(io.BytesIO(z.read('mergedimage.png'))).tobytes()==merged.tobytes()
 assert (path.stat().st_size>64*1024*1024)==oversize
 return merged.tobytes('raw','BGRA')
with tempfile.TemporaryDirectory() as td:
 d=Path(td);o=d/'probe.o';cc=d/'probe-c.o'
 S.run([os.environ.get('NASM','nasm'),'-f','elf64','-I',str(ROOT)+'/',str(ROOT/'tests/profile/probe.asm'),'-o',str(o)],cwd=ROOT,check=True)
 S.run(['cc','-O2','-pthread','-c',str(ROOT/'tests/v78_integration/layer_limits.c'),'-o',str(cc)],check=True)
 defs={l.split()[-1] for l in S.check_output(['nm','--defined-only',str(cc)],text=True).splitlines() if l.strip()}
 und={l.split()[-1] for l in S.check_output(['nm','-u',str(o)],text=True).splitlines() if l.strip()}
 (d/'s.c').write_text('#include <stdlib.h>\n#include <stdint.h>\n'+'\n'.join(f'__attribute__((ms_abi)) uintptr_t {n}(void){{abort();}}' for n in sorted(und-defs)))
 S.run(['cc','-O2','-pthread','-no-pie',str(cc),str(d/'s.c'),str(o),'-o',str(d/'run')],check=True)
 a=d/'ordinary.ora';b=d/'oversize.ora';raw=fixture(a);assert fixture(b,True)==raw
 ref=d/'reference.bgra';ref.write_bytes(raw);cache=d/'cache';cache.mkdir()
 print('ZIP sizes',a.stat().st_size,b.stat().st_size,flush=True)
 S.run([str(d/'run'),str(cache),str(a),str(b),str(ref)],cwd=d,env=dict(os.environ,NAV_PROFILE='0'),check=True,timeout=240)
