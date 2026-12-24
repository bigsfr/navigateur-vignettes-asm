import struct,sys
class BR:
    def __init__(s,data): s.d=data;s.pos=0
    def read(s,n):
        v=0
        for i in range(n):
            byte=s.d[s.pos>>3]; bit=(byte>>(s.pos&7))&1; v|=bit<<i; s.pos+=1
        return v
CL_ORDER=[17,18,0,1,2,3,4,5,16,6,7,8,9,10,11,12,13,14,15]
DIST=[(0,1),(1,0),(1,1),(-1,1),(0,2),(2,0),(1,2),(-1,2),(2,1),(-2,1),(2,2),(-2,2),(0,3),(3,0),(1,3),(-1,3),(3,1),(-3,1),(2,3),(-2,3),(3,2),(-3,2),(0,4),(4,0),(1,4),(-1,4),(4,1),(-4,1),(3,3),(-3,3),(2,4),(-2,4),(4,2),(-4,2),(0,5),(3,4),(-3,4),(4,3),(-4,3),(5,0),(1,5),(-1,5),(5,1),(-5,1),(2,5),(-2,5),(5,2),(-5,2),(4,4),(-4,4),(3,5),(-3,5),(5,3),(-5,3),(0,6),(6,0),(1,6),(-1,6),(6,1),(-6,1),(2,6),(-2,6),(6,2),(-6,2),(4,5),(-4,5),(5,4),(-5,4),(3,6),(-3,6),(6,3),(-6,3),(0,7),(7,0),(1,7),(-1,7),(5,5),(-5,5),(7,1),(-7,1),(4,6),(-4,6),(6,4),(-6,4),(2,7),(-2,7),(7,2),(-7,2),(3,7),(-3,7),(7,3),(-7,3),(5,6),(-5,6),(6,5),(-6,5),(8,0),(4,7),(-4,7),(7,4),(-7,4),(8,1),(8,2),(6,6),(-6,6),(8,3),(5,7),(-5,7),(7,5),(-7,5),(8,4),(6,7),(-6,7),(7,6),(-7,6),(8,5),(7,7),(-7,7),(8,6),(8,7)]
class Huff:
    def __init__(s,lengths):
        s.counts=[0]*16; s.syms=[]
        for i,l in enumerate(lengths):
            if l: s.counts[l]+=1
        s.single=None
        nz=[i for i,l in enumerate(lengths) if l]
        if len(nz)==1: s.single=nz[0]; return
        # canonical codes map (len,code)->sym
        s.map={}; code=0; nextc=[0]*16
        for l in range(1,16):
            nextc[l]=code; code=(code+s.counts[l])<<1
        for i,l in enumerate(lengths):
            if l: s.map[(l,nextc[l])]=i; nextc[l]+=1
    def decode(s,br):
        if s.single is not None: return s.single
        code=0
        for l in range(1,16):
            code=(code<<1)|br.read(1)
            if (l,code) in s.map: return s.map[(l,code)]
        raise ValueError('bad huff')
def read_code(br,alpha,log=None):
    if br.read(1):
        num=br.read(1); is8=br.read(1); s0=br.read(8 if is8 else 1)
        lengths=[0]*alpha; lengths[s0]=1
        if num: s1=br.read(8); lengths[s1]=1
        if log is not None: log.append(f'simple{num+1}')
        return Huff(lengths)
    numcl=br.read(4)+4; cl=[0]*19
    for i in range(numcl): cl[CL_ORDER[i]]=br.read(3)
    clh=Huff(cl)
    if br.read(1):
        x=br.read(3); maxsym=2+br.read(2+2*x)
    else: maxsym=alpha
    lengths=[0]*alpha; i=0; prev=8; tokens=0
    while i<alpha and tokens<maxsym:
        tokens+=1
        sym=clh.decode(br)
        if sym<16:
            lengths[i]=sym;i+=1
            if sym: prev=sym
        elif sym==16:
            rep=3+br.read(2)
            for _ in range(rep): lengths[i]=prev;i+=1
        elif sym==17:
            rep=3+br.read(3); i+=rep
        else:
            rep=11+br.read(7); i+=rep
    if log is not None: log.append(f'normal maxsym={maxsym}/{alpha} nz={sum(1 for l in lengths if l)} maxlen={max(lengths)}')
    return Huff(lengths)
def prefix(br,p):
    if p<4: return p+1
    extra=(p-2)>>1; return (2+(p&1))<<extra | 0, extra
