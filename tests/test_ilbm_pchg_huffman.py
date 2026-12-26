"""Generate a Vigna static tree independently from palette byte frequencies.
Pixel expectations are computed from the specified colours, not the decoder."""
import collections,heapq,itertools,struct,tempfile
import test_retro_amiga as r
from test_ilbm_pchg import fixture
def compress(raw):
    counter=itertools.count()
    q=[(n,next(counter),x) for x,n in collections.Counter(raw).items()]
    heapq.heapify(q)
    while len(q)>1:
        a,_,x=heapq.heappop(q);b,_,y=heapq.heappop(q)
        heapq.heappush(q,(a+b,next(counter),(x,y)))
    tree=q[0][2]; words=[]; codes={}
    def emit(node,path):
        l,rr=node
        if isinstance(rr,tuple):dest=emit(rr,path+'1')
        else:codes[rr]=path+'1'
        if isinstance(l,tuple):emit(l,path+'0')
        else:words.append(256+l);codes[l]=path+'0'
        pos=len(words);words.append((dest-pos)*2 if isinstance(rr,tuple) else rr)
        return pos
    emit(tree,'')
    bits=''.join(codes[b] for b in raw);bits+='0'*(-len(bits)%32)
    return struct.pack('>II',len(words)*2,len(raw))+struct.pack('>'+'h'*len(words),*words)+int(bits,2).to_bytes(len(bits)//8,'big')
def main():
  with tempfile.TemporaryDirectory() as t:
    r.TMP=t;r.build()
    for f in (1,2):
        d,expected=fixture(f)
        off=d.index(b'PCHG')
        size=int.from_bytes(d[off+4:off+8],'big')
        header=d[off+8:off+28]
        enc=compress(d[off+28:off+8+size])
        def make(e):
            c=r.chunk(b'PCHG',b'\0\1'+header[2:]+e)
            body=d[8:off]+c+d[off+8+size+(size&1):]
            return b'FORM'+struct.pack('>I',len(body))+body
        sample=make(enc)
        h,p=r.run_asm(sample);assert h[0]==1 and p==expected,(h,p)
        for i in range(len(enc)):
            h,_=r.run_asm(make(enc[:i]));assert h[0]!=1
        for offset in (0,4):
            h,_=r.run_asm(make(enc[:offset]+bytes.fromhex('fffffffe')+enc[offset+4:]));assert h[0]!=1
        rc,details=r.guard(sample);assert rc==0,(rc,details)
        print(f'PCHG compressed layout {f}: exact BGRA, {len(enc)} truncated payloads rejected, guarded source/output/work passed')
if __name__=='__main__':main()
