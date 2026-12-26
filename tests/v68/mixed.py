"""2000 synthetic common-format file entries, exact cold/warm actual
DecodeThumb and owned cache snapshots, POSIX Win64 ABI shims. No UI claims.
Usage: python tests/v68/mixed.py [baseline source root] [synthetic DC JXL].
"""
import os,pathlib as P,subprocess as S,tempfile,sys,re
from PIL import Image,ImageDraw
R=P.Path(__file__).resolve().parents[2];baseline=P.Path(sys.argv[1]).resolve();jxl=P.Path(sys.argv[2]).resolve()
with tempfile.TemporaryDirectory() as td:
 d=P.Path(td);fixtures=d/'fixtures';fixtures.mkdir();pool=d/'pool';pool.mkdir()
 im=Image.new('RGBA',(320,240),(0,0,0,0));dr=ImageDraw.Draw(im);dr.rectangle((12,12,100,200),fill=(0,0,0,255));dr.ellipse((100,25,240,200),fill=(230,100,20,128));dr.rectangle((230,60,310,220),fill=(12,180,210,255))
 im.save(pool/'fixture.png');im.convert('RGB').save(pool/'fixture.jpg',quality=90);im.save(pool/'fixture.webp',lossless=True);im.save(pool/'fixture.gif',transparency=0);im.convert('RGB').save(pool/'fixture.bmp');im.resize((64,64)).save(pool/'fixture.ico')
 (pool/'fixture.svg').write_text('<svg xmlns="http://www.w3.org/2000/svg" width="320" height="240"><rect width="100" height="200" fill="black"/><circle cx="160" cy="120" r="95" opacity="0.5" fill="#993366"/></svg>')
 (pool/'fixture.jxl').write_bytes(jxl.read_bytes())
 exts=['png','jpg','webp','gif','bmp','ico','svg','jxl'];paths=[]
 for k in range(2000):
  ext=exts[k%8];p=fixtures/f'{k:04}.{ext}';os.link(pool/f'fixture.{ext}',p);paths.append(p)
 digests=[]
 for root,mode in [(baseline,'fixed'),(R,'adaptive')]:
  o=d/(mode+'.o');src=d/(mode+'.c');a=d/(mode+'.asm')
  # temporary C includes repository-profile test shim with absolute path
  src.write_text((R/'tests/v68/mixed.c').read_text().replace('../profile/probe.c',str(root/'tests/profile/probe.c')))
  a.write_text((R/'tests/v68/mixed.asm').read_text())
  flags=['-DADAPTIVE=1'] if mode=='adaptive' else []
  S.run(['nasm','-f','elf64',*flags,'-I',str(root)+'/',str(a),'-o',str(o)],cwd=root,check=True)
  c=d/(mode+'-c.o');S.run(['cc','-O2','-pthread',*flags,'-c',str(src),'-o',str(c)],check=True)
  defs={l.split()[-1] for l in S.check_output(['nm','--defined-only',str(c)],text=True).splitlines() if l.strip()}
  und={l.split()[-1] for l in S.check_output(['nm','-u',str(o)],text=True).splitlines() if l.strip()}
  stub=d/'stubs.c';stub.write_text('#include <stdlib.h>\n#include <stdio.h>\n#include <stdint.h>\n'+'\n'.join(f'__attribute__((ms_abi)) uintptr_t {n}(void){{fprintf(stderr,"unexpected Win32 shim: {n}\\n");abort();}}' for n in sorted(und-defs)))
  exe=d/mode;S.run(['cc','-O2','-pthread','-no-pie',str(c),str(stub),str(o),'-o',str(exe)],check=True)
  cache=d/(mode+'-cache');cache.mkdir();q=S.run([str(exe),str(cache),*map(str,paths)],env=dict(os.environ,NAV_PROFILE='0'),capture_output=True,text=True,timeout=180)
  print(mode,flush=True);print(q.stdout,flush=True)
  if q.returncode:print(q.stderr);raise SystemExit(q.returncode)
  digests.extend(re.findall(r'digest ([a-f0-9]{16})',q.stdout))
  print('cache normal bytes',sum(p.stat().st_size for p in cache.glob('*.v18')),'DC bytes',sum(p.stat().st_size for p in cache.glob('*.jdc')),flush=True)
  if mode=='adaptive':
   # Exercise profile request-generation unit tests on same benchmark binary
   # (profile on changes telemetry only; no GUI paint performed in this test).
   cache2=d/'adaptive-profile';cache2.mkdir()
   q=S.run([str(exe),str(cache2),*map(str,paths)],env=dict(os.environ,NAV_PROFILE='1'),capture_output=True,text=True,timeout=180)
   print('adaptive profile enabled');print(q.stdout)
   if q.returncode:print(q.stderr);raise SystemExit(q.returncode)
   digests.extend(re.findall(r'digest ([a-f0-9]{16})',q.stdout))
 assert len(digests)==6 and len(set(digests))==1
 print('PASS 2000 mixed x 2 passes x 2 builds plus PROFILE enabled, exact all digests')
