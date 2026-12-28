#!/usr/bin/env python3
"""OpenEXR actual NASM strict scanline ZIP/ZIPS + raw fallback. Synthetic only.
Usage: python tests/exr_zip93/test.py /path/to/V92-sources
Requires FFmpeg for independent real encodes; no external runtime dependencies.
"""
from pathlib import Path as P
import os,subprocess as S,sys,tempfile,struct as st,math,zlib,random,importlib.util
R=P(__file__).resolve().parents[2];B=P(sys.argv[1]).resolve();H=P(__file__).resolve().parent;nasm=os.environ.get('NASM','nasm')
def header(data):
 p=8;q={}
 while data[p]:
  e=data.index(0,p);key=data[p:e].decode();p=e+1;e=data.index(0,p);typ=data[p:e].decode();p=e+1;n=st.unpack_from('<I',data,p)[0];p+=4;q[key]=(p,n,typ);p+=n
 return p+1,q
def chunks(data):
 p,a=header(data);comp=data[a['compression'][0]];x,y,X,Y=st.unpack_from('<4i',data,a['dataWindow'][0]);h=Y-y+1; step=16 if comp==3 else 1;cnt=(h+step-1)//step;ofs=st.unpack_from('<'+'Q'*cnt,data,p);return p,a,[(o,st.unpack_from('<2i',data,o)) for o in ofs]
