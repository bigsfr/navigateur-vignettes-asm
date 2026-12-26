"""OS4 ARGB: independent writer/reader amigainfo and zlib; no third-party assets."""
import itertools,struct,tempfile,zlib
import amigainfo as ref
import test_retro_amiga as r
from test_amiga_icon import fixture as classic

def fixture(w,h,level,meta=False,both=False,selected=False):
    argb=b''.join(bytes(((x*13+y*3)%256,(x*7+y*11)%256,(x+y*17)%256,(y*11+x*19)%256)) for y in range(h) for x in range(w))
    expected=b''.join(argb[i:i+4][::-1] for i in range(0,len(argb),4))
    obj=ref.load(classic(17,11,1,2,meta)[0]);obj.argb=ref.ARGBImages(normal=ref.ARGBImage(w,h,argb),selected=ref.ARGBImage(w,h,bytes(len(argb))) if selected else None)
    if both:
        palette=[(11,22,33),(44,55,66)]
        obj.coloricon=ref.ColorIconImages(ref.FaceChunk(width=w,height=h,max_palette_bytes=6),ref.ColorIconImage(width=w,height=h,depth=1,palette=palette,pixel_data=bytes(w*h)))
    # Writer generates standard zlib stream. For alternate level replace first
    # ARGB chunk using independent zlib encoder; retain same FORM metadata.
    d=ref.save(obj)
    if level!=6:
        i=d.index(b'ARGB');clen=int.from_bytes(d[i+4:i+8],'big')
        raw=zlib.compress(argb,level)
        c=r.chunk(b'ARGB',struct.pack('>IIH',1,len(raw)-1,0)+raw)
        base=d[:i]+c+d[i+8+clen+(clen&1):]
        off=base.index(b'FORM',78)
        d=base[:off+4]+struct.pack('>I',len(base)-off-8)+base[off+8:]
    assert ref.to_image(ref.load(d)).convert('RGBA').tobytes('raw','BGRA')==expected
    return d,expected

def main():
 with tempfile.TemporaryDirectory() as work:
    r.TMP=work;r.build();count=0
    for (w,h),level,meta,both,selected in itertools.product(((1,1),(15,19),(160,160),(256,256)),(0,1,6,9),(0,1),(0,1),(0,1)):
        d,expected=fixture(w,h,level,meta,both,selected)
        hdr,out=r.run_asm(d);assert hdr[0]==1 and out==expected,(w,h,level,meta,both,selected,hdr)
        assert r.guard(d)[0]==0
        count+=1
    d,expected=fixture(32,32,6,True,True)
    at=d.index(b'ARGB')+8
    for i in (0,4,8,10,11,12):
        bad=bytearray(d);bad[at+i]^=1
        assert r.run_asm(bad)[0][0]!=1,i
        assert r.guard(bad)[0]==0
    cl=int.from_bytes(d[at-4:at],'big')
    bad=bytearray(d);bad[at+cl-1]^=1;assert r.run_asm(bad)[0][0]!=1
    # Extra member bytes before Adler must be rejected even with corrected
    # chunk lengths; verify exact work/output capacities using page guards.
    raw=d[at:at+cl];modified=raw[:cl-4]+b'\x00\x00'+raw[cl-4:]
    modified=modified[:4]+struct.pack('>I',len(modified)-11)+modified[8:]
    i=d.index(b'ARGB');doc=d[:i]+r.chunk(b'ARGB',modified)+d[i+8+cl+(cl&1):]
    off=doc.index(b'FORM',78);doc=doc[:off+4]+struct.pack('>I',len(doc)-off-8)+doc[off+8:]
    assert r.run_asm(doc)[0][0]!=1
    code,out=r.guard(d,32*32*4,4096);assert code==0 and 'rc=1' in out,out
    code,out=r.guard(d,32*32*4,4095);assert code==0 and 'rc=3' in out,out

    print(count,'OS4 ARGB images exact against writer/reader, levels 0/1/6/9, alpha/selected priority, guards and zlib/Adler failures')
if __name__=='__main__':main()
