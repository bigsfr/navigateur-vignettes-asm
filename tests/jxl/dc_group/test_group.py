"""Generate five constant RGB images. Compare DC reconstruction with libjxl.
No pixel output in NASM candidate, and not a test of normal AC reconstruction."""
import pathlib,subprocess as s,struct,tempfile,sys
D=pathlib.Path(sys.argv[1]).resolve(); source=pathlib.Path(sys.argv[2]).resolve()
def rgb(x,y,b):
 bias=.0037930732552754493
 l,m,z=[(v+bias**(1/3))**3-bias for v in (y+x,y-x,b)]
 v=[11.0315669*l-9.8669439*m-.164623*z,-3.2541474*l+4.4187704*m-.164623*z,-3.6588513*l+2.712923*m+1.9459282*z]
 return [round(255*min(1,max(0,12.92*q if q<.0031308 else 1.055*q**(1/2.4)-.055))) for q in v]
def get(path):
 r=s.check_output([source/'probe',path,'0','32832']).decode().split()
 assert r[0]=='1' and r[1:3]==['320','200'] and r[4:6]==['2','1']
 ss=[tuple(map(int,x.split(':'))) for x in r[12:]]
 h,blob=s.check_output([D/'prefix',path]).split(b'\n',1);p=struct.unpack_from('<2I3f5I2f2iQ',blob)
 q=s.run([D/'dcgroup',path,*map(str,(*ss[0],p[-1],*ss[1],40,25))],capture_output=True,check=True)
 assert q.stderr.startswith(b'rc 1 ') and len(q.stdout)==12000
 v=struct.unpack('<3000i',q.stdout);prec=int(q.stderr.split()[3]);scale=65536/p[0]/p[1]/(1<<prec)
 return v,p,scale,q.stderr.decode().strip()
with tempfile.TemporaryDirectory() as t:
 for c in [(0,0,0),(128,128,128),(220,40,60),(10,200,30),(50,70,230)]:
  f=pathlib.Path(t)/'solid.ppm'; f.write_bytes(b'P6\n320 200\n255\n'+bytes(c)*64000);out=f.with_suffix('.jxl')
  s.run(['cjxl',f,out,'-d','1','-e','3'],check=True,capture_output=True)
  v,p,sc,_=get(out)
  assert all(len(set(v[i*1000:(i+1)*1000]))==1 for i in range(3))
  y=v[0]*p[3]*sc;x=v[1000]*p[2]*sc+y*(p[10]+p[12]/p[9]);b=v[2000]*p[4]*sc+y*(p[11]+p[13]/p[9])
  color=rgb(x,y,b)
  raw=s.check_output(['ffmpeg','-v','error','-i',out,'-f','rawvideo','-pix_fmt','rgb24','-'],timeout=10)
  err=max(abs(raw[i]-color[i%3]) for i in range(len(raw)))
  assert err<=1,(c,err)
  print('PASS solid RGB',c,'maximum reference output difference',err)
 for path in sys.argv[3:]:
  v,p,sc,sts=get(pathlib.Path(path));print('PASS separate DC section, 3000 int32 coefficients:',sts)
