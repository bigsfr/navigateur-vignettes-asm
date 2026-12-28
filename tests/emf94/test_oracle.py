"""Local independent vector raster oracle (test only), synthetic fixtures."""
from pathlib import Path as P
import os,subprocess as S,tempfile,hashlib
from fixtures import classic
from PIL import Image
import numpy as np
R=P(__file__).resolve().parents[2];nasm=os.environ.get('NASM','nasm')
def render(p,out,profile,w):
 env={**os.environ,'INKSCAPE_PROFILE_DIR':str(profile)};S.run(['inkscape',str(p),'--export-type=png',f'--export-filename={out}',f'--export-width={w}'],env=env,stdout=S.DEVNULL,stderr=S.DEVNULL,timeout=20,check=True)
 return np.asarray(Image.open(out).convert('RGBA'))
with tempfile.TemporaryDirectory(prefix='emf94-oracle-') as name:
 d=P(name);exe=d/'sanitize';obj=d/'sanitize.o';S.run([nasm,'-f','elf64','-I',str(R)+'/',str(R/'tests/emf94/sanitize.asm'),'-o',str(obj)],cwd=R,check=True);S.run(['cc','-O2','-Wall','-Wextra','-no-pie',str(R/'tests/emf94/sanitize.c'),str(obj),'-o',str(exe)],check=True)
 variants=[('classic',classic()),('dual',classic(dual=True)),('minimal88',classic(headsize=88,extended=False)),('tall',classic(w=160,h=800,textvalue='TEST',extended=False)),('unicode',classic(textvalue='Élan ☃ 😀'))]
 total=0
 for n,b in variants:
   p=d/(n+'.emf');q=d/(n+'-safe.emf');p.write_bytes(b);v=S.check_output([str(exe),str(p),str(q),'1'],text=True,timeout=2);assert v.startswith('1 ')
   a=render(p,d/'orig.png',d/'profile',320);z=render(q,d/'safe.png',d/'profile',320);assert a.shape==z.shape
   eq=int(np.all(a==z,axis=2).sum());pix=a.shape[0]*a.shape[1];assert eq==pix,(n,eq,pix);assert np.any(a[:,:,3]>0),n
   print(n,'RGBA exact',eq,'/',pix,flush=True);total+=pix
 print('PASS 5 synthetic native EMF original vs sanitized vector renders:',total,'exact pixels (independent Inkscape, NOT Windows GDI)')