def prefixval(br,p):
    if p<4: return p+1
    extra=(p-2)>>1; off=(2+(p&1))<<extra; return off+br.read(extra)+1
def read_group(br,cachebits,log=None):
    ga=280+(1<<cachebits if cachebits else 0)
    return [read_code(br,a,log) for a in (ga,256,256,256,40)]
def decode_pixels(br,w,h,groups,cachebits,meta=None):
    cache=[0]*(1<<cachebits) if cachebits else []
    out=[]; x=y=0
    def insert(p):
        if cachebits: cache[((0x1e35a7bd*p)&0xffffffff)>>(32-cachebits)]=p
    while len(out)<w*h:
        if meta:
            mbits,etx,entropy=meta
            g=(entropy[(y>>mbits)*etx+(x>>mbits)]>>8)&0xffff
            grp=groups[g]
        else: grp=groups[0]
        sym=grp[0].decode(br)
        if sym<256:
            r=grp[1].decode(br); b=grp[2].decode(br); a=grp[3].decode(br)
            p=(a<<24)|(r<<16)|(sym<<8)|b; out.append(p); insert(p); x+=1
            if x==w: x=0;y+=1
        elif sym<280:
            length=prefixval(br,sym-256); dcode=prefixval(br,grp[4].decode(br))
            if dcode<=120:
                xi,yi=DIST[dcode-1]; dist=max(1,xi+yi*w)
            else: dist=dcode-120
            for _ in range(length):
                p=out[-dist]; out.append(p); insert(p); x+=1
                if x==w: x=0;y+=1
        else:
            p=cache[sym-280]; out.append(p); insert(p); x+=1
            if x==w: x=0;y+=1
    return out
def entropy_image(br,w,h,log):
    cachebits=br.read(4) if br.read(1) else 0
    log.append(f'  sub {w}x{h} cache={cachebits}')
    grp=read_group(br,cachebits,log)
    return decode_pixels(br,w,h,[grp],cachebits)
