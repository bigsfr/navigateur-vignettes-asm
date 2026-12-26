"""Validate the entire source alpha plane plus RGB rounding via host libwebp."""
from pathlib import Path
import tempfile,subprocess,sys,json
import numpy as np
from PIL import Image
exe,dir=map(lambda x:Path(x).resolve(),sys.argv[1:]);results={}
with tempfile.TemporaryDirectory() as t:
    for p in sorted(dir.glob('*.webp')):
        if p.name.startswith('cap3072'):continue
        output=Path(t)/'output.bgra'
        run=subprocess.run([exe,p,output],check=True,capture_output=True,text=True)
        im=np.asarray(Image.open(p).convert('RGBA'));got=np.fromfile(output,np.uint8).reshape(im.shape)
        errors=np.abs(im.astype('int16')-got[:,:,[2,1,0,3]].astype('int16'))
        n=int(np.sum(errors[:,:,3]!=0));assert n==0,(p,n)
        col=errors[:,:,:3];result={'alphaExactPixels':int(im.shape[0]*im.shape[1]),'rgbMean':round(float(col.mean()),5),'rgbMax':int(col.max())}
        assert result['rgbMean']<.10 and result['rgbMax']<=8,(p,result)
        results[p.name]=result
print(json.dumps(results,indent=2))
