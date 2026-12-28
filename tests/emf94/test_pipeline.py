"""Actual NASM DecodeThumb/MakeThumb/cache path with instrumented GDI shim.
All fixtures synthetic. Optional argument private file is never copied into output.
Environment NASM, optional EMF94_PROBE=already assembled exact ELF object.
"""
from pathlib import Path as P
import os,subprocess as S,tempfile,struct,hashlib,gzip,sys,io
from fixtures import classic,bad_cases
from PIL import Image
R=P(__file__).resolve().parents[2];nasm=os.environ.get('NASM','nasm')
def sym(p,*flags):return {l.split()[-1] for l in S.check_output(['nm',*flags,str(p)],text=True).splitlines() if l.strip()}
def key(p):
 st=p.stat();ft=st.st_mtime_ns//100+116444736000000000;data=str(p).encode().lower()+struct.pack('<QQI',st.st_size,ft,160);h=14695981039346656037
 for v in data:h=((h^v)*1099511628211)&0xffffffffffffffff
 return f'{h:016X}.v18'
def payload(p,cache):
 a=(cache/key(p)).read_bytes();assert a[:4]==b'NV18';w,h=struct.unpack_from('<II',a,4);assert 0<w<=160 and 0<h<=160 and len(a)==32+w*h*4
 return a
