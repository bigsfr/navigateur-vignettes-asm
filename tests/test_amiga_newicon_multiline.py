"""NewIcons multi-line palette: fixture produced by external Workbench icon editor API.
Require ICON_ORACLE path to upstream public JS (not included or linked)."""
import itertools,json,os,random,struct,subprocess,tempfile
import test_retro_amiga as r
from test_amiga_icon import fixture as classic

def fixture(w,h,n,alpha,meta=False):
    rnd=random.Random(n*13+w+h)
    palette=[tuple(rnd.randrange(1,256) for _ in range(3)) for _ in range(n)]
    idx=[rnd.randrange(n) for _ in range(w*h)]
    idx[0]=0
    # Public editor exports test API. Use writer/reader at runtime only,
    # never copy third-party source into repository.
    js="""
const fs=require('fs');const a=require(process.env.ICON_ORACLE);
const img=JSON.parse(fs.readFileSync(0,'utf-8'));
const lines=a.niEncode(img);
const normal=a.niExtract([a.NI_MARK,...lines]).images[0];
if(JSON.stringify(normal.palette)!==JSON.stringify(img.palette)||JSON.stringify(Array.from(normal.pixels))!==JSON.stringify(img.pixels))throw Error('oracle round-trip');
process.stdout.write(JSON.stringify([a.NI_MARK,...lines]));
"""
    v=json.loads(subprocess.check_output(['node','-e',js],input=json.dumps(dict(w=w,h=h,palette=palette,pixels=idx,transparent=bool(alpha))).encode()))
    lines=[x.encode('latin1') for x in v]
    expected=b''.join(bytes([B,G,R,255]) if not alpha or i else bytes(4) for i in idx for R,G,B in [palette[i]])
    base,_=classic(13,11,1,2,meta);base=bytearray(base)
    struct.pack_into('>I',base,54,1)
    if meta:struct.pack_into('>I',base,50,1);base+=struct.pack('>I',5)+b'tool\0'
    base+=struct.pack('>I',(len(lines)+1)*4)
    for line in lines:base+=struct.pack('>I',len(line)+1)+line+b'\0'
    if meta:base+=bytes(6)
    return bytes(base),expected

def main():
 with tempfile.TemporaryDirectory() as work:
    r.TMP=work;r.build();count=0
    for n,alpha,meta,w,h in itertools.product((35,64,100,128,255,256),(0,1),(0,1),(23,93),(13,19)):
        d,expected=fixture(w,h,n,alpha,meta)
        hdr,out=r.run_asm(d);assert hdr[0]==1 and out==expected,(n,alpha,meta,w,h,hdr)
        assert r.guard(d)[0]==0
        count+=1
    d,expected=fixture(93,93,256,1,1)
    h,p=r.run_asm(d);assert h[0]==1 and p==expected
    # Invalid transport code inside a continuation palette line.
    i=d.index(b'IM1=');j=d.index(b'IM1=',i+4)
    bad=bytearray(d);bad[j+4]=0x70
    assert r.run_asm(bad)[0][0]!=1
    assert r.guard(bad)[0]==0
    print(count,'NewIcons multi-line arbitrary palette, external writer/reader exact, guards; max dimensions; malformed continuation')
if __name__=='__main__':main()
