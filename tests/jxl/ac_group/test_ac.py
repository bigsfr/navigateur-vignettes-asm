"""Generate original test inputs and recover scan-order coefficients.
The Python test validates metadata geometry, computes block context
IDs, and provides record descriptors to the NASM probe. No images are
emitted. AC scan coefficients are not yet positions in DCT frequency space."""
import subprocess as s,struct,pathlib,tempfile,sys
D=pathlib.Path(sys.argv[1]).resolve(); source=pathlib.Path(sys.argv[2]).resolve()
WX=[1,1,1,1,2,4,1,2,1,4,2,4,1,1,1,1,1,1,8,4,8,16,8,16,32,16,32]
HY=[1,1,1,1,2,4,2,1,4,1,4,2,1,1,1,1,1,1,8,8,4,16,16,8,32,32,16]
ORDER=[0,1,1,1,2,3,4,4,5,5,6,6,1,1,1,1,1,1,7,8,8,9,10,10,11,12,12]
def get(path,temp):
 r=s.check_output([source/'probe',path,'0','32832']).decode().split()
 assert r[0]=='1' and r[1:3]==['320','200'] and r[4:6]==['2','1']
 ss=[tuple(map(int,x.split(':'))) for x in r[12:]]
 h,blob=s.check_output([D/'prefix',path]).split(b'\n',1)
 p=struct.unpack_from('<2I3f5I2f2iQ',blob)
 assert p[5:9]==(1,1,39,15)
 cm=blob[336:336+39]
 q=s.run([D/'acmeta',path,*map(str,(*ss[0],p[-1],*ss[1],40,25))],capture_output=True,check=True)
 assert q.stderr.startswith(b'rc 1 '),q.stderr
 line=q.stderr.decode().splitlines()[1].split()
 t,c,n=map(int,line[1::2]);off,size=ss[1];assert size*8>=n and size*8-n<8
 data=path.read_bytes()[off:off+size];assert int.from_bytes(data,'little')>>n==0
 v=struct.unpack('<%di'%(len(q.stdout)//4),q.stdout)[3000:]
 assert c==20 and len(v)==2*c+2*t+1000
 m=v[2*c:2*c+t];sh=v[2*c+2*t:];assert min(sh)>=0 and max(sh)<8
 covered=set();i=0; rec=[[],[]]
 for y in range(25):
  for x in range(40):
   if (x,y) in covered:continue
   st=m[i];i+=1
   assert 0<=st<27 and x+WX[st]<=min(40,32*(x//32+1)) and y+HY[st]<=min(25,32*(y//32+1))
   for yy in range(y,y+HY[st]):
    for xx in range(x,x+WX[st]):
     assert (xx,yy) not in covered;covered.add((xx,yy))
   o=ORDER[st];rec[x//32].append((x%32,y,WX[st],HY[st],cm[o],cm[13+o],cm[26+o],0))
 assert i==t and len(covered)==1000
 total=0;nz=0
 for i in range(2):
  f=temp/'records.bin';f.write_bytes(b''.join(struct.pack('<8I',*r) for r in rec[i]))
  q=s.run([D/'acgroup',path,*map(str,(*ss[2],*ss[i+3])),f],capture_output=True,check=True)
  assert q.stderr.startswith(b'AC Group rc 0,'),q.stderr
  assert len(q.stdout)==4*sum(3*64*r[2]*r[3] for r in rec[i])
  total+=len(q.stdout)//4;nz+=sum(x[0]!=0 for x in struct.iter_unpack('<i',q.stdout))
  print(q.stderr.decode().strip())
 assert total==192000
 print('PASS 192000 scan positions;',nz,'nonzero AC coefficients')
with tempfile.TemporaryDirectory() as td:
 temp=pathlib.Path(td)
 for path in sys.argv[3:]:
  get(pathlib.Path(path),temp)
 # deterministic patterns tested on representative supported subset
 accepted={(0,7),(1,7),(2,3),(2,7),(3,3),(3,7),(4,3),(4,5)}
 for pattern in range(5):
  for eff in [3,5,7]:
   pix=bytearray()
   for y in range(200):
    for x in range(320):
     if pattern==0: c=(x//16*10,y//16*12,100)
     elif pattern==1: c=(80 if x//40%2 else 160,80 if y//40%2 else 160,100)
     elif pattern==2: c=(x*255//319,y*255//199,128)
     elif pattern==3: c=(20 if x<160 else 210,70,120 if y<100 else 180)
     else:c=(100+(x%16)*3,90+(y%16)*4,150)
     pix.extend(c)
   f=temp/'synthetic.ppm';f.write_bytes(b'P6\n320 200\n255\n'+pix)
   j=f.with_suffix('.jxl');s.run(['cjxl',f,j,'-d','2','-e',str(eff)],capture_output=True,check=True)
   try:get(j,temp)
   except (AssertionError,s.CalledProcessError) as e:
    assert (pattern,eff) not in accepted,(pattern,eff,e)
    print('REFUSED fixture',pattern,eff)
   else:
    assert (pattern,eff) in accepted,(pattern,eff)
    print('PASS fixture',pattern,eff)
