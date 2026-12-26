"""Known pixels; independent packers for raw/TVDC. No fixture dependency."""
import struct,tempfile,itertools
import test_retro_amiga as r
def image(order,tv=False):
    w,h=5,4; rows=[[(5+x+y,10+2*x,8+y,15-x) for x in range(w)] for y in range(h)]
    table=[0,5,1,6,7,8,2,10,9,11,15,-1,14,13,12,16]
    tab=struct.pack('>16h',*table)
    payload=bytearray()
    for row in rows:
        if tv:
            for c in order:
                last=0; pos=0;codes=[]
                while pos<w:
                    v=row[pos][c-1];delta=v-last;last=v
                    n=1
                    if delta==0:
                        while pos+n<w and row[pos+n][c-1]==v:n+=1
                        codes += [0,n-1]
                    else:codes.append(table.index(delta))
                    pos+=n
                if len(codes)%2:codes+=[0]
                payload.extend(a*16+b for a,b in zip(codes[::2],codes[1::2]))
        else:
            for pix in row:payload.extend(pix[c-1] for c in order)
    def make(pay):
        fields=[(b'DGBL',struct.pack('>HHHBB',w,h,5 if tv else 0,1,1)),(b'DPEL',struct.pack('>I',len(order))+b''.join(struct.pack('>HH',j,8) for j in order)),(b'DLOC',struct.pack('>4H',w,h,0,0))]
        if tv:fields += [(b'TVDC',tab)]
        body=b'DEEP'+b''.join(r.chunk(*x) for x in fields)+r.chunk(b'DBOD',pay)
        return b'FORM'+struct.pack('>I',len(body))+body
    expected=b''.join(bytes([b,g,rr,a if 4 in order else 255]) for row in rows for rr,g,b,a in row)
    return make,payload,expected
def main():
  with tempfile.TemporaryDirectory() as t:
    r.TMP=t;r.build()
    for n in (3,4):
      for order in itertools.permutations(range(1,n+1)):
        for tv in (0,1):
          mk,p,expected=image(order,tv);h,result=r.run_asm(mk(p))
          assert h[0]==1 and expected==result,(order,tv,h,result)
          assert r.run_asm(mk(p[:-1]))[0][0]!=1
      for tv in (0,1):
        mk,p,expected=image(tuple(range(1,n+1)),tv)
        rc,details=r.guard(mk(p));assert rc==0,(rc,details)
        for i in range(len(p)):assert r.run_asm(mk(p[:i]))[0][0]!=1
    print('DEEP raw + TVDC: 60 layouts/orderings BGRA exact, 4 guarded rasters; truncated DBOD rejected')
if __name__=='__main__':main()
