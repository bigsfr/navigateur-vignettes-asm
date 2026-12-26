"""XCF RFC1950 tile member tests. Python zlib + independent composite oracle.
Synthetic conformant files, no redistribution of GIMP assets."""
import itertools,os,pathlib as P,random,struct,subprocess as S,tempfile,zlib
import test_xcf as t
ROOT=P.Path(__file__).resolve().parents[1]
def fixture(w,h,version=12,level=6,mask=False,precision=150,kind='rgba'):
    rng=random.Random(12345)
    p=[(rng.randrange(256),rng.randrange(256),rng.randrange(256),rng.choice((0,127,255))) for i in range(w*h)]
    if not mask and kind=='rgb':
        p=[v[:3]+(255,) for v in p]
    b=t.XcfBuilder(w,h,compression=2,version=version,precision=precision)
    def packed(q):
        if precision==150:return q
        if precision==250:return [tuple(struct.pack('>HHHH',*(x*257 for x in v))) for v in q]
        if precision==600:return [tuple(struct.pack('>ffff',*(x/255 for x in v))) for v in q]
        raise ValueError(precision)
    mm=[(i*9%256,) for i in range(w*h)] if mask else None
    if mask:assert precision==150 and kind=='rgba'
    b.add_layer(w,h,1 if kind=='rgba' else 0,packed(p) if kind=='rgba' else [v[:3] for v in p],mask=mm)
    orig=t.tile_data
    # zlib implementation independent of the assembly decoder.
    t.tile_data=lambda pixels,bpp,comp:zlib.compress(b''.join(bytes(v) for v in pixels),level)
    try:data=b.build()
    finally:t.tile_data=orig
    expected=t.composite(w,h,[(p,w,h,255,(0,0),[x[0] for x in mm] if mm else None)])
    return data,expected

def guard_prepare(d):
    from test_pcxpsd_v41 import GUARD_C
    asm=d/'guard.o';c=d/'guard.c';exe=d/'guard'
    c.write_text(GUARD_C.replace('DecodePcxNative','DecodeXcfNative').replace('DecodePsdNative','DecodeXcfNative').replace('rc <= 3','rc <= 4'))
    S.run(['nasm','-f','elf64','-DGUARD_LIB','-I',str(ROOT)+'/',str(ROOT/'tests/harness_xcf.asm'),'-o',asm],check=True)
    S.run(['cc','-O2','-no-pie',c,asm,'-o',exe],check=True)
    def guard(data,outcap=1048576,workcap=311296):
        p=d/'fixture.xcf';p.write_bytes(data)
        return S.run([exe,'c',p,str(outcap),str(workcap)],capture_output=True,check=True,timeout=10).stdout.decode()
    return guard

def main():
 t.build()
 with tempfile.TemporaryDirectory() as td:
    guard=guard_prepare(P.Path(td));count=0
    for (w,h),ver,level,mask in itertools.product(((1,1),(65,67),(160,160)),(8,12),(0,1,6,9),(False,True)):
        data,expected=fixture(w,h,ver,level,mask)
        h,p=t.run(data);assert h[0]==1 and p==expected,(w,ver,level,mask,h)
        assert 'rc=1 ' in guard(data), (w,ver,level,mask)
        count+=1
    for precision,level in itertools.product((250,600),(1,9)):
        data,expected=fixture(67,66,12,level,False,precision)
        h,p=t.run(data);assert h[0]==1 and p==expected,(precision,level,h)
        count+=1
    for level in (0,1,6,9):
        data,expected=fixture(71,73,12,level,False,150,'rgb')
        h,p=t.run(data);assert h[0]==1 and p==expected,(level,h)
        count+=1
    data,expected=fixture(65,67)
    assert 'rc=3 ' in guard(data,65*67*4,311295)
    assert 'rc=2 ' in guard(data,65*67*4-1,311296)
    assert 'rc=1 ' in guard(data,65*67*4,311296)
    # Locate declared first tile pointer via exact parse, no marker scan.
    def first_tile(d):
        off=30
        while True:
            typ,n=struct.unpack_from('>II',d,off);off+=8+n
            if typ==0:break
        layer=struct.unpack_from('>Q',d,off)[0]
        namelen=struct.unpack_from('>I',d,layer+12)[0]
        off=layer+16+namelen
        while True:
            typ,n=struct.unpack_from('>II',d,off);off+=8+n
            if typ==0:break
        hi=struct.unpack_from('>Q',d,off)[0]
        lo=struct.unpack_from('>Q',d,hi+12)[0]
        return lo+8,struct.unpack_from('>Q',d,lo+8)[0]
    ptr,first=first_tile(data)
    nextptr=struct.unpack_from('>Q',data,ptr+8)[0]
    bads=[]
    for i in (0,1,nextptr-first-1):
        a=bytearray(data);a[first+i]^=1;bads.append(bytes(a))
    for delta in (-1,1):
        a=bytearray(data);struct.pack_into('>Q',a,ptr+8,nextptr+delta);bads.append(bytes(a))
    a=bytearray(data);struct.pack_into('>Q',a,ptr+8,first);bads.append(bytes(a))
    for bad in bads:
        assert t.run(bad)[0][0]!=1
        assert 'rc=1 ' not in guard(bad)
    rng=random.Random(20261226)
    for i in range(160):
        if i%2==0:bad=data[:rng.randrange(len(data))]
        else:
            aa=bytearray(data)
            for _ in range(rng.randrange(1,8)):aa[rng.randrange(len(aa))]=rng.randrange(256)
            bad=bytes(aa)
        guard(bad)
    print(f'{count} complete zlib tile rasters exact, 6 header/Adler/contiguity corruptions rejected, 160 guarded mutations/truncations, exact capacities')
if __name__=='__main__':main()
