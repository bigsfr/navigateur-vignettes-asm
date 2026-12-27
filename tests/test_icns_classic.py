"""Known classic ICNS representations; independently decode with Pillow.
Usage: python tests/test_icns_classic.py RAW_PROBE OLD_ENTRY NEW_ENTRY NEW_WORK
Raw probe uses the exact NASM decoder, pipeline uses actual DecodeThumb/cache.
"""
from pathlib import Path
import collections,csv,hashlib,io,itertools,os,random,struct,subprocess,sys
from PIL import Image
from PIL.IcnsImagePlugin import IcnsFile
sizes={16:(b'is32',b's8mk'),32:(b'il32',b'l8mk'),48:(b'ih32',b'h8mk'),128:(b'it32',b't8mk')}
def chunk(tag,body):return tag+struct.pack('>I',len(body)+8)+body
def family(parts):
    body=b''.join(parts);return b'icns'+struct.pack('>I',len(body)+8)+body
def rle(data):
    out=bytearray();i=0
    while i<len(data):
        j=i+1
        while j<len(data) and j-i<130 and data[j]==data[i]:j+=1
        if j-i>=3:
            out.extend((j-i+125,data[i]));i=j;continue
        j=i+1
        while j<len(data) and j-i<128:
            if j+2<len(data) and data[j]==data[j+1]==data[j+2]:break
            j+=1
        out.append(j-i-1);out.extend(data[i:j]);i=j
    return bytes(out)
def insize(n,mode,mask,variant):
    im=Image.new('RGBA',(n,n));im.putdata([((x//7*23+y//9*11+variant*13)%256,(x//3*11+y//7*43)%256,(x+y*3+variant*7)%256,(x*3+y*17+variant*19)%256 if mask else 255) for y in range(n) for x in range(n)])
    rgb=im.convert('RGB')
    raw=rgb.tobytes() if mode=='raw' else b''.join(rle(band.tobytes()) for band in rgb.split())
    if mode=='rle':assert len(raw)!=n*n*3
    if n==128:raw=bytes(4)+raw
    icon,alpha=sizes[n];parts=[chunk(icon,raw)]
    if mask:parts.append(chunk(alpha,im.getchannel('A').tobytes()))
    if variant%2:parts.reverse()
    return parts,im
def read(n,path):
    with path.open('rb') as f:return IcnsFile(f).getimage((n,n,1)).convert('RGBA')
def pipeline(exe,work,files,target):
    cache=work/'cache';cache.mkdir(parents=True);dump=work/'dump';dump.mkdir()
    rows=list(csv.DictReader(io.StringIO(subprocess.check_output([str(exe),str(cache),'ok','1',str(target),*map(str,files)],text=True,env={**os.environ,'PHOTO84_DUMP':str(dump)}))))
    assert all(r['acquired']==r['released'] and r['invalid_release']==r['live_bitmaps']=='0' for r in rows)
    d={(r['name'],r['pass']):r for r in rows}
    return d,dump
def same(dump,a,b):
    return next(dump.glob(a.name+'-*.bgra')).read_bytes()==next(dump.glob(b.name+'-*.bgra')).read_bytes()
def main(raw,old,new,work):
    work.mkdir();r=random.Random(44);nraw=0;fixtures=[]
    for n,mode,mask,variant in itertools.product(sizes,('raw','rle'),(False,True),range(2)):
        parts,im=insize(n,mode,mask,variant)
        f=work/f'{n}-{mode}-{mask}-{variant}.icns';f.write_bytes(family(parts))
        pi=read(n,f);assert pi.tobytes()==im.tobytes(),f
        p=f.with_suffix('.png');pi.save(p);fixtures.append((f,p))
        out=f.with_suffix('.bgra')
        for target in (32,64,160,256):
            result=subprocess.check_output([str(raw),str(f),str(target),str(out)],text=True).strip()
            assert result==f'1 {n} {n}' and out.read_bytes()==pi.tobytes('raw','BGRA'),(f,target,result)
            nraw+=1
    print('raw independent Pillow pixel tests',nraw,flush=True)
    # All single representations in the actual thumbnail pipeline at two sizes.
    for target in (64,160):
        d,dump=pipeline(new,work/f'pipeline-{target}',[p for pair in fixtures for p in pair],target)
        for a,b in fixtures:
            assert d[a.name,'0']['ok']==d[b.name,'0']['ok']=='1'
            assert d[a.name,'1']['route']==d[b.name,'1']['route']==str(ord('C'))
            assert same(dump,a,b),(a,target)
        print('target',target,len(fixtures),'ICNS/PNG pixel pairs, cold/warm exact',flush=True)
    # Multi-representation selection, random chunk order.
    parts=[]
    for n in sizes:parts.extend(insize(n,'rle',True,3)[0])
    r.shuffle(parts);f=work/'multi.icns';f.write_bytes(family(parts))
    for target,wanted in ((32,32),(40,48),(64,128),(160,128),(256,128)):
        p=work/f'multi-ref-{target}.png';pi=read(wanted,f);pi.save(p)
        out=work/f'multi-{target}.bgra'
        result=subprocess.check_output([str(raw),str(f),str(target),str(out)],text=True).strip()
        assert result==f'1 {wanted} {wanted}' and out.read_bytes()==pi.tobytes('raw','BGRA')
        d,dump=pipeline(new,work/f'multi-{target}',[f,p],target);assert same(dump,f,p)
    # Existing supported modern PNG remains priority when both exist.
    p=work/'modern.png';Image.new('RGBA',(32,32),(111,222,33,125)).save(p)
    classic,_=insize(128,'rle',True,0)
    f=work/'png-preferred.icns';f.write_bytes(family(classic+[chunk(b'icp5',p.read_bytes())]))
    d,a=pipeline(old,work/'old-modern',[f,p],160)
    d,b=pipeline(new,work/'new-modern',[f,p],160)
    assert same(a,f,p) and same(b,f,p) and next(a.glob(f.name+'-*.bgra')).read_bytes()==next(b.glob(f.name+'-*.bgra')).read_bytes()
    print('5 mixed-size choices, original PNG selection unchanged')
    # Explicitly unrelated/no-image ICNS is not accepted.
    file=work/'unknown.icns';file.write_bytes(family([chunk(b'TOC ',b'irrelevant')]))
    out=work/'unknown.bgra'
    assert subprocess.check_output([str(raw),str(file),'160',str(out)],text=True).startswith('0 ')
if __name__=='__main__':main(*map(lambda p:Path(p).resolve(),sys.argv[1:]))
