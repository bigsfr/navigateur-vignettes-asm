"""Windows GUI test, synthetic files only. Python 3, Pillow (WebP), ffmpeg with libjxl.
python tests/native_v85.py --old old.exe --new new.exe --avif synthetic-supported.avif --out NEW-DIRECTORY
--inventory and --vp8 optionally point to the separate synthetic V84 benchmark folders.
"""
import argparse, csv, ctypes as C, hashlib, os, random, re, shutil, struct, subprocess, time
from ctypes import wintypes as W
from pathlib import Path
from PIL import Image
from test_sc6_v83 import fixture
ap=argparse.ArgumentParser(description=__doc__)
for a in ('old','new','avif','out','inventory','vp8'):
    ap.add_argument('--'+a,type=Path,required=a not in ('inventory','vp8'))
args=ap.parse_args()
out=args.out.resolve();out.mkdir(parents=True,exist_ok=False)
old=args.old.resolve();new=args.new.resolve()
u=C.WinDLL('user32');cb=C.WINFUNCTYPE(W.BOOL,W.HWND,W.LPARAM)
u.GetWindowThreadProcessId.argtypes=[W.HWND,C.POINTER(W.DWORD)]
u.PostMessageW.argtypes=[W.HWND,W.UINT,W.WPARAM,W.LPARAM];u.EnumWindows.argtypes=[cb,W.LPARAM]
def close(proc):
    @cb
    def visit(h,_):
        p=W.DWORD();u.GetWindowThreadProcessId(h,C.byref(p))
        if p.value==proc.pid:u.PostMessageW(h,16,0,0)
        return True
    u.EnumWindows(visit,0)
    try:proc.wait(6)
    except subprocess.TimeoutExpired:proc.terminate();proc.wait();raise RuntimeError('window did not close')
def key(f):
    v=f.stat();ft=v.st_mtime_ns//100+116444736000000000
    h=14695981039346656037
    for b in str(f).encode('mbcs').lower()+struct.pack('<QQI',v.st_size,ft,160):
        h=((h^b)*1099511628211)&0xffffffffffffffff
    return '%016X.v18'%h
def launch(exe,images,name,expected,inventory=False):
    site=out/name;site.mkdir();local=site/exe.name;shutil.copyfile(exe,local)
    startinfo=subprocess.STARTUPINFO()
    if inventory:startinfo.dwFlags|=subprocess.STARTF_USESHOWWINDOW;startinfo.wShowWindow=0
    p=subprocess.Popen([str(local)],cwd=site,env=dict(os.environ,VIGNETTES_START=str(images),VIGNETTES_WORKERS='4',NAV_PROFILE='1'),startupinfo=startinfo)
    deadline=time.monotonic()+40
    try:
        while p.poll() is None and time.monotonic()<deadline:
            logs=list(site.glob('navigateur-*.log'));s=logs[0].read_bytes().decode('latin1') if logs else ''
            assert all(x==str(images) for x in re.findall(r'scan dossier : ([^\r\n]+)',s))
            if inventory and re.search(r'scan termine : \d+ reconnus',s):break
            if not inventory and 'peinture finale generation 1' in s and len(list((site/'cache-vignettes').glob('*.v18')))==expected:break
            time.sleep(.01)
        else:raise AssertionError((name,p.poll(),s[-2300:]))
    finally:close(p)
    s=logs[0].read_bytes().decode('latin1');m=re.search(r'scan termine : (\d+) reconnus',s)
    assert m and int(m[1])==expected,(name,expected,m and m[1])
    assert 'EXCEPTION' not in s
    if not inventory:assert 'bilan placeholders : total=0' in s and 'echecs 0' in s
    return s,site/'cache-vignettes'
def payload(f,cache):
    b=(cache/key(f)).read_bytes()
    assert b[:4]==b'NV18' and len(b)==32+4*struct.unpack_from('<I',b,4)[0]*struct.unpack_from('<I',b,8)[0]
    return b[32:]
def ff(*params):return subprocess.check_output(['ffmpeg','-hide_banner','-loglevel','error','-xerror','-y',*map(str,params)],timeout=15,stderr=subprocess.PIPE)
def b32(x):return struct.pack('>I',x)
def box(t,b):return b32(len(b)+8)+t+b
src=out/'formats';src.mkdir();pairs=[]
for n in (24576,27136,0x76a0,32768):
    data,_,_=fixture(n)
    a=src/f'sc6-{n}-bsave.sc6';b=src/f'sc6-{n}-bare.sc6'
    a.write_bytes(data);b.write_bytes(data[7:]);pairs.append((a,b))
b=args.avif.read_bytes();n=int.from_bytes(b[:4],'big')
assert n>=32 and b[4:12]==b'ftypavif'
a=src/'regular.avif';a.write_bytes(b)
def avif64(major,compat):
    payload=major+b[12:16]+compat+b[28:n];assert len(payload)==n-16
    return b32(1)+b'ftyp'+struct.pack('>Q',n)+payload+b[n:]
