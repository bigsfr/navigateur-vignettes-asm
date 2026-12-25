#!/usr/bin/env python3
"""Windows-only pixel/capacity harness for the exact NASM wrapper, not app code."""
import argparse, ctypes as C, _ctypes, pathlib, random, statistics, struct, subprocess, sys, tempfile, time
import numpy as np
ROOT=pathlib.Path(__file__).resolve().parents[3]
sys.path.insert(0,str(ROOT/'tests/jxl'))
import test_v56 as h
from test_end_to_end import make_ppm, compare
K=C.WinDLL('kernel32',use_last_error=True)
K.VirtualAlloc.argtypes=[C.c_void_p,C.c_size_t,C.c_ulong,C.c_ulong];K.VirtualAlloc.restype=C.c_void_p
K.VirtualFree.argtypes=[C.c_void_p,C.c_size_t,C.c_ulong];K.VirtualFree.restype=C.c_int
K.VirtualProtect.argtypes=[C.c_void_p,C.c_size_t,C.c_ulong,C.POINTER(C.c_ulong)];K.VirtualProtect.restype=C.c_int
P=4096
class Guard:
    def __init__(self,n,tail=True):
        self.size=max(P,(n+P-1)//P*P);self.base=K.VirtualAlloc(None,self.size+2*P,0x2000,1);assert self.base
        assert K.VirtualAlloc(self.base+P,self.size,0x1000,4)==self.base+P
        self.ptr=self.base+P+(self.size-n if tail else 0);self.n=n
    def readonly(self):
        prot=C.c_ulong();assert K.VirtualProtect(self.base+P,self.size,2,C.byref(prot))
    def __del__(self):
        if getattr(self,'base',None):K.VirtualFree(self.base,0,0x8000)

def run(cmd,**kwargs):return subprocess.run(cmd,check=True,capture_output=True,**kwargs).stdout

def oracle(path):return run(['ffmpeg','-v','error','-i',str(path),'-f','rawvideo','-pix_fmt','bgra','-'])

def dll(nasm,link,t,name,asm,symbol):
    f=t/(name+'.asm');obj=t/(name+'.obj');out=t/(name+'.dll');f.write_text(asm,encoding='ascii')
    run([str(nasm),'-f','win64','-I',str(ROOT)+'\\',str(f),'-o',str(obj)])
    run([str(link),'/nologo','/dll','/noentry','/machine:x64','/out:'+str(out),'/export:'+symbol,str(obj)])
    lib=C.WinDLL(str(out));fn=getattr(lib,symbol);fn.argtypes=[C.c_void_p,C.c_uint64,C.c_uint32,C.c_void_p];fn.restype=C.c_int;return fn,lib._handle

def wrapper(fn,data,outcap,workcap,repeats=1,guard_failure=False):
    src=Guard(len(data)); C.memmove(src.ptr,data,len(data));src.readonly();out=Guard(outcap);work=Guard(workcap,False);info=C.create_string_buffer(128);times=[];last=None
    for _ in range(repeats):
        C.memset(info,0,128);C.memset(out.ptr,0xa5,outcap)
        for off,val in ((16,out.ptr),(24,work.ptr if workcap else 0),(32,workcap),(48,outcap)):struct.pack_into('<Q',info,off,val)
        start=time.perf_counter_ns();ret=fn(src.ptr,len(data),256,C.byref(info));times.append((time.perf_counter_ns()-start)/1e6)
        w,h,ow,oh=struct.unpack_from('<4I',info);need=struct.unpack_from('<Q',info,56)[0];detail=struct.unpack_from('<I',info,64)[0];diag=struct.unpack_from('<I',info,96)[0]
        if ret==1:
            assert ow*oh*4<=outcap; pixels=C.string_at(out.ptr,ow*oh*4); assert C.string_at(out.ptr+ow*oh*4,outcap-ow*oh*4)==b'\xa5'*(outcap-ow*oh*4)
        else:
            pixels=b''
            if guard_failure: assert C.string_at(out.ptr,outcap)==b'\xa5'*outcap
        result=(ret,w,h,ow,oh,need,detail,diag,pixels)
        if last is not None:assert result==last
        last=result
    return last,times

def main():
    ap=argparse.ArgumentParser();ap.add_argument('--nasm',required=True,type=pathlib.Path);ap.add_argument('--link',required=True,type=pathlib.Path);ap.add_argument('--sample',required=True,type=pathlib.Path);ap.add_argument('--conformance',type=pathlib.Path);a=ap.parse_args()
    with tempfile.TemporaryDirectory() as td:
        t=pathlib.Path(td);asm=h.HARNESS_ASM.replace('section .note.GNU-stack noalloc noexec nowrite progbits','')
        old,old_handle=dll(a.nasm,a.link,t,'old',asm,'DecodeJxlNative');new,new_handle=dll(a.nasm,a.link,t,'new',asm.replace('%include "jxl.inc"','%include "jxl_vardct_native.inc"\n%include "jxl.inc"'),'DecodeJxlNative')
        sample=a.sample.read_bytes();ref=oracle(a.sample);r,times=wrapper(new,sample,256000,48<<20,21,True);assert r[0]==1;mae=compare(r[-1],ref);print(f'PC actual wrapper: sample max<=1, MAE={mae:.6f}, median={statistics.median(times[1:]):.3f} ms, range {min(times[1:]):.3f}..{max(times[1:]):.3f} ms (20 warm calls; no resize/UI)')
        for mode in ('raw','jxlc','jxlp2'):
            data=sample if mode=='raw' else h.wrap_container(sample,mode)
            for cap,work,expected in [(1,0,2),(256000,1,3),(256000,6<<20,3),(256000,49<<20,1)]:
                x,_=wrapper(new,data,cap,work,guard_failure=True);assert x[0]==expected,(mode,cap,work,x[:8]);
                if expected==1:compare(x[-1],ref)
        print('12 project capacity/container checks OK')
        n=reject=0
        for i in range(5):
            p=t/f'pattern{i}.ppm';make_ppm(p,i)
            for effort in (3,7):
                for distance in (1,4,8):
                    q=t/f'fixture-{i}-{effort}-{distance}.jxl';run(['ffmpeg','-v','error','-y','-i',str(p),'-c:v','libjxl','-effort',str(effort),'-distance',str(distance),'-modular','0','-frames:v','1',str(q)])
                    x,_=wrapper(new,q.read_bytes(),256000,49<<20,guard_failure=True)
                    if x[0]==1:compare(x[-1],oracle(q));n+=1
                    else:assert x[0] in (0,4);reject+=1
        print(f'FFmpeg-generated VarDCT: {n} pixel comparisons, {reject} explicit refusals')
        ok=0
        for w,hh in [(1,1),(8,8),(17,13),(64,48),(320,200)]:
            for fmt in ('gray','rgb24'):
                c=1 if fmt=='gray' else 3;q=t/'mod.jxl';raw=np.arange(w*hh*c,dtype=np.uint8).tobytes();run(['ffmpeg','-v','error','-y','-f','rawvideo','-pix_fmt',fmt,'-s',f'{w}x{hh}','-i','-','-frames:v','1','-c:v','libjxl','-distance','0','-modular','1',str(q)],input=raw);z=q.read_bytes();x,_=wrapper(old,z,1<<20,64<<20);y,_=wrapper(new,z,1<<20,64<<20);assert x==y,(w,hh,fmt,x[:8],y[:8]);
                if x[0]==1:assert x[-1]==oracle(q);ok+=1
        print(f'Modular 8-bit: 10/10 baseline unchanged, {ok} exact pixel cases')
        if a.conformance:
            for q in sorted(a.conformance.glob('*.jxl')):
                z=q.read_bytes();x,_=wrapper(old,z,64<<20,128<<20);y,_=wrapper(new,z,64<<20,128<<20)
                if x[0]==3 and x[5]<=512<<20:
                    need=x[5];x,_=wrapper(old,z,64<<20,need+4096);y,_=wrapper(new,z,64<<20,need+4096)
                assert x==y or y[0]==1,(q.name,x[:8],y[:8])
                if y[0]==1:compare(y[-1],oracle(q))
                print(f'conformance {q.name}: baseline={x[0]} candidate={y[0]}, dimensions={y[1]}x{y[2]}')
        rng=random.Random(23)
        for i in range(80):
            if i<40:z=sample[:len(sample)*i//40]
            else:z=bytearray(sample);z[rng.randrange(len(z))]^=1<<rng.randrange(8);z=bytes(z)
            x,_=wrapper(new,z,256000,49<<20);assert x[0] in (0,1,2,3,4)
        print('80 deterministic bounded mutation/truncation tests through Windows wrapper passed')
        del old,new;_ctypes.FreeLibrary(old_handle);_ctypes.FreeLibrary(new_handle)
if __name__=='__main__':main()
