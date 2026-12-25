import reconstruct_ref as R, numpy as np, ctypes as C,time
from test_native_blocks import Args,lib,dc as expected_dc
flt=C.CDLL(str(R.D/'filters.so'))
for f in ['dc','gab','epf','sigma','rgb']:
 fn=getattr(flt,f);fn.argtypes=[C.c_void_p];fn.restype=C.c_int
class Dc(C.Structure):
 _fields_=[('w',C.c_uint32),('h',C.c_uint32),('raw',C.c_void_p),('out',C.c_void_p),('scratch',C.c_void_p),('cap',C.c_uint64),('x',C.c_float),('y',C.c_float),('b',C.c_float),('fx',C.c_float),('fb',C.c_float),('prec',C.c_float)]
class Sigma(C.Structure):
 _fields_=[('w',C.c_uint32),('h',C.c_uint32),('q',C.c_void_p),('sharp',C.c_void_p),('out',C.c_void_p),('cap',C.c_uint64),('gscale',C.c_uint32)]
class Filter(C.Structure):
 _fields_=[('w',C.c_uint32),('h',C.c_uint32),('inp',C.c_void_p),('out',C.c_void_p),('cap',C.c_uint64),('sigma',C.c_void_p),('sigcap',C.c_uint64)]
class RGB(C.Structure):
 _fields_=[('n',C.c_uint32),('inp',C.c_void_p),('out',C.c_void_p),('cap',C.c_uint64),('incap',C.c_uint64)]
p,dc,cfl,sharp,blocks,prec=R.read_sample(R.F);dcscale=65536/p[0]/p[1]
raw=np.ascontiguousarray(dc,dtype=np.int32);dc=np.zeros((3,25,40),np.float32);scratch=np.zeros_like(dc)
t0=time.perf_counter()
arg=Dc(40,25,raw.ctypes.data,dc.ctypes.data,scratch.ctypes.data,dc.size,*(np.array(p[2:5])*dcscale),p[10]+p[12]/p[9],p[11]+p[13]/p[9],1/(1<<prec))
assert flt.dc(C.byref(arg))==1
print('DC',abs(dc-expected_dc).max());assert abs(dc-expected_dc).max()<2e-6
out=np.zeros((3,200,320),np.float32);qfield=np.zeros((25,40),np.uint32)
for x,y,w,h,st,qf,a in blocks:
 q=np.ascontiguousarray(a,dtype=np.int32);patch=np.ascontiguousarray(dc[:,y:y+h,x:x+w])
 dst=np.zeros((3,h*8,w*8),dtype=np.float32);work=np.zeros(8*64*w*h+256,np.float32)
 arg=Args(st,w,h,qf,65536/p[0],.8,1,p[10]+cfl[0,y//8,x//8]/p[9],p[11]+cfl[1,y//8,x//8]/p[9],q.ctypes.data,patch.ctypes.data,dst.ctypes.data,work.ctypes.data,q.size,patch.size,work.size)
 assert lib.recon(C.byref(arg))==1
 out[:,y*8:(y+h)*8,x*8:(x+w)*8]=dst
 qfield[y:y+h,x:x+w]=qf
print('BLOCK',abs(out-R.a).max());assert abs(out-R.a).max()<2e-6
g=np.zeros_like(out);f=Filter(320,200,out.ctypes.data,g.ctypes.data,out.size,0,0)
assert flt.gab(C.byref(f))==1
print('GAB',abs(g-R.gab(R.a)).max());assert abs(g-R.gab(R.a)).max()<2e-6
sharp=np.ascontiguousarray(sharp,np.uint8);sig=np.zeros((25,40),np.float32)
s=Sigma(40,25,qfield.ctypes.data,sharp.ctypes.data,sig.ctypes.data,sig.size,p[0])
assert flt.sigma(C.byref(s))==1
e=np.zeros_like(out);f=Filter(320,200,g.ctypes.data,e.ctypes.data,g.size,sig.ctypes.data,sig.size)
assert flt.epf(C.byref(f))==1
print('EPF',abs(e-R.epf(R.gab(R.a),sharp,blocks,p[0])).max());assert abs(e-R.epf(R.gab(R.a),sharp,blocks,p[0])).max()<2e-6
bgra=np.zeros((200,320,4),np.uint8);v=RGB(64000,e.ctypes.data,bgra.ctypes.data,bgra.size,e.size)
assert flt.rgb(C.byref(v))==1
assert np.all(bgra[:,:,3]==255)
diff=abs(bgra[:,:,:3][:,:,::-1].astype(int)-R.ref)
print('ALL NATIVE reconstruction RGB reference error mean',diff.mean(),'max',diff.max(),'PSNR',10*np.log10(255**2/(diff**2).mean()),'seconds',time.perf_counter()-t0)
assert diff.max()<=1
