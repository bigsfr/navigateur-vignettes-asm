#!/usr/bin/env python3
"""VarDCT header+TOC only. Generate original synthetic JPEG XL via cjxl.
No pixel decoding by the NASM probe. cjxl/ffprobe/ffmpeg are test oracles.
"""
import os
from pathlib import Path
import random
import struct
import subprocess
import tempfile

ROOT=Path(__file__).resolve().parents[2]
CAP=64+16*2048

def cmd(args):
    return subprocess.check_output(args, timeout=30, stderr=subprocess.DEVNULL)

def build(tmp):
    asm=tmp/'probe.asm'
    asm.write_text('BITS 64\ndefault rel\nglobal JxlVarDctProbe\n%include "jxl_container.inc"\n%include "jxl_vardct_header.inc"\nsection .note.GNU-stack noalloc noexec nowrite progbits\n')
    obj=tmp/'probe.o'
    cmd(['nasm','-f','elf64','-I',str(ROOT)+os.sep,str(asm),'-o',str(obj)])
    cmd(['nasm','-f','win64','-I',str(ROOT)+os.sep,str(asm),'-o',str(tmp/'probe-win.obj')])
    exe=tmp/'probe'
    cmd(['cc','-O2','-Wall','-Wextra',str(ROOT/'tests/jxl/harness_vardct_header.c'),str(obj),'-o',str(exe)])
    return exe

def probe(exe,tmp,b,mode=0,cap=CAP):
    path=tmp/'input.jxl'
    path.write_bytes(b)
    return cmd([str(exe),str(path),str(mode),str(cap)]).decode().split()

def both(exe,tmp,b,expected=None):
    a=probe(exe,tmp,b)
    c=probe(exe,tmp,b,1)
    assert a==c, (a,c)
    assert a[0] in ('0','1','4'), a
    if expected is not None:
        assert int(a[0])==expected, a
    return a

