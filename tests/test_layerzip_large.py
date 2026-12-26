"""Sparse ZIP32 synthetic fixtures checked with Python ZIP and Pillow.
No actual external assets, no unpack. Full NASM DecodeThumb POSIX shim.
"""
import io, os, struct, subprocess as S, tempfile, pathlib as P, zipfile, zlib, random
from PIL import Image
ROOT=P.Path(__file__).resolve().parents[1]
def oracle():
    im=Image.new('RGBA',(160,160));im.putdata([((x*13)%256,(y*11)%256,(x+3*y)%256,(x+y*5)%256) for y in range(160) for x in range(160)])
    b=io.BytesIO();im.save(b,format='PNG');return b.getvalue(),im.tobytes('raw','BGRA')
PNG, BGRA=oracle()
DUMMY=70*1024*1024
ZEROCRC=0
zeros=b'\0'*(1024*1024)
for _ in range(70): ZEROCRC=zlib.crc32(zeros,ZEROCRC)

def archive(path, mime=b'image/openraster', *, big=True, bad=None, comment=b'', reverse=False):
    """Sparse hole models the layer bytes; headers/central use standard ZIP32."""
    rows=[(b'mimetype',mime,0),(b'layer0.raw',None if big else b'\0'*400,0),(b'mergedimage.png',PNG,0)]
    if reverse: rows=[rows[0],rows[2],rows[1]]
    if bad=='duplicate-mime': rows.append(rows[0])
    if bad=='count-cap':rows += [(f'x{i}'.encode(),b'',0) for i in range(1022)]
    if bad=='cd-cap':rows += [(f'x{i}'.encode(),b'',0) for i in range(16)]
    if bad=='mixed-ok':rows.append((b'stack.xml',b'<image/>',8))
    if bad=='duplicate': rows.append(rows[-1] if rows[-1][0]==b'mergedimage.png' else rows[1])
    if bad=='oversize-area':rows=[(n,p[:16]+struct.pack('>II',8192,8192)+p[24:] if n==b'mergedimage.png' else p,m) for n,p,m in rows]
    if bad=='oversize-dim':rows=[(n,p[:16]+struct.pack('>I',8193)+p[20:] if n==b'mergedimage.png' else p,m) for n,p,m in rows]
    if bad=='missing':rows=[e for e in rows if e[0]!=b'mergedimage.png']
    if bad=='fake-name':rows=[(n.replace(b'mergedimage.png',b'mergedimage.pnG'),p,m) for n,p,m in rows]
    if bad=='nulname':rows=[(n.replace(b'layer0.raw',b'layer\0.raw'),p,m) for n,p,m in rows]
    if bad=='deflate-preview':rows=[(n,p,8 if n==b'mergedimage.png' else m) for n,p,m in rows]
    central=[]
    with path.open('wb') as f:
        for i,(name,raw,method) in enumerate(rows):
            off=f.tell()
            is_png=name==b'mergedimage.png'
            crc=ZEROCRC if raw is None else zlib.crc32(raw)
            usize=DUMMY if raw is None else len(raw)
            if bad=='bad-mime-crc' and name==b'mimetype':crc^=1
            if method==8:
                co=zlib.compressobj(wbits=-15);compressed=co.compress(raw)+co.flush()
            else:compressed=raw
            size=DUMMY if raw is None else len(compressed)
            if bad=='oversize-png' and is_png:size=usize=8388609
            if bad=='oversize-file' and raw is None:size=usize=0x80000000
            flags=0x800 if bad=='utf8-ok' else 0
            extra=b''
            attr=(0x81a4<<16)
            if is_png:
                if bad=='encrypted':flags=1
                if bad=='descriptor':flags=8
                if bad=='crc':crc^=1
                if bad=='symlink':attr=0xa1ff<<16
                if bad=='reparse':attr|=0x0400
                if bad=='directory':attr=(0x41ff<<16)|0x10
                if bad=='extra':extra=b'\x01\x00\x00\x00'
            localflags=flags^(0x800 if is_png and bad=='local-flags' else 0)
            localname=name[:-1]+b'X' if is_png and bad=='local-name' else name
            f.write(struct.pack('<I5H3I2H',0x04034b50,20,localflags,method,0,0,crc,size,usize,len(localname),len(extra)))
            f.write(localname);f.write(extra)
            if compressed is None:f.seek(size,1)
            else:
                f.write(compressed)
                if size>len(compressed):f.seek(size-len(compressed),1)
            centraloff=off+1 if is_png and bad=='offset' else off
            centralsize=0xffffffff if is_png and bad=='zip64' else size
            commententry=b'c'*65535 if bad=='cd-cap' and i>=3 else b''
            central.append(struct.pack('<I6H3I5H2I',0x02014b50,0x0314,20,flags,method,0,0,crc,centralsize,usize,len(name),len(extra),len(commententry),1 if bad=='disk' else 0,0,attr,centraloff)+name+extra+commententry)
        start=f.tell()
        if bad=='order':central.reverse()
        if bad=='overlap':central[1]=central[1][:42]+central[0][42:46]+central[1][46:]
        directory=b''.join(central);f.write(directory)
        f.write(struct.pack('<I4H2IH',0x06054b50,0,0,len(central),len(central),len(directory)+(1 if bad=='cd-extent' else 0),start,len(comment)))
        f.write(comment)
        if bad=='trailing':f.write(b'garbage')
    if not bad or bad in ('utf8-ok','mixed-ok'):
        with zipfile.ZipFile(path) as z:
            assert z.read('mimetype')==mime and Image.open(io.BytesIO(z.read('mergedimage.png'))).tobytes('raw','BGRA')==BGRA
            assert z.getinfo('layer0.raw').file_size==(DUMMY if big else 400)
            if big:
                info=z.getinfo('layer0.raw');start=info.header_offset+30+len(info.filename.encode())+len(info.extra)
                P.Path(str(path)+'.range').write_text(f'{start} {start+info.compress_size}\n')