with tempfile.TemporaryDirectory(prefix='emf94-entry-') as name:
 d=P(name).resolve();o=P(os.environ['EMF94_PROBE']).resolve() if os.environ.get('EMF94_PROBE') else d/'app.o';cc=d/'probe.o';exe=d/'test'
 if not os.environ.get('EMF94_PROBE'):S.run([nasm,'-f','elf64','-I',str(R)+'/',str(R/'tests/profile/probe.asm'),'-o',str(o)],cwd=R,check=True)
 S.run(['cc','-O2','-pthread','-c',str(R/'tests/emf94/pipeline.c'),'-o',str(cc)],check=True)
 stubs=d/'stubs.c';stubs.write_text('#include <stdlib.h>\n#include <stdio.h>\n#include <stdint.h>\n'+'\n'.join(f'__attribute__((ms_abi)) uintptr_t {n}(void){{fprintf(stderr,"unexpected Win32 call {n}\\n");abort();}}' for n in sorted(sym(o,'-u')-sym(cc,'--defined-only'))));S.run(['cc','-O2','-pthread','-no-pie',str(cc),str(stubs),str(o),'-o',str(exe)],check=True)
 env={**os.environ,'NAV_PROFILE':'0'};cache=d/'cache';cache.mkdir()
 oracle={**env,'EMF94_ORACLE':str(R/'tests/emf94/oracle.py')}
 groups=[];raw=classic()
 for n,b in [('classic',raw),('dual',classic(dual=True)),('minimal88',classic(headsize=88,extended=False)),('tall',classic(w=160,h=800,textvalue='TEST',extended=False)),('unicode',classic(textvalue='Élan ☃ 😀'))]:
   p=d/(n+'.EMF');p.write_bytes(b);g=[p]
   for level in (0,1,9):
    p=d/f'{n}-{level}.EMZ';p.write_bytes(gzip.compress(b,compresslevel=level,mtime=0));g.append(p)
   groups.append(g)
 # gzip optional name, comment, FTEXT allowed with same data.
 stream=io.BytesIO()
 with gzip.GzipFile(filename='synthetic.emf',mode='wb',fileobj=stream,mtime=0) as f:f.write(raw)
 gz=stream.getvalue();assert gz[3]&8
 end=gz.index(b'\0',10)+1
 gz=gz[:3]+bytes([gz[3]|16|1])+gz[4:end]+b'test-comment\0'+gz[end:]
 p=d/'classic-name-comment.EMZ';p.write_bytes(gz);groups[0].append(p)
 files=[p for g in groups for p in g]
 S.run([str(exe),'valid',str(cache),*map(str,files)],env=oracle,check=True,timeout=120)
 for g in groups:assert len({payload(p,cache) for p in g})==1
 assert payload(groups[0][0],cache)==payload(groups[1][0],cache)
 print('PASS',len(files),'EMF/EMZ originals and gzip variants, every cold+warm exact; raw/gzip pairs share cache pixels; dual/classic same pixels',flush=True)
 # Refusals go through DecodeThumb and must never reach SetEnhMetaFileBits.
 refuse=d/'refuse-cache';refuse.mkdir();bad={}
 for n,b in bad_cases(raw).items():bad[n+'.EMF']=b;bad[n+'.EMZ']=gzip.compress(b,mtime=0)
 gz=gzip.compress(raw,mtime=0)
 for k in range(len(gz)):bad[f'trunc{k:03}.EMZ']=gz[:k]
 for i in range(8):
  b=bytearray(gz);b[-8+i]^=1;bad[f'trailer{i}.EMZ']=bytes(b)
 for n,b in [('extra-member',gz+gz),('trailing-byte',gz+b'\0'),('deflate-tail',gz[:-8]+b'\0'+gz[-8:]),('size-limit',gz[:-4]+struct.pack('<I',2097153)),('flag-extra',gz[:3]+bytes([gz[3]|4])+gz[4:]),('flag-fhcrc',gz[:3]+bytes([gz[3]|2])+gz[4:]),('flag-reserved',gz[:3]+bytes([gz[3]|128])+gz[4:]),('raw-over-file-cap',raw+bytes(2097153-len(raw)))]:bad[n+('.EMF' if n.startswith('raw-') else '.EMZ')]=b
 paths=[]
 for n,b in bad.items():p=d/n;p.write_bytes(b);paths.append(p)
 q=S.check_output([str(exe),'reject',str(refuse),*map(str,paths)],env=env,text=True,timeout=90)
 assert q.count('meta_calls=0')==len(paths) and not list(refuse.iterdir());print('PASS',len(paths),'pipeline refusals, no GDI calls/no cache writes',flush=True)
 for stage in range(1,7):
  failcache=d/f'fail-{stage}';failcache.mkdir();S.run([str(exe),'fail',str(failcache),str(groups[0][0])],env={**env,'EMF94_FAIL':str(stage)},check=True,timeout=10);assert not list(failcache.iterdir())
 print('PASS 6 injected GDI failures; all selected bitmap/DC/metafile handles released',flush=True)
 # Shared gzip regression through real entry (no GDI).
 legacy=d/'legacy-cache';legacy.mkdir();svg=b'<svg xmlns="http://www.w3.org/2000/svg" width="100" height="70"><rect width="99" height="60" opacity="0.5" fill="#336699"/><circle cx="40" cy="33" r="20" fill="#ffaabb"/></svg>';pairs=[]
 for i,s in enumerate([svg,svg.replace(b'100',b'200'),svg.replace(b'#336699',b'#bb2211')]):
  a=d/f'svg{i}.svg';a.write_bytes(s);g=[a]
  for level in (0,1,9):b=d/f'svg{i}-{level}.svgz';b.write_bytes(gzip.compress(s,compresslevel=level));g.append(b)
  pairs.append(g)
 S.run([str(exe),'legacy',str(legacy),*map(str,[p for g in pairs for p in g])],env=env,check=True,timeout=60)
 for g in pairs:assert len({payload(p,legacy) for p in g})==1
 gz=gzip.compress(svg);bads=[]
 for i,buf in enumerate([gz[:x] for x in range(len(gz))]+[gz+gz,gz[:-8]+b'\0'+gz[-8:],gz[:-4]+struct.pack('<I',2097153),gz[:-4]+struct.pack('<I',len(svg)+1)]):
  p=d/f'svg-bad{i}.svgz';p.write_bytes(buf);bads.append(p)
 q=S.check_output([str(exe),'reject',str(refuse),*map(str,bads)],env=env,text=True,timeout=60)
 assert q.count('meta_calls=0')==len(bads) and not list(refuse.iterdir());print('PASS 12 existing SVG/SVGZ cold+warm; 9 gzip pairwise exact; ',len(bads),'SVGZ malformed refusals',flush=True)
 if len(sys.argv)>1:
  # Private user-supplied original remains in private folder; raw uncompress copy only temp.
  src=P(sys.argv[1]).resolve();rawf=d/'private.emf'
  with gzip.open(src,'rb') as f:b=f.read(2097153)
  assert len(b)<=2097152;rawf.write_bytes(b);c=d/'private-cache';c.mkdir()
  q=S.check_output([str(exe),'valid',str(c),str(src),str(rawf)],env=oracle,text=True,timeout=60)
  assert payload(src,c)==payload(rawf,c)
  print('PRIVATE SAMPLE aggregate only:',q.strip().replace('\n',' | '),'; raw/EMZ cache identical, no private pixels retained in this temp dir.',flush=True)
