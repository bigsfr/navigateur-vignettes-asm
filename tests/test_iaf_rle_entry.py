"""IAF external RLE wrapper: synthetic BMP8 oracle. Run only on fresh paths.
Linux: python tests/photo84/build.py . /tmp/iaf-probe
       python tests/test_iaf_rle_entry.py /tmp/iaf-probe/entry /tmp/new-iaf-fixtures
Windows: see tests/native_iaf_rle.py.
Pillow is a fixture/reference decoder, not an application dependency.
"""
from pathlib import Path
import collections, csv, io, itertools, os, struct, subprocess, sys
from PIL import Image

def fixture(dir):
    dir.mkdir()
    palette=[(i,i*7%256,255-i) for i in range(256)]
    pal=b''.join(bytes((b,g,r,0)) for r,g,b in palette)
    pairs=[]
    for variant in range(3):
        w,h=80,95
        # BI_RGB: long horizontal colour runs, external wrapper shrinks.
        im=Image.new('P',(w,h)); im.putpalette([x for col in palette for x in col])
        im.putdata([((x//16)*23+(y//19)*47+variant*31)%256 for y in range(h) for x in range(w)])
        b=io.BytesIO();im.save(b,'BMP')
        # RLE8 internal bitmap: external wrapping expands short runs.
        rows=[];pixels=[]
        for y in range(h):
            row=[];x=0
            while x<w:
                val=(variant*47+y//9*13+x*3)%256
                n=min(w-x,(x+y+variant)%13+1);row.extend([val]*n);x+=n
            pixels.extend(row); rows.append(b''.join(bytes((len(list(c)),k)) for k,c in itertools.groupby(row))+b'\0\0')
        body=b''.join(reversed(rows))+b'\0\1'
        rle=b'BM'+struct.pack('<IHHI',1078+len(body),0,0,1078)+struct.pack('<IiiHHIIiiII',40,w,h,1,8,1,len(body),0,0,256,256)+pal+body
        assert list(Image.open(io.BytesIO(rle)).convert('RGB').getdata())==[palette[p] for p in pixels]
        for kind,bmp in [('rgb',b.getvalue()),('rle',rle)]:
            wrap=bytearray(bytes(8)+struct.pack('<I',0x80000000|len(bmp)))
            for value,run in itertools.groupby(bmp):
                n=len(list(run))
                while n:
                    take=min(255,n);wrap.extend((value,take));n-=take
            assert (len(wrap)<len(bmp))==(kind=='rgb')
            a=dir/f'{kind}-{variant}.iaf';a.write_bytes(wrap)
            b=dir/f'{kind}-{variant}.bmp';Image.open(io.BytesIO(bmp)).convert('RGB').save(b)
            pairs.append((a,b))
    # Unsupported benign non-image inputs are not accepted as a bitmap.
    bad=dir/'not-a-bitmap.iaf'
    bad.write_bytes(bytes(8)+struct.pack('<I',0x80000000|26)+bytes([65,26])+bytes(52))
    return pairs,[bad]

def check_probe(exe,work):
    work.mkdir();pairs,bad=fixture(work/'images')
    cache=work/'cache';cache.mkdir();dump=work/'dump';dump.mkdir()
    rows=list(csv.DictReader(io.StringIO(subprocess.check_output([str(exe),str(cache),'ok','1','160',*[str(x) for pair in pairs for x in pair],*map(str,bad)],text=True,env={**os.environ,'PHOTO84_DUMP':str(dump)}))))
    keyed={ (r['name'],r['pass']):r for r in rows }
    for a,b in pairs:
        for phase in ('0','1'):
            x,y=[keyed[(f.name,phase)] for f in (a,b)]
            assert x['ok']==y['ok']=='1',(a.name,phase)
            assert all(x[k]==y[k] for k in ('w','h','digest'))
            if phase=='1':assert int(x['route'])==int(y['route'])==ord('C')
        aa,bb=[next(dump.glob(f.name+'-*.bgra')).read_bytes() for f in (a,b)]
        assert aa==bb
    assert all(r['ok']=='0' for r in rows if r['name']==bad[0].name)
    assert len(list(cache.iterdir()))==12
    assert all(r['acquired']==r['released'] and r['invalid_release']==r['live_bitmaps']=='0' for r in rows)
    print('PASS 6 IAF/BMP raster pairs exact (compressed and expanded wrapper), 24 cold/warm successes, unrelated input refused, cache exact.')

if __name__=='__main__':check_probe(Path(sys.argv[1]).resolve(),Path(sys.argv[2]).resolve())
