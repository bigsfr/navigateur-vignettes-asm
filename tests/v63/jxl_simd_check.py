"""Exact VarDCT DC filter/color kernels and fast preview vs merged V62 (8-bit only)."""
import pathlib as P, subprocess as S, ctypes as C,tempfile,time,statistics,random,re,sys
import numpy as np
R=P.Path(__file__).resolve().parents[2];BASE='dac34fc1af86d9d9d35ed659b063abe6d8415faa'
class DC(C.Structure):
 _fields_=[('w',C.c_uint32),('h',C.c_uint32),('raw',C.c_void_p),('out',C.c_void_p),('scratch',C.c_void_p),('cap',C.c_uint64),('x',C.c_float),('y',C.c_float),('b',C.c_float),('fx',C.c_float),('fb',C.c_float),('prec',C.c_float)]
class RGB(C.Structure):
 _fields_=[('n',C.c_uint32),('pad',C.c_uint32),('inp',C.c_void_p),('out',C.c_void_p),('cap',C.c_uint64),('incap',C.c_uint64)]
def run(c,**kw):return S.run(c,check=True,capture_output=True,**kw).stdout
with tempfile.TemporaryDirectory() as td:
 p=P.Path(td);old=p/'old';old.mkdir();old.joinpath('jxl_vardct_filters.inc').write_bytes(run(['git','-C',str(R),'show',BASE+':jxl_vardct_filters.inc']));libs=[];exes=[];rng=np.random.default_rng(42)
 for k in ('old','new'):
  inc=['-I',str(old)+'/', '-I',str(R)+'/'] if k=='old' else ['-I',str(R)+'/']; d=R/'tests/jxl/pixels'; q=p/(k+'.o');run(['nasm','-f','elf64',*inc,str(d/'filters.asm'),'-o',str(q)],cwd=p);run(['cc','-shared','-fPIC',str(d/'filtershim.c'),str(q),'-o',str(p/(k+'.so'))]);lib=C.CDLL(str(p/(k+'.so')));lib.dc.argtypes=lib.rgb.argtypes=[C.c_void_p];lib.dc.restype=lib.rgb.restype=C.c_int;libs.append(lib)
  d=R/'tests/jxl/thumb_dc';run(['nasm','-f','elf64',*inc,str(d/'probe.asm'),'-o',str(q)],cwd=p);exe=p/k/'thumb' if k=='old' else p/'thumb-new';run(['cc','-O2',str(d/'probe.c'),str(q),'-o',str(exe)]);exes.append(exe)
 for w,h in [(1,1),(3,3),(7,1),(8,1),(9,1),(17,13),(37,19),(480,270),(1024,256),(1,1024)]:
  raw=rng.integers(-131072,131073,(3,h,w),dtype=np.int32);out=[np.zeros_like(raw,dtype=np.float32) for i in range(2)];work=np.zeros_like(out[0]);args=[DC(w,h,raw.ctypes.data,o.ctypes.data,work.ctypes.data,o.size,0.001,0.002,0.003,0.13,-0.22,0.5) for o in out];time0=[[],[]]
  for rep in range(3):
   for k in (rep%2,1-rep%2):
    start=time.perf_counter_ns();assert libs[k].dc(C.byref(args[k]))==1;time0[k].append((time.perf_counter_ns()-start)/1e6)
  assert np.array_equal(out[0].view('u4'),out[1].view('u4')),(w,h,'dc');print('DC',w,h,'bit-exact',*(round(statistics.median(t),3) for t in time0),'ms',flush=True)
 for n in (1,7,8,9,15,16,17,129,129600,262144):
  inp=rng.uniform(-1,1,(3,n)).astype(np.float32);inp[:,0]=[np.nan,np.inf,-np.inf];out=[np.zeros(n,np.uint32) for i in range(2)];args=[RGB(n,0,inp.ctypes.data,o.ctypes.data,o.nbytes,inp.size) for o in out];ts=[[],[]]
  for rep in range(5):
   for k in (rep%2,1-rep%2):
    a=time.perf_counter_ns();assert libs[k].rgb(C.byref(args[k]))==1;ts[k].append((time.perf_counter_ns()-a)/1e6)
  assert np.array_equal(out[0],out[1]),(n,'rgb',np.where(out[0]!=out[1])[0][:10]);print('RGB',n,'bit-exact',*(round(statistics.median(t),3) for t in ts),'ms',flush=True)
 fixtures=[P.Path(x).resolve() for x in sys.argv[1:]]; assert fixtures
 for f in fixtures:
  for target in (80,160,256):
   outputs=[];times=[[],[]]
   for rep in range(5):
    for k in (rep%2,1-rep%2):
     q=S.run([str(exes[k]),str(f),str(target)],capture_output=True,timeout=4);assert q.returncode in (0,1);out=(q.returncode,q.stdout,q.stderr.split(b' ms=')[0]);outputs.append(out);times[k].append(float(re.search(rb'ms=([\d.]+)',q.stderr).group(1)))
   assert all(x==outputs[0] for x in outputs);print('preview',f.name,target,'rc',outputs[0][0],'exact',*(round(statistics.median(t),3) for t in times),'ms',flush=True)
 # Baseline/optimized refusal equivalence on bounded truncations and mutations.
 b=fixtures[0].read_bytes();r=random.Random(44);m=p/'mut.jxl';good=0
 for i in range(40):
  if i<20:c=b[:len(b)*i//20]
  else:c=bytearray(b);c[r.randrange(len(c))]^=1<<r.randrange(8)
  m.write_bytes(c);o=[]
  for exe in exes:
   q=S.run([str(exe),str(m),'160'],capture_output=True,timeout=4);assert q.returncode in (0,1);o.append((q.returncode,q.stdout,q.stderr.split(b' ms=')[0]))
  assert o[0]==o[1];good+=o[0][0]==0
 print('40 mutation/truncation statuses + pixels exact; accepted',good,flush=True)
