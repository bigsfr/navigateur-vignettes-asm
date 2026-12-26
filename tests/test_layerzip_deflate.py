"""Small LayerZIP: method 8 declared composite only, Python ZipFile & Pillow oracle."""
import io,itertools,os,pathlib as P,random,re,struct,subprocess as S,tempfile,zipfile,zlib
from PIL import Image
ROOT=P.Path(__file__).resolve().parents[1]
def fixture(mime,w=160,h=160,level=6,pattern=0):
    image=Image.new('RGBA',(w,h))
    if pattern==0: px=[((x*13)%256,(y*11)%256,(x+3*y)%256,(x+y*5)%256) for y in range(h) for x in range(w)]
    else:
        rng=random.Random(12)
        px=[tuple(rng.randrange(256) for _ in range(4)) for i in range(w*h)]
    image.putdata(px)
    b=io.BytesIO();image.save(b,format='PNG');png=b.getvalue()
    a=io.BytesIO()
    with zipfile.ZipFile(a,'w') as z:
        z.writestr('mimetype',mime)
        z.writestr('stack.xml','<image/>',compress_type=zipfile.ZIP_DEFLATED)
        z.writestr('mergedimage.png',png,compress_type=zipfile.ZIP_DEFLATED,compresslevel=level)
    raw=a.getvalue()
    with zipfile.ZipFile(io.BytesIO(raw)) as z:
        assert z.getinfo('mergedimage.png').compress_type==8
        assert Image.open(io.BytesIO(z.read('mergedimage.png'))).tobytes('raw','BGRA')==image.tobytes('raw','BGRA')
    return raw,image.tobytes('raw','BGRA')

def main():
 with tempfile.TemporaryDirectory() as td:
    d=P.Path(td);a=d/'probe.o';exe=d/'h';src=d/'sample.bin';out=d/'out'
    nasm=os.environ.get('NASM','nasm')
    S.run([nasm,'-f','elf64','-I',str(ROOT)+'/',str(ROOT/'tests/harness_layerzip.asm'),'-o',a],check=True)
    S.run(['ld',a,'-o',exe],check=True)
    o=d/'guard.o';g=d/'guard';c=d/'guard.c'
    S.run([nasm,'-f','elf64','-DGUARD_LIB','-I',str(ROOT)+'/',str(ROOT/'tests/harness_layerzip.asm'),'-o',o],check=True)
    guard=(ROOT/'tests/retro_amiga/guard_retro_amiga.c').read_text().replace('DecodeRetroAmigaNative','DecodeLayerZipNative')
    guard=guard.replace('    printf("rc=%d','    if(info.workPtr!=work || info.workSize!=workCap)return 2;\n    printf("rc=%d')
    c.write_text(guard)
    S.run(['cc','-O2','-no-pie',c,o,'-o',g],check=True)
    def guard(data,work=16777216,pix=8388608):
        src.write_bytes(data);return S.check_output([g,'a',src,str(pix),str(work)],timeout=10).decode()
    def run(data):
        src.write_bytes(data);S.run([exe,'c',src,out,'160'],check=True,timeout=10)
        b=out.read_bytes();return struct.unpack('<10q',b[:80]),b[80:]
    n=0
    for mime,(w,h),level,pattern in itertools.product(('image/openraster','application/x-krita'),((1,1),(65,67),(160,160)),(0,1,6,9),(0,1)):
        data,expected=fixture(mime,w,h,level,pattern)
        h,p=run(data);assert h[0]==1 and p==expected,(w,level,pattern,h)
        assert 'rc=1 ' in guard(data)
        n+=1
    data,_=fixture('image/openraster',160,160,1,1)
    with zipfile.ZipFile(io.BytesIO(data)) as z:
        i=z.getinfo('mergedimage.png');local=i.header_offset;packed=i.compress_size;raw=i.file_size
        start=local+30+len(i.filename)+len(i.extra)
    # Exact work negotiation: first prefix+native inflate scratch, then PNG
    # suffix requested by PNG parser, final complete work size.
    w1=((raw+63)&~63)+4096
    msg=guard(data,w1-1);assert 'rc=3 ' in msg and 'workNeeded='+str(w1) in msg,msg
    msg=guard(data,w1);assert 'rc=3 ' in msg,msg
    w2=int(re.search(r'workNeeded=(\d+)',msg).group(1));assert w2>w1
    assert 'rc=1 ' in guard(data,w2)
    assert 'rc=3 ' in guard(data,w2-1)
    # Central directory member found structurally, not a byte scan.
    eocd=len(data)-22;cd=struct.unpack_from('<I',data,eocd+16)[0]
    off=cd
    while off<eocd:
        fn,ex,com=struct.unpack_from('<HHH',data,off+28)
        if data[off+46:off+46+fn]==b'mergedimage.png':break
        off+=46+fn+ex+com
    assert off<eocd
    bads=[]
    for field in (local+8,local+14,local+18,local+22,off+10,off+16,off+20,off+24,start+4):
        b=bytearray(data);b[field]^=1;bads.append(bytes(b))
    # CRC mismatch despite matching local and central metadata.
    b=bytearray(data);b[local+14]^=1;b[off+16]^=1;bads.append(bytes(b))
    # Append one byte to the deflate member and fix all sizes/offsets.
    # This otherwise valid ZIP is rejected by exact-member policy.
    b=bytearray(data[:start+packed]+b'\0'+data[start+packed:])
    struct.pack_into('<I',b,local+18,packed+1);struct.pack_into('<I',b,off+1+20,packed+1)
    struct.pack_into('<I',b,eocd+1+16,cd+1);bads.append(bytes(b))
    for bad in bads:
        assert run(bad)[0][0]!=1
        assert 'rc=1 ' not in guard(bad)
    rng=random.Random(33)
    for k in range(120):
        if k%2==0:bad=data[:rng.randrange(len(data))]
        else:
            b=bytearray(data)
            for _ in range(rng.randrange(1,5)):b[rng.randrange(len(b))]^=1
            bad=bytes(b)
        guard(bad)
    print(n,'Deflate ORA/KRA composites exact, malformed metadata, CRC and extra member bytes refused, 120 guarded mutations, exact work retry and restored pointer')
if __name__=='__main__':main()