def make(w,h,typ,gray,comp,order=0,origin=(0,0),noise=False,bad_stream=None):
 chans=['Y'] if gray else ['B','G','R'];samplefmt='e' if typ==1 else 'f';size=2 if typ==1 else 4;x,y=origin;win=st.pack('<4i',x,y,x+w-1,y+h-1)
 def attr(name,t,val):return name.encode()+b'\0'+t.encode()+b'\0'+st.pack('<I',len(val))+val
 ch=b''.join(n.encode()+b'\0'+st.pack('<iB3xii',typ,0,1,1) for n in chans)+b'\0'
 a=st.pack('<II',20000630,2)+attr('channels','chlist',ch)+attr('compression','compression',bytes([comp]))+attr('dataWindow','box2i',win)+attr('displayWindow','box2i',win)+attr('lineOrder','lineOrder',bytes([order]))+attr('pixelAspectRatio','float',st.pack('<f',1.0))+attr('screenWindowCenter','v2f',st.pack('<2f',0,0))+attr('screenWindowWidth','float',st.pack('<f',1.0))+b'\0'
 vals=[-0.1,0,0.0004,0.015625,0.042,0.125,0.25,0.5,0.75,0.875,1,2,float('inf'),float('nan')];rng=random.Random(93888+w+h+typ);rows=[]
 for Y in range(h):
  p=[]
  for i in range(len(chans)):
   for X in range(w):
    if noise:p.append(rng.randbytes(size))
    else:p.append(st.pack('<'+samplefmt,vals[(X//5+Y//3+i*5)%len(vals)]))
  rows.append(b''.join(p))
 step=16 if comp==3 else 1;packs=[];modes=[]
 for j in range(0,h,step):
  raw=b''.join(rows[j:j+step]);payload=raw
  if comp:
   sw=raw[::2]+raw[1::2];delta=bytes([sw[0]])+bytes((sw[i]-sw[i-1]+128)&255 for i in range(1,len(sw)));z=zlib.compress(delta,6)
   if len(z)<len(raw):payload=z
   if bad_stream is not None and j==0:
    assert len(z)+5<len(raw)
    if bad_stream=='adler':payload=z[:-1]+bytes([z[-1]^1])
    elif bad_stream=='trailing':payload=z[:-4]+b'\x00'+z[-4:]
    elif bad_stream=='short':payload=zlib.compress(delta[:-2])
    elif bad_stream=='long':payload=zlib.compress(delta+b'\x80\x80')
   modes.append(len(payload)==len(raw))
  packs.append(st.pack('<ii',y+j,len(payload))+payload)
 offsets=[0]*len(packs);body=[];p=len(a)+len(packs)*8
 for i in (range(len(packs)) if order==0 else reversed(range(len(packs)))):offsets[i]=p;p+=len(packs[i]);body.append(packs[i])
 return a+st.pack('<'+'Q'*len(packs),*offsets)+b''.join(body),modes
with tempfile.TemporaryDirectory(prefix='exr93-') as name:
 d=P(name)
 def build(base,path):
  obj=path.with_suffix('.o');S.run([nasm,'-f','elf64','-I',str(base)+'/',str(H/'guard.asm'),'-o',str(obj)],cwd=base,check=True);S.run(['cc','-O2','-Wall','-Wextra','-Werror','-no-pie',str(H/'guard.c'),str(obj),'-o',str(path)],check=True)
 old=d/'v92';new=d/'v93';build(B,old);build(R,new)
 def decode(data,exe=new,oc=32*1024*1024,wc=16*1024*1024,budget=0):
  f=d/'fixture.exr';o=d/'out.bin';f.write_bytes(data);S.run([str(exe),str(f),str(o),str(oc),str(wc),str(budget)],check=True,timeout=10);b=o.read_bytes();return st.unpack('<8Q',b[:64]),b[64:]
 true=manual=packed=raw_chunks=refused=0;worst=0
 # Real encodings by FFmpeg are an independent source. Compare compressed,
 # newly-decoded plain, and original V92 exact (same source values).
 spec=importlib.util.spec_from_file_location('exr76',R/'tests/modern76/exr.py');ref=importlib.util.module_from_spec(spec);spec.loader.exec_module(ref)
 for w,h in [(1,1),(3,15),(9,16),(31,17),(161,31),(160,160)]:
  for fmt in ('grayf32le','gbrpf32le'):
   for t in ('half','float'):
    raw=ref.fixture(fmt,t,w,h,'none');rh,rp=decode(raw,old);nh,np=decode(raw);assert rh[0]==nh[0]==1 and rp==np and rh[1:5]==nh[1:5]==(w,h,w,h)
    for comp in ('zip1','zip16'):
     f=ref.fixture(fmt,t,w,h,comp);oh,op=decode(f,old);assert oh[0]!=1
     hh,pix=decode(f);assert hh[:5]==(1,w,h,w,h) and pix==rp,(fmt,t,w,h,comp,hh)
     exp=ref.oracle(f,fmt,w,h);assert len(exp)==len(pix);err=max(abs(a-b) for a,b in zip(pix,exp));assert err<=1;worst=max(worst,err);true+=1
 print('FFmpeg genuine ZIPS/ZIP %d exact vs V92 plain; independent sRGB max difference %d'%(true,worst),flush=True)
 # Independent byte-shuffle/zlib encoder, arbitrary origin and reverse physical order.
 for w,h in [(1,1),(1,17),(3,16),(7,33),(19,31),(64,19),(160,17),(129,48)]:
  for typ in (1,2):
   for gray in (True,False):
    for order in (0,1):
     for noise in (False,True):
      origin=(-19,-27) if order else (41,57);base,_=make(w,h,typ,gray,0,order,origin,noise);hh,expected=decode(base,old);assert hh[0]==1
      for comp in (2,3):
       f,modes=make(w,h,typ,gray,comp,order,origin,noise);hh,pix=decode(f);assert hh[:5]==(1,w,h,w,h) and pix==expected,(w,h,typ,gray,order,noise,comp,hh);manual+=1;packed+=modes.count(False);raw_chunks+=modes.count(True)
 print('Independent layouts %d exact; %d compressed and %d raw fallback chunks (origin, reverse, partial last block)'%(manual,packed,raw_chunks),flush=True)
 # Caps are exact and exercised with guard pages; budget failure must refuse.
 f,_=make(67,35,2,False,3);hh,pix=decode(f);n=67*35*4;need=hh[5];assert need==((67*3*4*16+15)&~15)*2+8192
 assert decode(f,oc=n-1,wc=need)[0][0]==2 and decode(f,oc=n,wc=need-1)[0][0]==3 and decode(f,oc=n,wc=need)[1]==pix
 assert decode(f,oc=n,wc=need,budget=1)[0][0]==0
 # Mutation cases: truncated header/stream, invalid table, wrong y, payload count, checksum/trailing exactness.
 off,attrs,cc=chunks(f);start=cc[0][0]
 bad=[f[:n] for n in (0,4,7,8,off-1,off,off+1,start+7,len(f)-1,len(f)//2)]
 for pos,val,fmt in [(off,off-1,'Q'),(off,(1<<64)-1,'Q'),(off+8,start,'Q'),(start,1234,'i'),(start+4,0,'I'),(start+4,5,'I'),(start+4,0x7fffffff,'I'),(attrs['compression'][0],1,'B'),(attrs['lineOrder'][0],2,'B'),(attrs['channels'][0]+12,2,'I')]:
  m=bytearray(f);st.pack_into('<'+fmt,m,pos,val);bad.append(bytes(m))
 for b in ('adler','trailing','short','long'):bad.append(make(67,35,2,False,3,bad_stream=b)[0])
 for b in bad:assert decode(b)[0][0]!=1;refused+=1
 # Fuzz mutated valid payload/header. Exact semantics for valid stream not asserted; all bounds guarded.
 rng=random.Random(93);mut=0
 for _ in range(180):
  m=bytearray(f);m[rng.randrange(len(m))]^=rng.randrange(1,256);rc=decode(bytes(m),oc=n,wc=need)[0][0];assert rc in (0,1,2,3);mut+=1
 print('PASS %d structural/checksum refusals, %d guarded mutations, exact out/work cap -1 and budget'%(refused,mut))
