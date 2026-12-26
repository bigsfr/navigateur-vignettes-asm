"""Write standards-shaped RIFF/ALPH fixtures using synthetic colors only."""
from pathlib import Path
from io import BytesIO
import struct
import numpy as np
from PIL import Image,ImageCms
def chunks(raw):
    pos=12;out={}
    while pos+8<=len(raw):
        tag=raw[pos:pos+4];size=struct.unpack_from('<I',raw,pos+4)[0]
        out[tag]=raw[pos+8:pos+8+size];pos+=8+size+(size&1)
    return out
def chunk(tag,b):
    return tag+struct.pack('<I',len(b))+b+b'\0'*(len(b)&1)
def riff(ch):
    body=b'WEBP'+b''.join(chunk(k,v) for k,v in ch)
    return b'RIFF'+struct.pack('<I',len(body))+body
def generate(folder):
    folder=Path(folder)
    w,h=319,217; y,x=np.indices((h,w))
    rgb=np.stack([(x+y)%256,(3*x+2*y)%256,(4*y)%256],axis=2).astype('uint8')
    alpha=((x*7+y*13+(x//6)*39)%256).astype('int32')
    im=Image.fromarray(rgb)
    b=BytesIO();im.save(b,'WEBP',quality=78,method=4);vp8=chunks(b.getvalue())[b'VP8 ']
    header=b'\x10\0\0\0'+(w-1).to_bytes(3,'little')+(h-1).to_bytes(3,'little')
    left=np.zeros_like(alpha);left[:,1:]=alpha[:,:-1]
    top=np.zeros_like(alpha);top[1:,:]=alpha[:-1,:]
    tl=np.zeros_like(alpha);tl[1:,1:]=alpha[:-1,:-1]
    for f in range(4):
        pred=[np.zeros_like(alpha),left.copy(),top.copy(),np.clip(left+top-tl,0,255)][f]
        if f:
            pred[0,1:]=alpha[0,:-1];pred[1:,0]=alpha[:-1,0]
        data=bytes([f<<2])+((alpha-pred)&255).astype('uint8').tobytes()
        raw=riff([(b'VP8X',header),(b'ALPH',data),(b'VP8 ',vp8)])
        p=folder/f'rawalpha-filter{f}.webp';p.write_bytes(raw)
        assert np.array_equal(np.asarray(Image.open(p).convert('RGBA'))[:,:,3],alpha)
    # Extended case near 516 kB, synthetic ICC and EXIF, alpha spatial blocks.
    w=h=2048;rng=np.random.default_rng(81584)
    y,x=np.indices((h,w),dtype=np.uint16)
    n=rng.integers(0,256,(h,w),np.uint8).astype('uint16')//16
    rgb=np.stack([((x//(k+1)+y//(4-k)+n)%256).astype(np.uint8) for k in range(3)],axis=2)
    im=Image.fromarray(rgb).convert('RGBA');grid=rng.integers(1,256,(153,153),np.uint8)
    im.putalpha(Image.fromarray(grid).resize(im.size,Image.Resampling.NEAREST))
    profile=ImageCms.ImageCmsProfile(ImageCms.createProfile('sRGB')).tobytes()
    # Only non-private, explicitly synthetic EXIF description; never fetch ICC/EXIF.
    exif=Image.Exif();exif[270]='synthetic photo test '*6+' fictitious.'
    # Binary bracket then scan the local range; WebP size is not strictly monotone.
    memo={}
    def enc(q):
        if q not in memo:
            b=BytesIO();im.save(b,'WEBP',quality=q,method=2,icc_profile=profile,exif=exif.tobytes());memo[q]=b.getvalue()
        return memo[q]
    lo,hi=0,100
    while lo<=hi:
        mid=(lo+hi)//2
        if len(enc(mid))<516124:lo=mid+1
        else:hi=mid-1
    for q in range(max(0,hi-2),min(100,lo+2)+1):enc(q)
    q=min(memo,key=lambda q:abs(len(memo[q])-516124))
    best=memo[q]
    path=folder/'replica2048.webp';path.write_bytes(best)
    sizes={k.decode():len(v) for k,v in chunks(best).items()}
    assert list(sizes)==['VP8X','ICCP','ALPH','VP8 ','EXIF'];print(path.name,len(best),sizes)
if __name__=='__main__':
    import sys
    generate(sys.argv[1])
