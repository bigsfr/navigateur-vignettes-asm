"""AC metadata probe with independent geometry and padding checks."""
import collections,pathlib,subprocess as s,struct,tempfile,sys
D=pathlib.Path(sys.argv[1]).resolve(); source=pathlib.Path(sys.argv[2]).resolve()
WX=[1,1,1,1,2,4,1,2,1,4,2,4,1,1,1,1,1,1,8,4,8,16,8,16,32,16,32]
HY=[1,1,1,1,2,4,2,1,4,1,4,2,1,1,1,1,1,1,8,8,4,16,16,8,32,32,16]
def get(path):
 r=s.check_output([source/'probe',path,'0','32832']).decode().split()
 assert r[0]=='1' and r[1:3]==['320','200'] and r[4:6]==['2','1']
 ss=[tuple(map(int,x.split(':'))) for x in r[12:]]
 h,blob=s.check_output([D/'prefix',path]).split(b'\n',1);p=struct.unpack_from('<2I3f5I2f2iQ',blob)
 q=s.run([D/'acmeta',path,*map(str,(*ss[0],p[-1],*ss[1],40,25))],capture_output=True,check=True)
 assert q.stderr.startswith(b'rc 1 '),q.stderr
 line=q.stderr.decode().splitlines()[1].split()
 t,c,n=map(int,line[1::2]);off,size=ss[1];assert size*8>=n and size*8-n<8
 data=path.read_bytes()[off:off+size];assert int.from_bytes(data,'little')>>n==0
 v=struct.unpack('<%di'%(len(q.stdout)//4),q.stdout)[3000:]
 assert c==20 and len(v)==2*c+2*t+1000
 m=v[2*c:2*c+t];qf=v[2*c+t:2*c+2*t];sh=v[2*c+2*t:]
 assert min(sh)>=0 and max(sh)<8
 covered=set();i=0
 for y in range(25):
  for x in range(40):
   if (x,y) in covered:continue
   st=m[i];i+=1
   assert 0<=st<27 and x+WX[st]<=min(40,32*(x//32+1)) and y+HY[st]<=min(25,32*(y//32+1))
   for yy in range(y,y+HY[st]):
    for xx in range(x,x+WX[st]):
     assert (xx,yy) not in covered;covered.add((xx,yy))
 assert i==t and len(covered)==1000
 print('PASS metadata:',t,'transforms, 1000 blocks,',c,'tiles, qf',min(qf)+1,max(qf)+1,'strategies',sorted(collections.Counter(m).items()),'sharpness',sorted(collections.Counter(sh).items()),'padding',size*8-n)
with tempfile.TemporaryDirectory() as t:
 for c in [(0,0,0),(128,128,128),(220,40,60),(10,200,30),(50,70,230)]:
  f=pathlib.Path(t)/'solid.ppm'; f.write_bytes(b'P6\n320 200\n255\n'+bytes(c)*64000);out=f.with_suffix('.jxl')
  s.run(['cjxl',f,out,'-d','1','-e','3'],check=True,capture_output=True)
  get(out)
 for path in sys.argv[3:]:
  get(pathlib.Path(path))
