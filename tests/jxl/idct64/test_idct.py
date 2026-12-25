import math,random,subprocess as s,struct,sys
r=random.Random(3017)
def basis(n):return [[1. if k==0 else math.sqrt(2)*math.cos(math.pi*k*(2*x+1)/(2*n)) for k in range(n)] for x in range(n)]
for w,h in [(32,32),(32,64),(64,32),(64,64)]:
 bw,bh=basis(w),basis(h)
 for case in range(3):
  v=[0.]*(w*h)
  if case==0:v[0]=.25
  elif case==1:v[0]=.25;v[w+2]=.04
  else:v=[r.uniform(-.01,.01) for _ in v]
  raw=struct.pack('<%df'%len(v),*v);v=struct.unpack('<%df'%len(v),raw)
  mid=[[sum(v[y*w+k]*bw[x][k] for k in range(w)) for x in range(w)] for y in range(h)]
  ref=[sum(mid[k][x]*bh[y][k] for k in range(h)) for y in range(h) for x in range(w)]
  got=struct.unpack('<%df'%len(v),s.check_output([sys.argv[1],str(w),str(h)],input=raw))
  err=max(abs(a-b) for a,b in zip(ref,got))
  assert err<3e-6,(w,h,case,err)
  print('PASS',w,h,case,err)