for i,(major,compat) in enumerate(((b'avif',b'avif'),(b'mif1',b'avif'))):
    for ext in ('.avif','.mat'):
        f=src/f'wide-{i}{ext}';f.write_bytes(avif64(major,compat));pairs.append((a,f))
        if major==b'avif':assert ff('-i',a,'-f','rawvideo','-pix_fmt','bgra','-')==ff('-i',f,'-f','rawvideo','-pix_fmt','bgra','-')
# Small gray modular stream, standard encoder, raw / jxlc / one or two data extents.
pgm=out/'gray.pgm';pgm.write_bytes(b'P5\n16 16\n255\n'+bytes(16*[0,63,127,255]*4))
raw=src/'stream.jxl';ff('-i',pgm,'-c:v','libjxl','-effort','1','-distance','0',raw)
data=raw.read_bytes();assert data.startswith(b'\xff\x0a'),data[:16]
sig=b'\x00\x00\x00\x0cJXL \x0d\x0a\x87\x0a';ft=box(b'ftyp',b'jxl '+bytes(4)+b'jxl ')
for name,body in [('single',box(b'jxlp',b32(0x80000000)+data)),
                  ('empty-single-empty',box(b'jxlp',b32(0))+box(b'jxlp',b32(1)+data)+box(b'jxlp',b32(0x80000002))),
                  ('double',box(b'jxlp',b32(0)+data[:7])+box(b'jxlp',b32(0x80000001)+data[7:])),
                  ('jxlc',box(b'jxlc',data))]:
    f=src/(name+'.jxl');f.write_bytes(sig+ft+body);pairs.append((raw,f))
    if name!='empty-single-empty':assert ff('-i',f,'-f','rawvideo','-pix_fmt','gray','-')==pgm.read_bytes().split(b'255\n')[1]
_,c=launch(new,src,'formats-new',len(list(src.iterdir())))
for a,b in pairs:assert payload(a,c)==payload(b,c),(a.name,b.name)
print('AVIF/SC6/JXL',len(pairs),'pairs exact, independent ffmpeg AVIF/JXL',flush=True)
# Range of size, padding, quantizer and predictor choices. A/B byte-for-byte, not visual tolerance.
src=out/'vp8-variety';src.mkdir()
for i in range(32):
    rng=random.Random(i);w,h=((1,1),(3,7),(15,17),(16,16),(31,39),(161,121),(320,242),(503,361))[i%8]
    pic=Image.frombytes('RGB',(w,h),rng.randbytes(w*h*3));pic.save(src/f'{i}.webp',quality=(5,41,75,97)[i//8],method=4)
_,c0=launch(old,src,'vp8-old',32);_,c1=launch(new,src,'vp8-new',32)
for f in src.iterdir():assert payload(f,c0)==payload(f,c1),f.name
print('VP8 32 full thumbnail payloads exact vs baseline',flush=True)
if args.inventory:
    rows=[]
    for name,count in (('common',6000),('mixed',5400),('all-svg',6000)):
        src=(args.inventory/name).resolve()
        assert len(list(src.iterdir()))==6000
        for rep in range(6):
            for ver,exe in ([('old',old),('new',new)] if rep%2==0 else [('new',new),('old',old)]):
                s,_=launch(exe,src,f'inv-{name}-{rep}-{ver}',count,True)
                us=int(re.search(r'inventory_us=(\d+)',s)[1]);rows.append((name,rep,ver,count,us))
    with (out/'inventory.csv').open('w',newline='') as f:
        writer=csv.writer(f);writer.writerow(('group','repetition','version','accepted','inventory_us'));writer.writerows(rows)
if args.vp8:
    rows=[];src=args.vp8.resolve();assert len(list(src.iterdir()))==4
    for rep in range(6):
        actual={}
        for ver,exe in ([('old',old),('new',new)] if rep%2==0 else [('new',new),('old',old)]):
            s,c=launch(exe,src,f'perf-vp8-{rep}-{ver}',4)
            metric=re.search(r'format=WEBP cache=miss n=4 fail=0 mean_us=(\d+) lookup=\d+ read=\d+ decode\+dispatch=(\d+)',s)
            assert metric; rows.append((rep,ver,*map(int,metric.groups())))
            actual[ver]=[hashlib.sha256(payload(f,c)).digest() for f in sorted(src.iterdir())]
        assert actual['old']==actual['new']
    with (out/'vp8.csv').open('w',newline='') as f:
        writer=csv.writer(f);writer.writerow(('repetition','version','mean_us','decode_dispatch_us'));writer.writerows(rows)
print('SUCCESS',flush=True)