def independent_header(b):
    # Independent Python LSB bit parser for the same explicitly documented subset.
    # Return fields + table; does not parse compressed image bytes.
    p=16
    def read(n):
        nonlocal p
        assert p+n<=len(b)*8
        r=sum(((b[(p+i)//8]>>((p+i)%8))&1)<<i for i in range(n))
        p+=n
        return r
    def align():
        assert read((-p)%8)==0
    assert b[:2]==b'\xff\x0a'
    small=read(1)
    size=lambda: (read(5)+1)*8 if small else read((9,13,18,30)[read(2)])+1
    h=size()
    r=read(3)
    ratio=((0,1),(1,1),(12,10),(4,3),(3,2),(16,9),(5,4),(2,1))[r]
    w=h*ratio[0]//ratio[1] if r else size()
    depth=8
    if not read(1):
        assert read(1)==0 and read(1)==0
        sel=read(2)
        depth=8+2*sel if sel!=3 else read(6)+1
        read(1)
        assert read(2)==0 and read(1)==1 and read(1)==1 and read(2)==0
    assert read(1)==1
    align()
    xqm,bqm,gab,epf=3,2,1,2
    if not read(1):
        assert read(2)==0 and read(1)==0 and read(2)==0 and read(2)==0
        xqm,bqm=read(3),read(3)
        assert read(2)==0 and read(1)==0 and read(2)==0 and read(1)==1 and read(2)==0
        if not read(1):
            gab=read(1)
            if gab:assert read(1)==0
            epf=read(2)
            if epf: assert read(1)==0 and read(1)==0 and read(1)==0
            assert read(2)==0
        assert read(2)==0
    ac=((w+255)//256)*((h+255)//256)
    dc=((w+2047)//2048)*((h+2047)//2048)
    n=1 if ac==1 else 2+ac+dc
    assert read(1)==0
    align()
    sizes=[]
    for _ in range(n):
        k=read(2)
        sizes.append((0,1024,17408,4211712)[k]+read((10,14,22,30)[k]))
    align()
    off=start=p//8
    entries=[]
    for s in sizes:
        entries.append(f'{off}:{s}')
        off+=s
    assert off==len(b)
    return ['1']+list(map(str,(w,h,depth,ac,dc,xqm,bqm,gab,start,epf,n)))+entries

def make_ppm(path,w,h,bits):
    maxval=(1<<bits)-1
    r=bytearray()
    for y in range(h):
        for x in range(w):
            for v in (x*maxval//max(w-1,1),y*maxval//max(h-1,1),((x//13+y//17)%2)*maxval):
                r+=v.to_bytes(1 if bits==8 else 2,'big')
    path.write_bytes(f'P6\n{w} {h}\n{maxval}\n'.encode()+r)

def encode(tmp,w,h,bits,lossless=False):
    ppm=tmp/'synthetic.ppm'
    jxl=tmp/'synthetic.jxl'
    make_ppm(ppm,w,h,bits)
    cmd(['cjxl',str(ppm),str(jxl),'-d','0' if lossless else '1','-e','5','-m','1' if lossless else '0',
         '--container=0','--num_threads=0'])
    info=cmd(['ffprobe','-v','error','-show_entries','stream=width,height,bits_per_raw_sample',
              '-of','csv=p=0',str(jxl)]).decode().strip()
    assert info==f'{w},{h},{bits}', info
    cmd(['ffmpeg','-hide_banner','-v','error','-threads','1','-i',str(jxl),'-f','null','-'])
    return jxl.read_bytes()

def box(t,p):
    return struct.pack('>I',len(p)+8)+t+p
def wrap(b,split=None):
    prefix=b'\0\0\0\x0cJXL \r\n\x87\n'+box(b'ftyp',b'jxl \0\0\0\0jxl ')
    if split is None:
        return prefix+box(b'jxlc',b)
    return prefix+box(b'jxlp',struct.pack('>I',0)+b[:split])+box(b'jxlp',struct.pack('>I',0x80000001)+b[split:])

def main():
    count=0
    with tempfile.TemporaryDirectory() as d:
        tmp=Path(d)
        exe=build(tmp)
        seeds=[]
        for w,h,depth in [(320,200,8),(320,200,10),(320,200,12),(64,56,8),(257,259,8),(1,1,8),(513,7,8)]:
            b=encode(tmp,w,h,depth)
            a=both(exe,tmp,b,1)
            assert a==independent_header(b),(a,independent_header(b))
            assert list(map(int,a[1:4]))==[w,h,depth]
            count+=1
            seeds.append(b)
        print(f'{count} real VarDCT 8/10/12 cases, independent header+TOC identical')
        b=seeds[0]
        expected=independent_header(b)
        assert both(exe,tmp,wrap(b),1)==expected
        for split in range(1,int(expected[9])+1):
            assert both(exe,tmp,wrap(b,split),1)==expected
            count+=1
        print('jxlc and jxlp split at every header byte: exact')
        assert both(exe,tmp,encode(tmp,320,200,16),4)[0]=='4'
        assert both(exe,tmp,encode(tmp,320,200,8,True),4)[0]=='4'
        for cap in (0,1,63,64,CAP-1):
            for mode in (0,1):
                assert probe(exe,tmp,b,mode,cap)==['2']
        # Incomplete sections cannot report a complete TOC.
        for n in list(range(0,200))+[len(b)-1,len(b)//2]:
            assert both(exe,tmp,b[:n])[0]!='1'
        assert both(exe,tmp,b+b'\0')[0]!='1'
        rng=random.Random(274)
        for _ in range(500):
            data=bytearray(rng.choice(seeds))
            for _ in range(rng.randint(1,5)):
                k=rng.randrange(min(64,len(data)))
                data[k]^=1<<rng.randrange(8)
            a=both(exe,tmp,data)
            if a[0]=='1':
                # Metadata header may remain valid even though compressed payload is
                # deliberately corrupt. Probe success is NOT pixel validity.
                w,h,depth=map(int,a[1:4])
                assert 1<=w<=8192 and 1<=h<=8192 and w*h<=16777216 and depth in (8,10,12)
                assert a[-1].count(':')==1
                start,n=map(int,a[-1].split(':'))
                assert start+n==len(data)
        print('202 truncations, 500 adversarial mutations, exact output cap, both guard edges: PASS')
if __name__=='__main__':
    main()
