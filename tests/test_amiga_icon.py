"""Normal image subset; optional independent oracle: amigainfo 0.7.0 (WTFPL)."""
import itertools,struct,tempfile
import test_retro_amiga as r
def fixture(w,h,revision,depth,drawer):
    head=bytearray(78);struct.pack_into('>HH',head,0,0xe310,1)
    struct.pack_into('>hhH',head,12,w,h,4)
    struct.pack_into('>I',head,22,1);head[47]=revision;head[48]=2 if drawer else 3
    if drawer:struct.pack_into('>I',head,66,1);head+=bytes(56)
    head+=struct.pack('>hhhhhIBBI',0,0,w,h,depth,1,(1<<depth)-1,0,0)
    pix=[[(7*x+3*y)%(1<<depth) for x in range(w)] for y in range(h)]
    for bit in range(depth):
        for row in pix:
            bits=''.join(str((p>>bit)&1) for p in row)
            bits+='0'*(-len(bits)%16)
            head+=int(bits,2).to_bytes(len(bits)//8,'big')
    pal=([0,0xffffffff,0xff000000,0xffff8800] if not revision else [0,0xff000000,0xffffffff,0xff3b67a2,0xff7b7b7b,0xffafafaf,0xffaa907c,0xffffa997])
    return bytes(head),b''.join(struct.pack('<I',pal[i]) for row in pix for i in row)
def main():
  try:import amigainfo as ref
  except ImportError:ref=None
  with tempfile.TemporaryDirectory() as t:
    r.TMP=t;r.build();count=0
    for w,rev,dep,drawer in itertools.product((1,15,16,17,33),(0,1),(1,2,3),(0,1)):
        if not rev and dep==3:continue
        d,expected=fixture(w,3,rev,dep,drawer)
        hdr,out=r.run_asm(d);assert hdr[0]==1 and out==expected,(w,rev,dep,drawer,hdr)
        if ref:
            external=ref.to_image(ref.load(d)).convert('RGBA').tobytes('raw','BGRA')
            assert out==external
        assert r.run_asm(d[:-1])[0][0]!=1
        count+=1
    rc,details=r.guard(d);assert rc==0,(rc,details)
    print(f'INFO: {count} pixel-exact classic icon fixtures, truncations rejected; external reference:',bool(ref))
if __name__=='__main__':main()
