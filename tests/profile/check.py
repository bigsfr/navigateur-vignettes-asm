"""Actual DecodeThumb pipeline under POSIX Win32 ABI shims, no GUI claims."""
import os,pathlib as P,tempfile,subprocess as S,sys,re,shutil,contextlib,statistics
import numpy as np
from PIL import Image,ImageDraw
R=P.Path(__file__).resolve().parents[2]
with (contextlib.nullcontext(sys.argv[1]) if len(sys.argv)>1 else tempfile.TemporaryDirectory()) as td:
 d=P.Path(td).resolve();d.mkdir(exist_ok=True,parents=True);o=d/'probe.o'
 if '--reuse' not in sys.argv:S.run(['nasm','-f','elf64','-I',str(R)+'/',str(R/'tests/profile/probe.asm'),'-o',str(o)],cwd=R,check=True)
 # Fail loudly if an unimplemented Windows call is reached. Only the exact
 # application path needed for synthetic decode/cache is exercised.
 c=R/'tests/profile/probe.c'
 # Use defined C object symbols instead of fragile regex.
 S.run(['cc','-O2','-Wall','-Werror','-pthread','-c',str(c),'-o',str(d/'probe-c.o')],check=True)
 defs={l.split()[-1] for l in S.check_output(['nm','--defined-only',str(d/'probe-c.o')],text=True).splitlines() if l.strip()}
 und={l.split()[-1] for l in S.check_output(['nm','-u',str(o)],text=True).splitlines() if l.strip()}
 (d/'stubs.c').write_text('#include <stdlib.h>\n#include <stdio.h>\n#include <stdint.h>\n'+'\n'.join(f'__attribute__((ms_abi)) uintptr_t {n}(void){{fprintf(stderr,"unexpected Win32 shim: {n}\\n");abort();}}' for n in sorted(und-defs)))
 S.run(['cc','-O2','-pthread','-no-pie',str(d/'probe-c.o'),str(d/'stubs.c'),str(o),'-o',str(d/'test')],check=True)
 fixtures=d/'fixtures';fixtures.mkdir(exist_ok=True);paths=[]
 for i,(w,h) in enumerate([(320,200),(1920,1080),(3840,2160)]):
  x=np.arange(w)[None,:];y=np.arange(h)[:,None];a=np.empty((h,w,3),np.uint8)
  a[:,:,0]=(x*255//w+y//37)%256;a[:,:,1]=(y*255//h+x//61)%256;a[:,:,2]=((x//13+y//17)%2)*180+35
  im=Image.fromarray(a,'RGB');ImageDraw.Draw(im).text((w//3,h//3),'Profil 0123456789',fill=(0,0,0))
  for ext,kw in [('png',{}),('jpg',{'quality':85}),('webp',{'lossless':True}),('bmp',{}),('gif',{})]:
   p=fixtures/f'{i}.{ext}';(im.resize((320+i*32,200+i*20)) if ext=='gif' else im).save(p,**kw);paths.append(p)
  p=fixtures/f'{i}.svg';p.write_text(f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}"><rect width="{w}" height="{h}" fill="#9ad"/><circle cx="{w//2}" cy="{h//2}" r="{h//3}" fill="red"/></svg>');paths.append(p)
 # Synthetic 4K JXL reduced preview from prior cloud fixture if supplied; else generate.
 j=R.parent/'thumbnail-candidate/synthetic-4k-e7-d4.jxl'
 if not j.exists():
  x=np.arange(3840)[None,:];y=np.arange(2160)[:,None]
  rgb=np.stack([np.broadcast_to(x*220//3840+15,(2160,3840)),np.broadcast_to(y*220//2160+15,(2160,3840)),(x//71+y//53)%2*70+90],-1).astype(np.uint8)
  pp=fixtures/'jxl.ppm';Image.fromarray(rgb,'RGB').save(pp);j=fixtures/'synthetic.jxl'
  S.run(['cjxl',str(pp),str(j),'-e','7','-d','4','--epf=1','--modular=0','--group_order=0','--num_threads=2'],check=True,capture_output=True)
 paths.append(j)
 digests=[];times={'0':[[],[]],'1':[[],[]]};seen=set()
 for mode in ('0','1','1','0','0','1'):
  cache=P.Path(tempfile.mkdtemp(prefix=f'cache-{mode}-',dir=d))
  env=os.environ.copy();env['NAV_PROFILE']=mode
  q=S.run([str(d/'test'),str(cache),*[str(x) for x in paths]],text=True,capture_output=True,env=env,timeout=60)
  print('PROFILE',mode,flush=True)
  if mode not in seen or q.returncode:print(q.stdout,flush=True);seen.add(mode)
  else:print('\n'.join(l for l in q.stdout.splitlines() if l.startswith('pass ') or 'digest' in l),flush=True)
  if q.returncode:print(q.stderr,flush=True);raise SystemExit(q.returncode)
  digests.append(re.search(r'digest ([a-f0-9]+)',q.stdout).group(1))
  for phase,cpu in re.findall(r'pass (\d) wall_ms [\d.]+ cpu_ms ([\d.]+)',q.stdout):times[mode][int(phase)].append(float(cpu))
 assert len(set(digests))==1
 print('profile off/on: exact same cold/warm output digest')
 print('3 paired process CPU median cold off/on, warm off/on:',*[round(statistics.median(times[m][phase]),3) for phase in range(2) for m in ('0','1')])
