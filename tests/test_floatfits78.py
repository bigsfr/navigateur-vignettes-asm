"""PFM/FL32/FITS display-only exact vectors; independent oracle and real cache."""
from pathlib import Path as P
import ctypes as C,os,struct,subprocess as S,random,tempfile,math
ROOT=P(__file__).resolve().parents[1]
NASM=os.environ.get('NASM','nasm');MAGICK=os.environ.get('MAGICK','magick')
def sample(w,h,n):
    # dyadic sample fraction exactly representable, no 8-bit quantization
    # ambiguities from reference Quantum conversion.
    vals=[tuple(((x*13+y*7+c*17+2)%127)/128 for c in range(n)) for y in range(h) for x in range(w)]
    return [vals[y*w:(y+1)*w]for y in range(h)]
def raster(rows,n):
    out=[]
    for row in rows:
        for v in row:
            q=[int(min(1,max(0,t))*255) for t in v]
            out.extend([q[0],q[0],q[0],255] if n==1 else [q[2],q[1],q[0],q[3] if n==4 else 255])
    return bytes(out)
def pfm(w,h,n,le):
    rows=sample(w,h,n);a=(b'PF' if n==3 else b'Pf')+f'\n{w} {h}\n{("-" if le else "")}1.0\n'.encode()
    a+=b''.join(struct.pack(('<' if le else '>')+str(n)+'f',*v) for row in reversed(rows) for v in row)
    return a,raster(rows,n)
def fl32(w,h,n):
    rows=sample(w,h,n)
    return b'FL32'+struct.pack('<III',h,w,n)+b''.join(struct.pack('<'+str(n)+'f',*v) for row in rows for v in row),raster(rows,n)
def fits(w,h,bit,extra=False):
    c=['SIMPLE  =                    T',f'BITPIX  = {bit:20d}',f'NAXIS   = {2:20d}',f'NAXIS1  = {w:20d}',f'NAXIS2  = {h:20d}']
    if bit==16:c+=['BSCALE  =                    1','BZERO   =                32768']
    if extra:c+=['COMMENT '+('independent synthetic card %d'%i) for i in range(40)]
    c+=['END']
    hd=''.join(v.ljust(80) for v in c).encode();hd=hd.ljust((len(hd)+2879)//2880*2880,b' ')
    values=[(x*173+y*1871+(x^y)*29)%(256 if bit==8 else 65536) for y in range(h) for x in range(w)]
    data=bytes(values) if bit==8 else struct.pack('>'+str(len(values))+'h',*[v-32768 for v in values])
    out=[]
    for row in range(h-1,-1,-1):
        for v in values[row*w:(row+1)*w]:
            q=v if bit==8 else v//257;out.extend([q,q,q,255])
    return hd+data.ljust((len(data)+2879)//2880*2880,b'\0'),bytes(out)
if __name__=='__main__':
 with tempfile.TemporaryDirectory() as work:
     d=P(work);obj=d/'raster.o';lib=d/'raster.so'
     S.run([NASM,'-f','elf64','-I',str(ROOT)+'/',str(ROOT/'tests/floatfits78/harness.asm'),'-o',str(obj)],cwd=ROOT,check=True)
     S.run(['gcc','-fPIC','-shared','-O2',str(ROOT/'tests/floatfits78/guard.c'),str(obj),'-o',str(lib)],check=True)
     fn=C.CDLL(str(lib)).decode;fn.argtypes=[C.c_int,C.c_void_p,C.c_uint64,C.c_void_p,C.c_uint64,C.c_int64,C.c_void_p]
     def decode(k,a,cap=1048576,budget=300000000):
         out=C.create_string_buffer(cap);hdr=(C.c_uint32*4)()
         rc=fn(k,a,len(a),out,cap,budget,hdr)
         return rc,tuple(hdr),out.raw[:hdr[0]*hdr[1]*4] if rc==1 else b''
     paths=[];rng=random.Random(78);mut=bad=0;maxerr=0;exact=0
     cases=[[(1,1,1,True),(3,7,3,True),(9,2,1,False),(31,17,3,False),(160,9,3,True)],[(1,1,1),(3,7,3),(9,2,4),(31,17,1),(160,9,4)],[(1,1,8,False),(3,7,16,False),(9,2,8,True),(31,17,16,True),(160,9,16,False)]]
     for k,ext in enumerate(['pfm','fl32','fits']):
         for i,args in enumerate(cases[k]):
             w,h=args[:2]
             a,r=[pfm,fl32,fits][k](*args)
             f=d/f'sample{k}_{w}.{ext}';f.write_bytes(a);paths.append(str(f))
             expected=S.check_output([MAGICK,str(f),'-depth','8','BGRA:-'])
             assert len(expected)==len(r),(k,w,h,len(expected),len(r))
             err=max(abs(p-q)for p,q in zip(expected,r))
             maxerr=max(maxerr,err)
             if err==0:exact+=1
             assert err<=1,(k,w,h,err,[(i,v,expected[i])for i,v in enumerate(r)if abs(expected[i]-v)>1][:10])
             rc,hdr,pix=decode(k,a)
             assert rc==1 and hdr[:2]==(w,h) and pix==r,(k,w,h,rc,hdr,pix[:16],r[:16])
             assert decode(k,a,4*w*h-1)[0]==2
             assert decode(k,a,budget=1)[0]==0
             for cut in {0,1,2,len(a)//2,len(a)-1}:
                 assert decode(k,a[:cut])[0]==0;bad+=1
             assert decode(k,a+b'\0')[0]==0;bad+=1
             if k<2:
                 for v in [0x7f800000,0x7fc00000,0xff800000]:
                     endian='<' if k==1 or args[3] else '>'
                     m=a[:-4]+struct.pack(endian+'I',v)
                     assert decode(k,m)[0]==0;bad+=1
             else:
                 for pos,value in [(29,ord('F')),(109,ord('1')),(189,ord('3')),(0,ord('X'))]:
                     m=bytearray(a);m[pos]=value
                     assert decode(k,bytes(m))[0]==0;bad+=1
             for _ in range(15):
                 m=bytearray(a);m[rng.randrange(len(m))]^=rng.randrange(1,256)
                 rc,_,_=decode(k,bytes(m));assert rc in (0,1,2,3,4),rc;mut+=1
     print(len(paths),'pixel-exact independent, ImageMagick exact',exact,'maxerr',maxerr,'mutations',mut,'refusals',bad)
     # Production cold/warm.
     appobj=d/'app.o';cobj=d/'check.o'
     S.run([NASM,'-f','elf64','-I',str(ROOT)+'/',str(ROOT/'tests/profile/probe.asm'),'-o',str(appobj)],cwd=ROOT,check=True)
     S.run(['cc','-O2','-pthread','-c',str(ROOT/'tests/profile/probe.c'),'-o',str(cobj)],check=True)
     def sym(*args):return {s.split()[-1] for s in S.check_output(['nm',*args],text=True).splitlines() if s.strip()}
     stubs=d/'stubs.c';stubs.write_text('#include <stdlib.h>\n#include <stdint.h>\n'+'\n'.join('__attribute__((ms_abi)) uintptr_t '+n+'(void){abort();}' for n in sorted(sym('-u',str(appobj))-sym('--defined-only',str(cobj)))))
     app=d/'app';S.run(['cc','-O2','-pthread','-no-pie',str(cobj),str(stubs),str(appobj),'-o',str(app)],check=True)
     cache=d/'cache';cache.mkdir()
     S.run([str(app),str(cache),*paths],cwd=d,env=dict(os.environ,NAV_PROFILE='0'),check=True,timeout=120)
