"""Numerical reference test only; never used by native executable."""
import numpy as np, pathlib as P, subprocess as S, struct, tempfile, math
import os
D=P.Path(os.environ['JXL_PROBE_DIR']).resolve()
F=P.Path(os.environ['JXL_TEST_FILE']).resolve()
def B(n):
 x=np.arange(n)[:,None];k=np.arange(n)[None,:]
 a=np.cos(np.pi*(2*x+1)*k/(2*n))*np.sqrt(2);a[:,0]=1;return a
def idct(c): return B(c.shape[0])@c@B(c.shape[1]).T
def dct(c): return B(c.shape[0]).T@c@B(c.shape[1])/c.size
def scale(n):
 k=np.arange(n)
 return np.divide(8*np.sin(np.pi*k/(16*n)),np.sin(np.pi*k/(2*n)),out=np.ones(n),where=k!=0)
def natural(x,y):
 cx,cy=max(x,y),min(x,y);ratio=cx//cy;out=[None]*(cx*cy);tail=[]
 for d in range(2*cx*8-1):
  xx=range(max(0,d-cx*8+1),min(d,cx*8-1)+1)
  if d%2:xx=reversed(xx)
  for u in xx:
   v=d-u
   if v%ratio:continue
   v//=ratio
   val=v*cx*8+u
   if u<cx and v<cy:out[v*cx+u]=val
   else:tail.append(val)
 return out+tail
# default library bands, from ISO JPEG XL / libjxl 0.11.1 quant_weights.cc
bands={
0:[[3150,0,-.4,-.4,-.4,-2],[560,0,-.3,-.3,-.3,-.3],[512,-2,-1,0,-1,-2]],
2:[[3840,2560,1280,640,480,300],[960,640,320,180,140,120],[640,320,128,64,32,16]],
5:[[15718.408309825189,-1.025,-.98,-.9012,-.4,-.48819395464,-.421064,-.27],[7305.763681069598,-.8041958212306401,-.7633036457487539,-.55660379990111464,-.49785304658857626,-.43699592683512467,-.40180866526242109,-.27321683125358037],[3803.5317372121504,-3.060733579805728,-2.0413270132490346,-2.0235650159727417,-.5495389509954993,-.4,-.4,-.3]],
6:[[7240.7734393502,-.7,-.7,-.2,-.2,-.2,-.5],[1448.15468787004,-.5,-.5,-.5,-.2,-.2,-.2],[506.854140754517,-1.4,-.2,-.5,-.5,-1.5,-3.6]],
10:[[13844.970764423006,-.971138,-.658,-.42026,-.22712,-.2206,-.226,-.6],[4798.964084220744,-.61125308982767057,-.83770786552491361,-.79014862079498627,-.2692727459704829,-.38272769465388551,-.22924222653091453,-.20719098826199578],[1807.2369467609646,-1.2,-1.2,-.7,-.7,-.7,-.4,-.5]],
12:[[2198.0505560163805,-.96269623020744692,-.76194253026666783,-.6551140670773547],[764.3655248643529,-.92630200888366945,-.9675229603596517,-.27845290869168118],[527.1075735875422,-1.4594385811273854,-1.450082094097871593,-1.5843722511996204]],
18:[[.9*26629.073922049845,-1.025,-.78,-.65012,-.19041574084286472,-.20819395464,-.421064,-.32733845535848671],[.9*9311.3238710010046,-.3041958212306401,-.3633036457487539,-.35660379990111464,-.3443074455424403,-.33699592683512467,-.30180866526242109,-.27321683125358037],[.9*4992.2486445538634,-1.2,-1.2,-.8,-.7,-.7,-.4,-.5]],
19:[[.65*23629.073922049845,-1.025,-.78,-.65012,-.19041574084286472,-.20819395464,-.421064,-.32733845535848671],[.65*8611.3238710010046,-.3041958212306401,-.3633036457487539,-.35660379990111464,-.3443074455424403,-.33699592683512467,-.30180866526242109,-.27321683125358037],[.65*4492.2486445538634,-1.2,-1.2,-.8,-.7,-.7,-.4,-.5]]}
def weight(st,w,h,ch):
 st={7:6,11:10,13:12,20:19}.get(st,st)
 bb=bands[st][ch]
 if st==2:
  a=np.zeros((8,8));a[0,0]=bb[0];a[0,1]=a[1,0]=bb[0];a[1,1]=bb[1]
  a[:2,2:4]=bb[2];a[2:4,:2]=bb[2];a[2:4,2:4]=bb[3]
  a[:4,4:]=bb[4];a[4:,:4]=bb[4];a[4:,4:]=bb[5]
  return a
 if st==12:h,w=4,8
 b=[bb[0]]
 for val in bb[1:]:b.append(b[-1]*((1+val) if val>0 else 1/(1-val)))
 dist=np.hypot(np.arange(h)[:,None]/(h-1),np.arange(w)[None,:]/(w-1))*(len(b)-1)/(math.sqrt(2)+1e-6)
 a=np.exp(np.interp(dist,np.arange(len(b)),np.log(b)))
 if st==12:a=np.repeat(a,2,axis=0)
 return a
