"""Real DecodeThumb/GIF request-buffer regression. No Windows UI claim.
Build probes using tests/photo84/build.py. Use a new work directory.
python tests/test_gif_capacity_entry.py OLD_PROBE NEW_PROBE NEW_WORK
"""
from pathlib import Path
import collections,csv,hashlib,io,os,struct,subprocess,sys
from PIL import Image
import numpy as np
old,new,work=map(lambda p:Path(p).resolve(),sys.argv[1:]);work.mkdir();images=work/'fixture';images.mkdir()
pairs=[]
for i,(width,height) in enumerate(((16,16),(1024,1024),(1025,1025),(1537,769),(1920,1080))):
    x=np.arange(width,dtype=np.uint16)[None,:];y=np.arange(height,dtype=np.uint16)[:,None]
    im=Image.fromarray(((x//3+y//4+(x^y)%11)%256).astype('uint8'),'P')
    im.putpalette([x for k in range(256) for x in (k,k*7%256,255-k)])
    gif=images/f'{i}-{width}x{height}.gif';png=gif.with_suffix('.png')
    im.save(gif,optimize=False,interlace=True,**({'transparency':0} if i%2 else {}))
    Image.open(gif).convert('RGBA').save(png);pairs.append((gif,png))
paths=[p for pair in pairs for p in pair]
def run(exe,name,size):
    cache=work/f'cache-{name}-{size}';cache.mkdir();dump=work/f'dump-{name}-{size}';dump.mkdir()
    rows=list(csv.DictReader(io.StringIO(subprocess.check_output([str(exe),str(cache),'ok','1',str(size),*map(str,paths)],text=True,env={**os.environ,'PHOTO84_DUMP':str(dump)}))))
    r={(x['name'],x['pass']):x for x in rows}
    assert all(x['acquired']==x['released'] and x['invalid_release']==x['live_bitmaps']=='0' for x in rows)
    raw=lambda f:next(dump.glob(f.name+'-*.bgra')).read_bytes()
    return r,raw
for size in (64,160,256):
    a,aa=run(old,'old',size);b,bb=run(new,'new',size);failed=0
    for gif,png in pairs:
        assert b[(gif.name,'0')]['ok']=='1' and b[(gif.name,'1')]['route']==str(ord('C')),gif.name
        assert b[(png.name,'0')]['ok']=='1' and b[(png.name,'1')]['route']==str(ord('C')),png.name
        assert bb(gif)==bb(png),(gif.name,size,'reference pixels')
        before=a[(gif.name,'0')]
        if before['ok']=='1':assert aa(gif)==bb(gif)
        else:
            assert before['reason']=='4' and before['detail']=='16',(gif.name,before)
            failed+=1
    print('target',size,'old refused',failed,'new 5/5 GIF exact with independent PNG, cold+warm',flush=True)