def avg(a,b): return tuple(((a>>s)&255)+((b>>s)&255)//1//2 if False else (((a>>s)&255)+((b>>s)&255))//2 for s in (24,16,8,0))
def pack(ch): return (ch[0]<<24)|(ch[1]<<16)|(ch[2]<<8)|ch[3]
def chans(p): return tuple((p>>s)&255 for s in (24,16,8,0))
def predict(mode,L,T,TL,TR):
    if mode==1:return L
    if mode==2:return T
    if mode==3:return TR
    if mode==4:return TL
    A=lambda a,b: pack(avg(a,b))
    if mode==5:return A(A(L,TR),T)
    if mode==6:return A(L,TL)
    if mode==7:return A(L,T)
    if mode==8:return A(TL,T)
    if mode==9:return A(T,TR)
    if mode==10:return A(A(L,TL),A(T,TR))
    if mode==11:
        dL=sum(abs(t-tl) for t,tl in zip(chans(T),chans(TL)))
        dT=sum(abs(l-tl) for l,tl in zip(chans(L),chans(TL)))
        return L if dL<dT else T
    if mode==12:
        return pack(tuple(max(0,min(255,l+t-tl)) for l,t,tl in zip(chans(L),chans(T),chans(TL))))
    if mode==13:
        a=A(L,T)
        def half(av,tl):
            d=av-tl; d=d//2 if d>=0 else -((-d)//2); return max(0,min(255,av+d))
        return pack(tuple(half(av,tl) for av,tl in zip(chans(a),chans(TL))))
    return 0xff000000
def decode(data,log):
    assert data[:4]==b'RIFF' and data[8:12]==b'WEBP'
    pos=12; chunk=None
    while pos+8<=len(data):
        cc=data[pos:pos+4]; sz=struct.unpack('<I',data[pos+4:pos+8])[0]
        if cc==b'VP8L': chunk=data[pos+8:pos+8+sz]
        pos+=8+sz+(sz&1)
    br=BR(chunk); assert br.read(8)==0x2f
    W=br.read(14)+1; H=br.read(14)+1; alpha=br.read(1); ver=br.read(3)
    log.append(f'{W}x{H} alpha={alpha} ver={ver}')
    curW=W; transforms=[]
    while br.read(1):
        t=br.read(2)
        if t in (0,1):
            bits=br.read(3)+2; tx=(curW+(1<<bits)-1)>>bits; ty=(H+(1<<bits)-1)>>bits
            log.append(f'transform {t} bits={bits} tiles={tx}x{ty}')
            sub=entropy_image(br,tx,ty,log)
            transforms.append((t,bits,sub,tx,None))
        elif t==2:
            log.append('transform 2 subgreen'); transforms.append((2,0,None,0,None))
        else:
            nc=br.read(8)+1; log.append(f'transform 3 palette nc={nc}')
            pal=entropy_image(br,nc,1,log)
            for i in range(1,nc):
                pal[i]=pack(tuple((a+b)&255 for a,b in zip(chans(pal[i]),chans(pal[i-1]))))
            wb=3 if nc<=2 else 2 if nc<=4 else 1 if nc<=16 else 0
            transforms.append((3,wb,pal,nc,curW))
            curW=(curW+(1<<wb)-1)>>wb
    cachebits=br.read(4) if br.read(1) else 0
    log.append(f'main cache={cachebits} curW={curW}')
    meta=None; ngroups=1
    if br.read(1):
        mbits=br.read(3)+2; etx=(curW+(1<<mbits)-1)>>mbits; ety=(H+(1<<mbits)-1)>>mbits
        log.append(f'meta bits={mbits} tiles={etx}x{ety}')
        entropy=entropy_image(br,etx,ety,log)
        ngroups=max((p>>8)&0xffff for p in entropy)+1
        log.append(f'ngroups={ngroups}')
        meta=(mbits,etx,entropy)
    groups=[]
    for g in range(ngroups):
        lg=[]; groups.append(read_group(br,cachebits,lg)); log.append(f' group{g}: '+', '.join(lg))
    pix=decode_pixels(br,curW,H,groups,cachebits,meta)
    log.append(f'bits consumed {br.pos}/{len(chunk)*8}')
    for t,bits,sub,aux,aux2 in reversed(transforms):
        if t==2:
            pix=[pack((a,r+g&255 if False else (r+g)&255,g,(b+g)&255)) for a,r,g,b in map(chans,pix)]
        elif t==1:
            out=[]
            for y in range(H):
                for x in range(curW):
                    tile=sub[(y>>bits)*aux+(x>>bits)]
                    g2r=tile&255; g2b=(tile>>8)&255; r2b=(tile>>16)&255
                    def s8(v): return v-256 if v>=128 else v
                    a,r,g,b=chans(pix[y*curW+x])
                    nr=(r+((s8(g2r)*s8(g))>>5))&255
                    nb=(b+((s8(g2b)*s8(g))>>5)+((s8(r2b)*s8(nr))>>5))&255
                    out.append(pack((a,nr,g,nb)))
            pix=out
        elif t==0:
            out=[0]*(curW*H)
            for y in range(H):
                for x in range(curW):
                    res=pix[y*curW+x]
                    if y==0: pred=0xff000000 if x==0 else out[x-1]
                    elif x==0: pred=out[(y-1)*curW]
                    else:
                        mode=(sub[(y>>bits)*aux+(x>>bits)]>>8)&0xf
                        L=out[y*curW+x-1]; T=out[(y-1)*curW+x]; TL=out[(y-1)*curW+x-1]
                        TR=out[y*curW] if x==curW-1 else out[(y-1)*curW+x+1]
                        pred=predict(mode,L,T,TL,TR)
                    out[y*curW+x]=pack(tuple((r+p)&255 for r,p in zip(chans(res),chans(pred))))
            pix=out
        elif t==3:
            wb=bits; nc=aux; origW=aux2; pal=sub; out=[]
            bpp=8>>wb
            for y in range(H):
                for x in range(origW):
                    g=(pix[y*curW+(x>>wb)]>>8)&255
                    idx=g if wb==0 else (g>>((x&((1<<wb)-1))*bpp))&((1<<bpp)-1)
                    out.append(pal[idx] if idx<nc else 0)
            pix=out; curW=origW
    return W,H,pix
if __name__=='__main__':
    for fn in sys.argv[1:]:
        log=[]
        try:
            W,H,pix=decode(open(fn,'rb').read(),log)
            ref=open(fn.replace('.webp','.bgra'),'rb').read()
            bgra=b''.join(struct.pack('<I',p) for p in pix)
            print(fn,'REF_OK' if bgra==ref else 'REF_DIFF')
        except Exception as e:
            print(fn,'REF_ERR',e)
        print('\n'.join(log))
