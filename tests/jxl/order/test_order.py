"""Numerical comparison of NASM natural orders and Lehmer scattering."""
import subprocess as s,struct,random,sys,pathlib
exe=pathlib.Path(sys.argv[1]).resolve();r=random.Random(3017)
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
def compare(x,y,lh,scan,adaptive):
 n=64*x*y;ref=natural(x,y)
 a=struct.unpack('<%dI'%n,s.check_output([exe,str(x),str(y),'0']))
 assert list(a)==ref and sorted(a)==list(range(n)),(x,y)
 free=list(range(n));expect=[None]*n
 for i,val in enumerate(scan):expect[ref[free.pop(lh[i])]]=val
 got=struct.unpack('<%di'%n,s.check_output([exe,str(x),str(y),'1' if adaptive else '2'],input=struct.pack('<%dI'%n,*lh)+struct.pack('<%di'%n,*scan)))
 assert list(got)==expect
 return got
for x,y in [(1,1),(2,2),(4,4),(1,2),(1,4),(2,4),(8,8),(4,8),(16,16),(8,16),(32,32),(16,32)]:
 n=64*x*y;scan=[r.randrange(-300,301) for _ in range(n)]
 for adaptive in [False,True]:
  if adaptive and n>4096:continue
  lh=[r.randrange(n-i) if adaptive else 0 for i in range(n)]
  compare(x,y,lh,scan,adaptive)
 print('PASS natural geometry and scattering',x,y,n)
