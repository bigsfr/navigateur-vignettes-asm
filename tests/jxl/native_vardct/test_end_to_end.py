#!/usr/bin/env python3
"""Bounded VarDCT SDR candidate tests. No fixture or private output is saved."""
import argparse, pathlib, random, subprocess, sys, tempfile
import numpy as np
ROOT=pathlib.Path(__file__).resolve().parents[3]
sys.path.insert(0,str(ROOT/'tests/jxl'))
import test_v56 as h

def run(cmd, **kw):
    return subprocess.run(cmd,check=True,capture_output=True,**kw).stdout

def oracle(path):
    return run(['ffmpeg','-v','error','-i',str(path),'-f','rawvideo','-pix_fmt','bgra','-'])

def compare(out,ref):
    assert len(out)==len(ref)
    d=np.abs(np.frombuffer(out,np.uint8).astype(int)-np.frombuffer(ref,np.uint8).astype(int)).reshape(-1,4)
    assert d.max()<=1 and not d[:,3].any()
    return d[:,:3].mean()

def make_ppm(p,j):
    y,x=np.indices((200,320)); c=lambda n:np.full_like(x,n)
    rgb=(
        (x//16*10,y//16*12,c(100)),
        (np.where(x//40%2,80,160),np.where(y//40%2,80,160),c(100)),
        (x*255//319,y*255//199,c(128)),
        (np.where(x>=160,210,20),c(70),np.where(y>=100,180,120)),
        (100+x%16*3,90+y%16*4,c(150)),
    )[j]
    p.write_bytes(b'P6\n320 200\n255\n'+np.stack(rgb,-1).astype(np.uint8).tobytes())

def main():
    ap=argparse.ArgumentParser();ap.add_argument('--sample',type=pathlib.Path,help='optional private raw codestream, never archived');args=ap.parse_args()
    with tempfile.TemporaryDirectory() as td,tempfile.TemporaryDirectory() as base,tempfile.TemporaryDirectory() as integrated:
        t=pathlib.Path(td); obj=t/'probe.o';exe=t/'probe';d=ROOT/'tests/jxl/native_vardct'
        run(['nasm','-f','elf64','-I',str(ROOT)+'/',str(d/'probe.asm'),'-o',str(obj)])
        run(['nasm','-f','win64','-I',str(ROOT)+'/',str(d/'probe.asm'),'-o',str(t/'probe.obj')])
        run(['cc','-O2',str(d/'probe.c'),str(obj),'-o',str(exe)])
        old=h.build_harness(base);h.HARNESS_ASM=h.HARNESS_ASM.replace('%include "jxl.inc"','%include "jxl_vardct_native.inc"\n%include "jxl.inc"');new=h.build_harness(integrated)
        n=reject=0; maes=[];first=None
        for j in range(5):
            p=t/f'pattern{j}.ppm';make_ppm(p,j)
            for eff in (3,7):
                for dist in (1,4,8):
                    q=t/f'fixture-{j}-{eff}-{dist}.jxl';run(['cjxl',str(p),str(q),'-e',str(eff),'-d',str(dist),'--epf=1','--modular=0','--num_threads=1'])
                    a=subprocess.run([str(exe),str(q)],capture_output=True,timeout=4)
                    assert a.returncode in (0,1),a.stderr
                    if a.returncode==1:reject+=1;continue
                    ref=oracle(q);maes.append(compare(a.stdout,ref));n+=1;first=first or q
                    r,_=h.run_decode(new,integrated,q.read_bytes(),outcap=256000,worksize=49<<20); assert r and r['ret']==1;compare(r['bgra'],ref)
        assert n>0 and reject>0
        print(f'{n}/30 synthetic full-pixel successes, {reject} explicit refusals; MAE {min(maes):.6f}..{max(maes):.6f}, max<=1; wrapper concordant')
        q=args.sample.resolve() if args.sample else first;data=q.read_bytes();ref=oracle(q)
        a=run([str(exe),str(q)]);print(f'optional sample (or synthetic) MAE {compare(a,ref):.6f}')
        for mode in ('raw','jxlc','jxlp2'):
            cs=data if mode=='raw' else h.wrap_container(data,mode)
            for cap,work,expected in [(1,0,2),(256000,1,3),(256000,6<<20,3),(256000,49<<20,1)]:
                r,rc=h.run_decode(new,integrated,cs,outcap=cap,worksize=work);assert r and r['ret']==expected,(mode,cap,work,r and r['ret'],rc)
                if expected==1:compare(r['bgra'],ref)
        print('12 project-wrapper container/capacity cases passed')
        for cap,out,rc in [(0,0,3),(48*1024*1024-1,1048576,3),(48*1024*1024,255999,2),(48*1024*1024,256000,1)]:
            p=subprocess.run([str(exe),str(q),str(cap),str(out)],capture_output=True,timeout=4);assert p.returncode==(0 if rc==1 else 1) and p.stderr.startswith(f'rc {rc},'.encode())
        print('4 native guarded capacity cases passed')
        rng=random.Random(23);f=t/'malformed.jxl'
        for i in range(160):
            if i<80:c=data[:len(data)*i//80]
            else:
                c=bytearray(data);c[rng.randrange(len(c))]^=1<<rng.randrange(8)
            f.write_bytes(c);p=subprocess.run([str(exe),str(f)],capture_output=True,timeout=4);assert p.returncode in (0,1),(i,p.returncode)
        print('160 guarded truncation/mutation checks, no crash/no partial failure output')
        ok=0
        for w,height in [(1,1),(8,8),(17,13),(64,48),(320,200)]:
            for fmt in ('gray','rgb24'):
                channels=1 if fmt=='gray' else 3;r=t/'mod.jxl';raw=np.arange(w*height*channels,dtype=np.uint8).tobytes()
                run(['ffmpeg','-v','error','-y','-f','rawvideo','-pix_fmt',fmt,'-s',f'{w}x{height}','-i','-','-frames:v','1','-c:v','libjxl','-distance','0','-modular','1',str(r)],input=raw)
                z=r.read_bytes();x,_=h.run_decode(old,base,z,outcap=w*height*4,worksize=64<<20);y,_=h.run_decode(new,integrated,z,outcap=w*height*4,worksize=64<<20);assert x and y and x==y
                if x['ret']==1:assert y['bgra']==oracle(r);ok+=1
        print(f'8-bit Modular baseline identical 10/10; {ok} exact pixel cases')
if __name__=='__main__':main()
