"""Generate non-private RGB fixtures using libjpeg/libwebp via Pillow."""
from io import BytesIO
from pathlib import Path
import numpy as np
from PIL import Image
def generate(folder):
    folder=Path(folder); folder.mkdir(exist_ok=True)
    for w,h in [(720,1280),(2048,2048),(640,480),(3072,3072)]:
        rng=np.random.default_rng(w+89)
        noise=rng.integers(0,256,(h,w),np.uint8)
        x=np.arange(w,dtype=np.uint16)[None,:];y=np.arange(h,dtype=np.uint16)[:,None]
        a=np.empty((h,w,3),np.uint8)
        for k in range(3): a[:,:,k]=((x//(k+1)+y//(4-k)+(noise.astype(np.uint16)//(16 if w==2048 else 4)))%256)
        im=Image.fromarray(a)
        if w==720:
            for tag,kw in [('baseline',{}),('progressive',{'progressive':True}),('opt420',{'optimize':True}),('s422',{'subsampling':1}),('s444',{'subsampling':0})]:
                best=None
                for q in range(26,100,2):
                    b=BytesIO();im.save(b,'JPEG',quality=q,**kw); raw=b.getvalue()
                    if not best or abs(len(raw)-340000)<abs(len(best)-340000):best=raw
                    if len(raw)>=340000:break
                (folder/(tag+'.jpg')).write_bytes(best)
        elif w==2048:
            best=None
            for q in [8,16,24,32,40,50,60,70,80,85,90]:
                b=BytesIO();im.save(b,'WEBP',quality=q,method=2); raw=b.getvalue()
                if not best or abs(len(raw)-516124)<abs(len(best)-516124):best=raw
                if len(raw)>516124:break
            (folder/'photo2048.webp').write_bytes(best)
            # Match the reported extended-container topology without real metadata:
            # synthetic ICC profile, varied alpha, synthetic EXIF description.
            from PIL import ImageCms
            import struct
            profile=ImageCms.ImageCmsProfile(ImageCms.createProfile('sRGB')).tobytes()
            exif=Image.Exif();exif[270]='synthetic photo test '*6
            def chunk_sizes(raw):
                off=12;out={}
                while off+8<=len(raw):
                    tag=raw[off:off+4];n=struct.unpack_from('<I',raw,off+4)[0]
                    out[tag]=n;off+=8+n+(n%2)
                return out
            rgba=im.convert('RGBA')
            grid=rng.integers(1,256,(192,192),np.uint8)
            rgba.putalpha(Image.fromarray(grid).resize(im.size,Image.Resampling.NEAREST))
            rb=None
            for q in [18,25,32,40,47,54,60,65]:
                b=BytesIO();rgba.save(b,'WEBP',method=2,quality=q,icc_profile=profile,exif=exif.tobytes());raw=b.getvalue()
                sizes=chunk_sizes(raw)
                if rb is None or abs(sizes[b'VP8 ']-475442)<abs(chunk_sizes(rb)[b'VP8 ']-475442):rb=raw
                if sizes[b'VP8 ']>475442:break
            assert list(chunk_sizes(rb))==[b'VP8X',b'ICCP',b'ALPH',b'VP8 ',b'EXIF']
            (folder/'extended2048.webp').write_bytes(rb)
            im2=Image.new('RGB',(w,h),(23,33,45));im2.save(folder/'flat2048.webp',quality=80)
        elif w==640:
            im.save(folder/'small.webp',quality=70);im.save(folder/'lossless.webp',lossless=True)
        else:Image.new('RGB',(w,h),(33,44,55)).save(folder/'cap3072.webp',quality=80)
if __name__=='__main__':
    import sys
    generate(sys.argv[1])