if __name__=='__main__':
 with tempfile.TemporaryDirectory(prefix='lzbig-') as td:
    d=P.Path(td);o=d/'probe.o'
    S.run([os.environ['NASM'],'-f','elf64','-I',str(ROOT)+'/',str(ROOT/'tests/profile/probe.asm'),'-o',str(o)],cwd=ROOT,check=True)
    S.run(['cc','-O2','-pthread','-c',str(ROOT/'tests/layerzip_large_pipeline.c'),'-o',str(d/'probe-c.o')],check=True)
    defs={l.split()[-1] for l in S.check_output(['nm','--defined-only',str(d/'probe-c.o')],text=True).splitlines() if l.strip()}
    und={l.split()[-1] for l in S.check_output(['nm','-u',str(o)],text=True).splitlines() if l.strip()}
    (d/'stubs.c').write_text('#include <stdlib.h>\n#include <stdio.h>\n#include <stdint.h>\n'+'\n'.join(f'__attribute__((ms_abi)) uintptr_t {n}(void){{fprintf(stderr,"unexpected Win32 shim: {n}\\n");abort();}}' for n in sorted(und-defs)))
    S.run(['cc','-O2','-pthread','-no-pie',str(d/'probe-c.o'),str(d/'stubs.c'),str(o),'-o',str(d/'test')],check=True)
    ref=d/'ref.bgra';ref.write_bytes(BGRA);cache=d/'cache';cache.mkdir();specs=[]
    def add(name,*args,mode=0,**kw):
        p=d/name;archive(p,*args,**kw);specs.append(f'{mode}:{p}')
    add('small.ora',big=False)
    add('large.ora')
    add('large.kra',b'application/x-krita',reverse=True)
    add('utf8.ora',bad='utf8-ok',comment=b'c'*65535)
    add('mixed.KRA',b'application/x-krita',bad='mixed-ok')
    for k in ('duplicate','duplicate-mime','bad-mime-crc','oversize-dim','oversize-area','oversize-png','oversize-file','count-cap','cd-cap','missing','fake-name','nulname','deflate-preview','encrypted','descriptor','crc','symlink','reparse','directory','extra','local-flags','local-name','offset','zip64','disk','order','overlap','cd-extent','trailing'):
        add('bad-'+k+'.ora',bad=k)
    add('bad-mime.kra')
    add('bad-wrong-ext.jpg')
    for mode in (1,2,3,4,5,6):add(f'race-{mode}.ora',mode=mode)
    S.run([str(d/'test'),str(cache),str(ref),*specs],env=dict(os.environ,NAV_PROFILE='0'),cwd=d,check=True,timeout=120)
    prof=d/'cache-profile';prof.mkdir()
    S.run([str(d/'test'),str(prof),str(ref),specs[1],specs[2]],env=dict(os.environ,NAV_PROFILE='1'),cwd=d,check=True,timeout=120)
