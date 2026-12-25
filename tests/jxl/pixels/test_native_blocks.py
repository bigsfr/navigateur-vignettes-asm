import reconstruct_ref as R, numpy as np, ctypes as C
lib=C.CDLL(str(R.D/'recon.so'));lib.recon.argtypes=[C.c_void_p];lib.recon.restype=C.c_int
class Args(C.Structure):
 _fields_=[('st',C.c_uint32),('w',C.c_uint32),('h',C.c_uint32),('qf',C.c_uint32),('scale',C.c_float),('xm',C.c_float),('bm',C.c_float),('fx',C.c_float),('fb',C.c_float),('q',C.c_void_p),('dc',C.c_void_p),('out',C.c_void_p),('work',C.c_void_p),('cap',C.c_uint64),('dccap',C.c_uint64),('workcap',C.c_uint64)]
assert C.sizeof(Args)==96
p,dc,cfl,sharp,blocks,prec=R.read_sample(R.F);dcscale=65536/p[0]/p[1]/(1<<prec)
dc=dc[[1,0,2]]*np.array(p[2:5])[:,None,None]*dcscale
dc[0]+=dc[1]*(p[10]+p[12]/p[9]);dc[2]+=dc[1]*(p[11]+p[13]/p[9])
w1,w2=.20345139757231578,.0334829185968739
center=dc[:,1:-1,1:-1]
sm=center*(1-4*(w1+w2))+w1*(dc[:,:-2,1:-1]+dc[:,2:,1:-1]+dc[:,1:-1,:-2]+dc[:,1:-1,2:])+w2*(dc[:,:-2,:-2]+dc[:,:-2,2:]+dc[:,2:,:-2]+dc[:,2:,2:])
gap=np.max(np.abs(center-sm)/(np.array(p[2:5])[:,None,None]*(65536/p[0]/p[1])),axis=0)
center+=np.maximum(0,3-4*np.maximum(.5,gap))[None,:,:]*(sm-center)
out=np.zeros((3,200,320))
for x,y,w,h,st,qf,a in blocks:
 q=np.ascontiguousarray(a,dtype=np.int32);patch=np.ascontiguousarray(dc[:,y:y+h,x:x+w],dtype=np.float32)
 dst=np.zeros((3,h*8,w*8),dtype=np.float32);work=np.zeros(8*64*w*h+256,np.float32)
 arg=Args(st,w,h,qf,65536/p[0],.8,1,p[10]+cfl[0,y//8,x//8]/p[9],p[11]+cfl[1,y//8,x//8]/p[9],q.ctypes.data,patch.ctypes.data,dst.ctypes.data,work.ctypes.data,q.size,patch.size,work.size)
 rc=lib.recon(C.byref(arg));assert rc==1,(st,w,h)
 out[:,y*8:(y+h)*8,x*8:(x+w)*8]=dst
 e=np.abs(dst-R.a[:,y*8:(y+h)*8,x*8:(x+w)*8]);assert e.max()<1e-4,(x,y,st,e.max())
print('NATIVE all blocks passed, max XYB error',abs(out-R.a).max())
v=R.rgb(R.epf(R.gab(out),sharp,blocks,p[0]));e=abs(v-R.ref)
print('NATIVE blocks plus test-harness filters, RGB MAE',e.mean(),'max',e.max())
