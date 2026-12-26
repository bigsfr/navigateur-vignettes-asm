"""Known-invalid PNG samples + truncations, compare decisions/pixels to baseline."""
import struct,subprocess,pathlib,tempfile,sys,zlib,random
def chunk(t,d):return struct.pack('>I',len(d))+t+d+struct.pack('>I',zlib.crc32(t+d))
w,h=179,211;row=bytes((j*13+1)%256 for j in range(4*w))
sig=b'\x89PNG\r\n\x1a\n'
def png(rows,col=6,dep=8,inter=0):
 return sig+chunk(b'IHDR',struct.pack('>IIBBBBB',w,h,dep,col,0,0,inter))+chunk(b'IDAT',zlib.compress(rows))+chunk(b'IEND',b'')
rows=(b'\1'+row)*h
ok=png(rows);cases=[]
for f in (5,10,128,255):
 for iy in (0,1,39,h-1):
  off=iy*(len(row)+1);cases.append((True,png(rows[:off]+bytes([f])+rows[off+1:])))
for j in range(1,49):cases.append((False,ok[:max(1,len(ok)*j//49)]))
for ct,dep,intr in [(5,8,0),(6,3,0),(6,8,3),(7,8,0),(6,1,0)]:cases.append((True,png(rows,ct,dep,intr)))
with tempfile.TemporaryDirectory() as td:
 d=pathlib.Path(td);p=d/'case.png';accept=refuse=0
 for i,(must_refuse,buf) in enumerate(cases):
  p.write_bytes(buf);out=[]
  for j,prog in enumerate(sys.argv[1:]):
   dest=d/f'{j}.out';a=subprocess.check_output([prog,p,'160',dest,'1'],timeout=3).decode().split()
   out.append((a[:6]+a[7:],dest.read_bytes() if a[0]=='1' else b''))
  assert len(out)==2 and out[0]==out[1],(i,[e[0] for e in out])
  if out[0][0][0]=='1':assert not must_refuse,i;accept+=1
  else:refuse+=1
 print(f'{len(cases)} cases identical: {refuse} refused, {accept} accepted with identical pixels.')
