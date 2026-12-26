"""Known pixels, optional RECOIL 7 oracle."""
import struct,tempfile,os,subprocess
from pathlib import Path
from PIL import Image
import test_retro_atari_c64 as t
ORACLE=os.getenv('RECOIL')
def exp(v,n):return (v<<(8-n))|(v>>(2*n-8))
def fixtures():
 for mode in (0,):
    w=320 if not mode else 640;h=200;n=6 if not mode else 5
    def rgb(x,y):return ((x+dy*y+v)%(1<<n) for dy,v in ((3,2),(5,4),(7,6)))
    vals=[tuple(rgb(x,y)) for x in range(w) for y in range(h)]
    body=bytes(p[c] for c in range(3) for p in vals) if not mode else b''.join(struct.pack('>H',r|g<<5|b<<10) for r,g,b in vals)
    expected=t.bgra([tuple(exp(v,n) for v in rgb(x,y)) for y in range(h) for x in range(w)])
    yield 'ce'+str(mode+1),70+mode,b'EYES'+struct.pack('>H',mode)+bytes(16)+body,w,h,expected
 for offset,w,h in ((18,41,23),(18,160,160)):
    colors=[(i%32,(i*3)%64,(i*7)%32) for i in range(w*h)]
    f=b'COKE format.'+struct.pack('>HHH',w,h,offset)+bytes(offset-18)+b''.join(struct.pack('>H',r<<11|g<<5|b) for r,g,b in colors)
    yield 'tg1',72,f,w,h,t.bgra([(exp(r,5),exp(g,6),exp(b,5)) for r,g,b in colors])
if __name__=='__main__':
 with tempfile.TemporaryDirectory() as work:
     t.TMP=work;t.build()
     for i,(ext,ctx,data,w,h,expected) in enumerate(fixtures()):
         t.expect(ext,t.M_EXT,data,w,h,ctx,expected,ext=ext)
         for bad in (data[:-1],data[:8],b'BAD!'+data[4:]): assert t.run(t.M_EXT,bad,ext)[0]!=1
         assert t.guard(t.M_EXT,data,outcap=w*h*4-1,ext=ext)[0]==0
         if ORACLE:
             p=Path(work)/f'{i}.{ext}';p.write_bytes(data); png=Path(work)/f'{i}.png'
             z=subprocess.run([ORACLE,'-o',str(png),str(p)],capture_output=True)
             if z.returncode: print('oracle refusal',ext,z.stderr.decode());continue
             img=Image.open(png).convert('RGB');print('oracle',ext,img.size)
             ref=Image.frombytes('RGBA',(w,h),expected,'raw','BGRA').convert('RGB')
             if img.size==(w,h*2): img=img.resize((w,h),Image.Resampling.NEAREST)
             if ext=='ce2':
                 rch,gch,bch=ref.split();ref=Image.merge('RGB',(bch,gch,rch));print('CE2: RECOIL swaps red and blue vs published format')
             assert img.size==ref.size and img.tobytes()==ref.tobytes(),ext
     assert not t.FAILS,t.FAILS
