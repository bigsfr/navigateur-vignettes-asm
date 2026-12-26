"""libwebp (Pillow) + independent integer geometry, alpha and checker oracle."""
from pathlib import Path
import numpy as np
from PIL import Image
def compare(dump,folder):
    rows={}
    for path in sorted(Path(dump).glob('*.webp-*.bgra')):
        name,w,h=path.stem.rsplit('-',2);w=int(w);h=int(h)
        with Image.open(Path(folder)/name) as im: a=np.asarray(im.convert('RGBA'))
        def axis(n,d):
            f=np.clip(((np.arange(d)*2+1)*n*128)//d-128,0,(n-1)*256)
            return f>>8,np.minimum((f>>8)+1,n-1),f%256
        y,y1,fy=axis(a.shape[0],h);x,x1,fx=axis(a.shape[1],w)
        fx=fx[None,:,None];fy=fy[:,None,None]
        # Up to about 4.26 billion for the joint alpha-weighted accumulator.
        p,q,r,s=[a[sy[:,None],sx].astype(np.int64) for sy,sx in [(y,x),(y,x1),(y1,x),(y1,x1)]]
        t=(p*(256-fx)+q*fx+128)>>8;b=(r*(256-fx)+s*fx+128)>>8
        ordinary=(t*(256-fy)+b*fy+128)>>8
        weights=[(256-fx)*(256-fy), fx*(256-fy), (256-fx)*fy,fx*fy]
        alpha=sum(k*z[:,:,3:] for k,z in zip(weights,(p,q,r,s)))
        rgbs=sum(k*z[:,:,3:]*z[:,:,:3] for k,z in zip(weights,(p,q,r,s)))
        mix=(rgbs+alpha//2)//np.maximum(alpha,1)
        alpha8=(alpha+32768)>>16
        rgb=np.where(alpha==255*65536,ordinary[:,:,:3],mix)
        yy,xx=np.indices((h,w))
        bg=176+48*(((xx//8)^(yy//8))&1)[:,:,None]
        ref=(rgb*alpha8+bg*(255-alpha8)+127)//255
        got=np.fromfile(path,np.uint8).reshape((h,w,4))
        assert np.all(got[:,:,3]==255)
        err=np.abs(got[:,:,:3][:,:,::-1]-ref)
        rows[name]={'mae':float(err.mean()),'max':int(err.max()),'p99':float(np.quantile(err,.99))}
    return rows
if __name__=='__main__':
    import sys,json
    print(json.dumps(compare(*sys.argv[1:]),indent=2))
