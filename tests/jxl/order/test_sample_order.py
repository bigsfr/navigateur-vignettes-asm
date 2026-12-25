"""Private-sample integration test: numeric per-index permutation
comparison for all recovered scan coefficients, not output pixels."""
import subprocess as s,struct,sys,pathlib,runpy,tempfile
D=pathlib.Path(sys.argv[1]).resolve();f=pathlib.Path(sys.argv[2]).resolve();source=pathlib.Path(sys.argv[3]).resolve()
sys.argv=[sys.argv[0],str(D/'order')]
o=runpy.run_path(str(pathlib.Path(__file__).with_name('test_order.py')));compare=o['compare']
WX=[1,1,1,1,2,4,1,2,1,4,2,4,1,1,1,1,1,1,8,4,8,16,8,16,32,16,32];HY=[1,1,1,1,2,4,2,1,4,1,4,2,1,1,1,1,1,1,8,8,4,16,16,8,32,32,16]
ORDER=[0,1,1,1,2,3,4,4,5,5,6,6,1,1,1,1,1,1,7,8,8,9,10,10,11,12,12];sizes=[64,64,256,1024,128,256,512,4096,2048,16384,8192,65536,32768]
r=s.check_output([source/'probe',f,'0','32832']).decode().split();ss=[tuple(map(int,x.split(':'))) for x in r[12:]]
assert r[1:3]==['320','200'] and r[4:6]==['2','1']
h,blob=s.check_output([D/'prefix',f]).split(b'\n',1);p=struct.unpack_from('<2I3f5I2f2iQ',blob);cm=blob[336:336+39];assert p[5:9]==(1,1,39,15)
q=s.run([D/'acmeta',f,*map(str,(*ss[0],p[-1],*ss[1],40,25))],capture_output=True,check=True)
assert q.stderr.startswith(b'rc 1 ');t,c,n=map(int,q.stderr.decode().splitlines()[1].split()[1::2]);v=struct.unpack('<%di'%(len(q.stdout)//4),q.stdout)[3000:];m=v[2*c:2*c+t]
q=s.check_output([D/'acglobal',f,*map(str,ss[2]),'orders']);a,b,raw=q.split(b'\n',2);assert a.startswith(b'rc 0 ');mask=int(a.split()[5],16);lh=struct.unpack('<393984I',raw)
covered=set();i=0;rec=[[],[]];orders=[[],[]]
for y in range(25):
 for x in range(40):
  if (x,y) in covered:continue
  st=m[i];i+=1
  for yy in range(y,y+HY[st]):
   for xx in range(x,x+WX[st]):
    assert (xx,yy) not in covered;covered.add((xx,yy))
  o=ORDER[st];rec[x//32].append((x%32,y,WX[st],HY[st],cm[o],cm[13+o],cm[26+o],0));orders[x//32].append(o)
count=0
with tempfile.TemporaryDirectory() as td:
 for i in range(2):
  rfile=pathlib.Path(td)/'records';rfile.write_bytes(b''.join(struct.pack('<8I',*r) for r in rec[i]))
  q=s.run([D/'acgroup',f,*map(str,(*ss[2],*ss[i+3])),rfile],capture_output=True,check=True);assert q.stderr.startswith(b'AC Group rc 0,')
  scan=struct.unpack('<%di'%(len(q.stdout)//4),q.stdout);pos=0
  for r,o in zip(rec[i],orders[i]):
   x,y=r[2:4];size=64*x*y;assert size==sizes[o];base=3*sum(sizes[:o])
   for channel in [1,0,2]: # stream Y X B, orders indexed X Y B
    start=base+channel*size;adaptive=bool(mask>>o&1)
    perm=lh[start:start+size] if adaptive else [0]*size
    got=compare(x,y,perm,scan[pos:pos+size],adaptive)
    assert sum(a!=0 for a in got)==sum(a!=0 for a in scan[pos:pos+size])
    count+=size;pos+=size
  assert pos==len(scan)
assert count==192000
print('PASS sample: 192000 frequency positions NASM versus independent permutation')