def special(st,c):
 if st==2:
  c=c.copy()
  for sz in [2,4,8]:
   n=sz//2;a=c[:n,:n].copy();b=c[:n,n:sz].copy();d=c[n:sz,:n].copy();e=c[n:sz,n:sz].copy()
   c[:sz:2,:sz:2]=a+b+d+e;c[:sz:2,1:sz:2]=a+b-d-e
   c[1:sz:2,:sz:2]=a-b+d-e;c[1:sz:2,1:sz:2]=a-b-d+e
  return c
 if st in [12,13]:
  result=[]
  for j in [0,1]:
   b=c[j::2,:].copy();b[0,0]=c[0,0]+(1 if j==0 else -1)*c[1,0]
   # horizontal half if type 13, vertical half if type12
   res=idct(b if st==12 else b.T)
   result.append(res)
  return np.concatenate(result,axis=0 if st==12 else 1)
 raise AssertionError(st)
def read_sample(f):
 r=S.check_output([D/'header',f,'0','32832']).decode().split();ss=[tuple(map(int,x.split(':'))) for x in r[12:]]
 h,blob=S.check_output([D/'prefix',f]).split(b'\n',1);p=struct.unpack_from('<2I3f5I2f2iQ',blob);cm=blob[336:336+39]
 q=S.run([D/'acmeta',f,*map(str,(*ss[0],p[-1],*ss[1],40,25))],capture_output=True,check=True)
 assert q.stderr.startswith(b'rc 1 ');precision_from_dc=q.stderr.decode().splitlines()[0].split()[3];t,c,n=map(int,q.stderr.decode().splitlines()[1].split()[1::2]);v=np.frombuffer(q.stdout,dtype='<i4')
 dc=v[:3000].reshape(3,25,40).astype(float);m=v[3000+2*c:3000+2*c+t];cfl=v[3000:3000+2*c].reshape(2,4,5);qf=v[3000+2*c+t:3000+2*c+2*t]+1;sharp=v[3000+2*c+2*t:].reshape(25,40)
 q=S.check_output([D/'acglobal',f,*map(str,ss[2]),'orders']);a,b,raw=q.split(b'\n',2);assert a.startswith(b'rc 0 ');mask=int(a.split()[5],16);lh=np.frombuffer(raw,dtype='<u4')
 WX=[1,1,1,1,2,4,1,2,1,4,2,4,1,1,1,1,1,1,8,4,8,16,8,16,32,16,32];HY=[1,1,1,1,2,4,2,1,4,1,4,2,1,1,1,1,1,1,8,8,4,16,16,8,32,32,16]
 ORDER=[0,1,1,1,2,3,4,4,5,5,6,6,1,1,1,1,1,1,7,8,8,9,10,10,11,12,12];sizes=[64,64,256,1024,128,256,512,4096,2048,16384,8192,65536,32768]
 covered=set();i=0;rec=[[],[]];blocks=[[],[]]
 for y in range(25):
  for x in range(40):
   if (x,y) in covered:continue
   st=m[i];w,h=WX[st],HY[st]
   for yy in range(y,y+h):
    for xx in range(x,x+w):covered.add((xx,yy))
   o=ORDER[st];rec[x//32].append((x%32,y,w,h,cm[o],cm[13+o],cm[26+o],0));blocks[x//32].append((x,y,w,h,int(st),int(qf[i]),o));i+=1
 allblocks=[]
 with tempfile.TemporaryDirectory() as td:
  for i in [0,1]:
   rf=P.Path(td)/'records';rf.write_bytes(b''.join(struct.pack('<8I',*r) for r in rec[i]))
   q=S.run([D/'acgroup',f,*map(str,(*ss[2],*ss[i+3])),rf],capture_output=True,check=True);assert q.stderr.startswith(b'AC Group rc 0,')
   scan=np.frombuffer(q.stdout,dtype='<i4');pos=0
   for x,y,w,h,st,qf_,o in blocks[i]:
    size=64*w*h;nat=natural(w,h);base=3*sum(sizes[:o]);a=np.zeros((3,min(w,h)*8,max(w,h)*8))
    for ch in [1,0,2]:
     perm=lh[base+ch*size:base+(ch+1)*size] if mask>>o&1 else np.zeros(size,dtype=int)
     free=list(range(size));order=[nat[free.pop(int(k))] for k in perm]
     a[ch].flat[order]=scan[pos:pos+size];pos+=size
    allblocks.append((x,y,w,h,st,qf_,a))
 precision=int(precision_from_dc)
 return p,dc,cfl,sharp,allblocks,precision
def reconstruct(f):
 p,dc,cfl,sharp,blocks,prec=read_sample(f);scale_dc=65536/p[0]/p[1]/(1<<prec)
 dc=dc[[1,0,2]]*np.array(p[2:5])[:,None,None]*scale_dc
 dc[0]+=dc[1]*(p[10]+p[12]/p[9]);dc[2]+=dc[1]*(p[11]+p[13]/p[9])
 # adaptive DC smoothing reference.
 w1,w2=.20345139757231578,.0334829185968739
 center=dc[:,1:-1,1:-1]
 sm=center*(1-4*(w1+w2))+w1*(dc[:,:-2,1:-1]+dc[:,2:,1:-1]+dc[:,1:-1,:-2]+dc[:,1:-1,2:])+w2*(dc[:,:-2,:-2]+dc[:,:-2,2:]+dc[:,2:,:-2]+dc[:,2:,2:])
 gap=np.max(np.abs(center-sm)/(np.array(p[2:5])[:,None,None]*(65536/p[0]/p[1])),axis=0)
 center+=np.maximum(0,3-4*np.maximum(.5,gap))[None,:,:]*(sm-center)
 out=np.zeros((3,200,320))
 for x,y,w,h,st,qf,a in blocks:
  qbias=np.array([.945349926692846,.929945501082514,.950064896662656])[:,None,None]
  # no zero division
  adjusted=np.where(abs(a)==1,a*qbias,a-np.divide(.145,a,out=np.zeros_like(a),where=a!=0))
  ac=adjusted*np.array([65536/p[0]/qf*.8,65536/p[0]/qf,65536/p[0]/qf])[:,None,None]
  for ch in range(3):ac[ch]/=weight(st,max(w,h)*8,min(w,h)*8,ch)
  ac[0]+=ac[1]*(p[10]+cfl[0,y//8,x//8]/p[9]);ac[2]+=ac[1]*(p[11]+cfl[1,y//8,x//8]/p[9])
  for ch in range(3):
   llf=dct(dc[ch,y:y+h,x:x+w])*scale(h)[:,None]*scale(w)[None,:]
   if st in [2,12,13]:
    ac[ch,0,0]=llf[0,0];res=special(st,ac[ch])
   else:
    # square also transposed (libjxl DCT rows >= cols)
    coeff=ac[ch] if h<w else ac[ch].T
    coeff[:h,:w]=llf
    res=idct(coeff)
   out[ch,y*8:(y+h)*8,x*8:(x+w)*8]=res
 return out,sharp
def rgb(a):
 x,y,b=a
 bias=.0037930732552754493
 l,m,z=[(v+bias**(1/3))**3-bias for v in (y+x,y-x,b)]
 v=np.array([11.0315669*l-9.8669439*m-.164623*z,-3.2541474*l+4.4187704*m-.164623*z,-3.6588513*l+2.712923*m+1.9459282*z])
 v=np.clip(v,0,1);v=np.where(v<.0031308,12.92*v,1.055*v**(1/2.4)-.055)
 return np.rint(v*255).astype(np.int32).transpose(1,2,0)
def gab(a):
 w1,w2=1.1*.104699568,1.1*.055680538
 p=np.pad(a,((0,0),(1,1),(1,1)),mode='symmetric')
 h,w=a.shape[1:];get=lambda y,x:p[:,1+y:1+y+h,1+x:1+x+w]
 return (a+w1*sum(get(y,x) for y,x in [(0,1),(0,-1),(1,0),(-1,0)])+w2*sum(get(y,x) for y in [-1,1] for x in [-1,1]))/(1+4*(w1+w2))
def epf(a,sharp,blocks,gscale):
 qf=np.zeros_like(sharp)
 for x,y,w,h,st,q,co in blocks:qf[y:y+h,x:x+w]=q
 invsigma=1/np.minimum(-1e-4,.46/(gscale/65536*qf*-1.1715728752538099)*sharp/7.)
 h,w=a.shape[1:]; sigma=np.repeat(np.repeat(invsigma,8,axis=0),8,axis=1)
 yy,xx=np.indices((h,w));border=(xx%8==0)|(xx%8==7)|(yy%8==0)|(yy%8==7)
 p=np.pad(a,((0,0),(2,2),(2,2)),mode='symmetric')
 get=lambda y,x:p[:,2+y:2+y+h,2+x:2+x+w]
 total=a.copy();weight=np.ones((h,w));cross=[(0,0),(1,0),(-1,0),(0,1),(0,-1)]
 for dy,dx in cross[1:]:
  sad=sum(abs(get(y,x)-get(y+dy,x+dx)) for y,x in cross)
  sad=(sad*np.array([40,5,3.5])[:,None,None]).sum(axis=0)
  v=np.maximum(0,1+sad*sigma*1.65*np.where(border,2/3,1))
  v[sigma < -3.9052429175]=0
  total+=get(dy,dx)*v
  weight+=v
 return total/weight
a,sharp=reconstruct(F)
ref=np.frombuffer(S.check_output(['ffmpeg','-v','error','-i',F,'-f','rawvideo','-pix_fmt','rgb24','-']),np.uint8).reshape(200,320,3).astype(int)
out=rgb(a);e=abs(out-ref);print('UNFILTERED reference error MAE',e.mean(),'max',e.max(),'PSNR',10*np.log10(255**2/(e**2).mean()))
p,dc,cfl,sharp,blocks,prec=read_sample(F)
for stage,arr in [('GAB',gab(a)),('EPF1',epf(gab(a),sharp,blocks,p[0]))]:
 result=rgb(arr);err=abs(result-ref);print(stage,'MAE',err.mean(),'max',err.max(),'PSNR',10*np.log10(255**2/(err**2).mean()))
 for st in sorted(set(b[4] for b in blocks)):
  v=np.concatenate([err[y*8:(y+h)*8,x*8:(x+w)*8,:].ravel() for x,y,w,h,t,_,_ in blocks if t==st]);print(' strategy',st,'MAE',round(v.mean(),3),'max',v.max())
