"""Synthetic TIFF/RAF declared previews. Build all objects from actual NASM app.
No external imagery. Pillow produces independent JPEG with independently checked pixels.
"""
from pathlib import Path as P
import io,os,struct as st,subprocess as S,tempfile,random
from PIL import Image
ROOT=P(__file__).resolve().parents[1]
a=Image.new('RGB',(160,160));a.putdata([(x,y,(x+y)//2) for y in range(160) for x in range(160)])
b=io.BytesIO();a.save(b,'JPEG',quality=95,subsampling=0);JPEG=b.getvalue()
assert Image.open(io.BytesIO(JPEG)).size==(160,160)
# TIFF offset 8 for standard, 16 for Canon CR2. Make external NUL terminated.
# Sensors simulated by sparse extent; preview actual baseline JPEG.
def tiff(path,make=b'NIKON CORPORATION\0',end='<',cr2=False,sub=False,array=False,strip=False,big=False,bad=None):
 pack=lambda f,*v:st.pack(end+f,*v)
 root=16 if cr2 else 8;auth=b'II' if end=='<' else b'MM';head=auth+pack('HI',42,root)
 if cr2:head+=b'CR\x02\0'+pack('I',2048)
 makeoff=512;sub1=1024;sub2=1536;offset=4096
 if big:offset=72*1024*1024
 jlen=len(JPEG)
 def e(tag,t,count,val):
  return pack('HHI',tag,t,count)+(pack('H',val)+b'\0\0' if t==3 and count==1 else pack('I',val))
 def d(es,next=0):return pack('H',len(es))+b''.join(sorted(es,key=lambda x:st.unpack(end+'H',x[:2])[0]))+pack('I',next)
 def prev(phot=6):
  return [e(254,4,1,1),e(259,3,1,6 if strip else 7),e(262,3,1,phot),e(273 if strip else 513,4,1,offset),e(279 if strip else 514,4,1,jlen)]
 rootes=[e(271,2,len(make),makeoff),e(274,3,1,1)]
 if sub:rootes.append(e(330,4,2 if array else 1,768 if array else sub1))
 else:rootes+=prev(32803 if bad=='cfa' else 6)
 if bad=='duplicate': rootes.append(e(513,4,1,offset))
 if bad=='orient':rootes[1]=e(274,3,1,6)
 if bad=='missing':rootes=[x for x in rootes if st.unpack(end+'H',x[:2])[0]!=514]
 if bad=='wrong-off':rootes=[e(513,4,1,4) if st.unpack(end+'H',x[:2])[0]==513 else x for x in rootes]
 if bad=='too-big':rootes=[e(514,4,1,0xffffffff) if st.unpack(end+'H',x[:2])[0]==514 else x for x in rootes]
 if bad=='tables':rootes.append(e(347,4,1,1800))
 with path.open('wb') as f:
  f.write(head);f.seek(root);f.write(d(rootes,root if bad=='cycle' else (2048 if cr2 else 0)))
  f.seek(makeoff);f.write(make)
  if sub:
   if array:f.seek(768);f.write(pack('II',sub1,sub1 if bad=='alias' else sub2))
   f.seek(sub1);f.write(d([e(259,3,1,7),e(262,3,1,32803)] if array else prev()))
   if array:f.seek(sub2);f.write(d(prev()))
  if cr2:
   f.seek(2048);f.write(d([e(259,3,1,7),e(262,3,1,32803),e(273,4,1,offset+len(JPEG)+64),e(279,4,1,256)]))
  if bad=='sensor-overlap':
   f.seek(sub1);f.write(d([e(259,3,1,7),e(262,3,1,32803),e(273,4,1,offset+2),e(279,4,1,128)]))
  if array and not bad:
   f.seek(sub1);f.write(d([e(259,3,1,7),e(262,3,1,32803),e(273,4,2,1792),e(279,4,2,1800)]));f.seek(1792);f.write(pack('II',4096,4352));f.write(pack('II',256,256))
  f.seek(offset);f.write(JPEG[:-2]+b'xx' if bad=='eoi' else JPEG)
  if cr2:f.seek(offset+jlen+64+255);f.write(b'\0')
  if bad=='trunc':f.truncate(offset+jlen-1)
  if big:P(str(path)+'.range').write_text(f'4096 {offset}\n')
 if not bad:
  with path.open('rb') as f:f.seek(offset);assert f.read(jlen)==JPEG

def raf(path,big=False,bad=None):
 off=72*1024*1024 if big else 512
 sensor=off+len(JPEG)+1024
 h=bytearray(108);h[:16]=b'FUJIFILMCCD-RAW ';h[16:20]=b'0201';h[28:60]=b'FAKE CAMERA'+b'\0'*21
 st.pack_into('>6I',h,84,off,len(JPEG),128,32,sensor,512)
 if bad=='overlap':st.pack_into('>I',h,100,off+2)
 if bad=='overflow':st.pack_into('>I',h,88,0xffffffff)
 if bad=='magic':h[2]=0
 with path.open('wb') as f:
  f.write(h);f.seek(128);f.write(b'\0'*32);f.seek(off);f.write(JPEG);f.seek(sensor+511);f.write(b'\0')
 if big:P(str(path)+'.range').write_text(f'4096 {off}\n')
 if not bad:
  with path.open('rb') as f:f.seek(off);assert f.read(len(JPEG))==JPEG

if __name__=='__main__':
 with tempfile.TemporaryDirectory(prefix='raw82-') as td:
  d=P(td);o=d/'probe.o';cc=d/'probe-c.o'
  S.run([os.environ['NASM'],'-f','elf64','-I',str(ROOT)+'/',str(ROOT/'tests/profile/probe.asm'),'-o',str(o)],cwd=ROOT,check=True)
  S.run(['cc','-O2','-pthread','-c',str(ROOT/'tests/raw_preview82_pipeline.c'),'-o',str(cc)],check=True)
  defs={l.split()[-1] for l in S.check_output(['nm','--defined-only',str(cc)],text=True).splitlines() if l.strip()}
  und={l.split()[-1] for l in S.check_output(['nm','-u',str(o)],text=True).splitlines() if l.strip()}
  (d/'stubs.c').write_text('#include <stdlib.h>\n#include <stdio.h>\n#include <stdint.h>\n'+'\n'.join(f'__attribute__((ms_abi)) uintptr_t {n}(void){{fprintf(stderr,"unexpected Win32 shim: {n}\\n");abort();}}' for n in sorted(und-defs)))
  S.run(['cc','-O2','-pthread','-no-pie',str(cc),str(d/'stubs.c'),str(o),'-o',str(d/'test')],check=True)
  ref=d/'ref.jpg';ref.write_bytes(JPEG);(d/'ref.bgra').write_bytes(Image.open(io.BytesIO(JPEG)).convert('RGBA').tobytes('raw','BGRA'));cache=d/'cache';cache.mkdir();specs=[]
  def add(name,fun=tiff,mode=0,**kw):
   p=d/name;fun(p,**kw);specs.append(f'{mode}:{p}')
  add('test.cr2',make=b'Canon\0',cr2=True,strip=True);add('test.nef',sub=True);add('test.nrw',end='>',sub=True,array=True,big=True);add('test.arw',make=b'SONY\0',strip=True,big=True);add('test.RAF',raf,big=True);add('test.pef',make=b'PENTAX Corporation\0',end='>');add('test.erf',make=b'EPSON\0');add('test.srw',make=b'SAMSUNG\0',sub=True)
  for bad in ('duplicate','orient','missing','wrong-off','too-big','tables','cycle','cfa','eoi','trunc'):add(f'bad-{bad}.nef',bad=bad)
  add('bad-alias.nef',sub=True,array=True,bad='alias');add('bad-sensor-overlap.nef',sub=True,array=True,bad='sensor-overlap');add('bad-maker.arw',make=b'NIKON\0');add('bad-cr2.nef',make=b'Canon\0',cr2=True);add('bad-noncr2.cr2',make=b'Canon\0');add('bad-raf-overlap.raf',raf,bad='overlap');add('bad-raf-overflow.raf',raf,bad='overflow');add('bad-raf-magic.raf',raf,bad='magic')
  for mode in range(1,7):add(f'race-{mode}.nef',mode=mode)
  # arbitrary embedded JPEG, absent declared offset pair -> must not scan.
  p=d/'bad-only-marker.nef';p.write_bytes(b'II*\0'+b'\0'*100+JPEG);specs.append('0:'+str(p))
  S.run([str(d/'test'),str(cache),str(ref),*specs],env=dict(os.environ,NAV_PROFILE='0'),cwd=d,check=True,timeout=120)
