"""Generate bounded, fully synthetic EMF/EMZ fixtures and malformed mutations."""
import struct as s,gzip,random
def rec(t,b=b''):
    b+=bytes((-len(b))%4);return s.pack('<II',t,len(b)+8)+b
def words(*v):return s.pack('<'+'I'*len(v),*(x&0xffffffff for x in v))
def font(handle=1,face='DejaVu Sans',height=-48,extended=True):
    # LOGFONTW: signed height/width/escapement/orientation, weight, 8 bytes, 32 UTF16 units.
    lf=s.pack('<iiiii8B',height,0,0,0,400,0,0,0,0,0,0,0,0)+face.encode('utf-16le').ljust(64,b'\0')
    assert len(lf)==92
    return rec(82,words(handle)+lf+bytes(264 if extended else 228))
def text(value='VIGNETTES',x=20,y=90,dx=28, options=4):
    u=value.encode('utf-16le');n=len(u)//2;off=76+((len(u)+3)//4)*4
    b=words(x,y-48,x+n*dx,y,1)+s.pack('<ff',1.,1.)+words(x,y,n,76,options,0,0,800,160,off)+u.ljust(off-76,b'\0')+words(*([dx]*n))
    return rec(84,b)
def plus(t,flags=0,p=b''):return s.pack('<HHII',t,flags,12+len(p),len(p))+p
def comment(*rs):
    b=b'EMF+'+b''.join(rs);return rec(70,words(len(b))+b)
def pack(records,w=800,h=160,headsize=108,handles=8):
    eof=rec(14,words(0,16,20));body=b''.join(records)+eof;head=words(1,headsize,0,0,w-1,h-1,0,0,w*10,h*10,0x464d4520,0x10000,headsize+len(body),len(records)+2,handles,0,0,0,1920,1080,508,286)
    if headsize==108:head+=words(0,0,0,508000,286000)
    assert len(head)==headsize
    return head+body
def classic(w=800,h=160,face='DejaVu Sans',textvalue='VIGNETTES',extended=True,dual=False,headsize=108):
    records=[]
    if dual:records.append(comment(plus(0x4001,1,words(0xdbc01002,0,96,96)),plus(0x4004)))
    records.extend([rec(17,words(8)),rec(9,words(w,h)),rec(11,words(w,h)),rec(22,words(24)),rec(18,words(1)),font(1,face,-48,extended),rec(37,words(1)),rec(24,words(0x305070)),rec(33),rec(30,words(0,0,w,h)),text(textvalue,x=20,y=90,dx=28),rec(34,words(-1)),rec(38,words(2,0,3,0,0x101010)),rec(39,words(3,0,0xb0c0d0,0)),rec(37,words(2)),rec(37,words(3)),rec(43,words(w//2,h//2,w-10,h-10))])
    if dual:records.append(comment(plus(0x4002)))
    return pack(records,w,h,headsize=headsize)
def records(b):
    pos=0
    while pos<len(b):
      t,n=s.unpack_from('<II',b,pos);assert n>=8 and n%4==0 and pos+n<=len(b)
      yield t,pos,n;pos+=n
def bad_cases(b):
    rows=list(records(b));d={t:i for t,i,n in rows};out={}
    def change(name,off,val,fmt='I'):
      a=bytearray(b);s.pack_into('<'+fmt,a,off,val);out[name]=bytes(a)
    for n,off,v in [('wrong-type',0,2),('bad-headsize',4,84),('bad-signature',40,0),('bad-version',44,2),('wrong-bytes',48,len(b)-4),('wrong-count',52,999),('handles-zero',56,0),('too-many-handles',56,1024),('reserved',56,0x10001),('description',60,1),('palette',68,1),('opengl',96,1),('bounds-invert',16,0xffffffff),('frame-empty',32,0),('device-zero',72,0),('micrometers-zero',100,0),('escape-record',d[18],105),('record-zero',d[18]+4,0),('record-unaligned',d[18]+4,9),('record-overflow',d[18]+4,0xfffffffc),('bad-extents',d[9]+8,0),('bad-mapmode',d[17]+8,9),('bad-bkmode',d[18]+8,3),('bad-align',d[22]+8,4),('font-handle-zero',d[82]+8,0),('font-handle-oob',d[82]+8,8),('font-height-zero',d[82]+12,0),('font-height-huge',d[82]+12,0x7fffffff),('font-rotation',d[82]+20,1),('font-weight',d[82]+28,1001),('select-absent',d[37]+8,7),('select-invalid-stock',d[37]+8,0x800000ff),('text-count-zero',d[84]+44,0),('text-count-too-big',d[84]+44,4097),('text-offset-short',d[84]+48,4),('text-offset-wrap',d[84]+48,0xfffffffe),('text-offset-odd',d[84]+48,77),('text-unsafe-opt',d[84]+52,0x2000),('text-dx-overlap',d[84]+72,76),('text-dx-unaligned',d[84]+72,77),('text-dx-wrap',d[84]+72,0xfffffffc),('text-scale-nan',d[84]+28,0x7fc00000),('text-scale-negative',d[84]+32,0xbf800000),('text-coordinate-huge',d[84]+36,0x7fffffff),('restore-nonrelative',d[34]+8,1),('save-wrong-size',d[33]+4,12),('pen-invalid-style',d[38]+12,3),('brush-invalid-style',d[39]+12,3),('duplicate-handle',d[39]+8,2),('eof-size',d[14]+4,16),('eof-palette',d[14]+8,1),('eof-last-size',d[14]+16,24)]:change(n,off,v)
    change('unpaired-low-surrogate',d[84]+76,0xdc00,'H');change('unpaired-high-surrogate',d[84]+76,0xd800,'H')
    a=bytearray(b);a[d[82]+40:d[82]+104]=b'A\0'*32;out['font-name-unterminated']=bytes(a)
    a=bytearray(b);a[d[84]+s.unpack_from('<I',b,d[84]+72)[0]:d[84]+s.unpack_from('<I',b,d[84]+72)[0]+4]=words(0xffffffff);out['dx-negative']=bytes(a)
    return out
if __name__=='__main__':
    from pathlib import Path
    p=Path(__import__('sys').argv[1]);p.mkdir()
    for name,b in [('classic',classic()),('dual',classic(dual=True)),('minimal88',classic(headsize=88,extended=False)),('tall',classic(w=160,h=800,textvalue='TEST',extended=False)),('tiny',classic(w=80,h=2,textvalue='X',extended=False))]:
      (p/(name+'.emf')).write_bytes(b);(p/(name+'.emz')).write_bytes(gzip.compress(b,mtime=0))
