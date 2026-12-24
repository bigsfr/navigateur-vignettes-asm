#!/usr/bin/env python3
# Prototype Python de validation du decodeur JP2/J2K (miroir de jp2.inc).
# Aucune librairie codec : parse boxes/marqueurs, tier2, MQ, EBCOT, DWT.
import struct, math

def ceildiv(a,b): return -((-a)//b)

MQ_STATES=[
(0x5601,1,1,1),(0x3401,2,6,0),(0x1801,3,9,0),(0x0AC1,4,12,0),
(0x0521,5,29,0),(0x0221,38,33,0),(0x5601,7,6,1),(0x5401,8,14,0),
(0x4801,9,14,0),(0x3801,10,14,0),(0x3001,11,17,0),(0x2401,12,18,0),
(0x1C01,13,20,0),(0x1601,29,21,0),(0x5601,15,14,1),(0x5401,16,14,0),
(0x5101,17,15,0),(0x4801,18,16,0),(0x3801,19,17,0),(0x3401,20,18,0),
(0x3001,21,19,0),(0x2801,22,19,0),(0x2401,23,20,0),(0x2201,24,21,0),
(0x1C01,25,22,0),(0x1801,26,23,0),(0x1601,27,24,0),(0x1401,28,25,0),
(0x1201,29,26,0),(0x1101,30,27,0),(0x0AC1,31,28,0),(0x09C1,32,29,0),
(0x08A1,33,30,0),(0x0521,34,31,0),(0x0441,35,32,0),(0x02A1,36,33,0),
(0x0221,37,34,0),(0x0141,38,35,0),(0x0111,39,36,0),(0x0085,40,37,0),
(0x0049,41,38,0),(0x0025,42,39,0),(0x0015,43,40,0),(0x0009,44,41,0),
(0x0005,45,42,0),(0x0001,45,43,0),(0x5601,46,46,0)]

class MQ:
    def __init__(self,data):
        self.d=data; self.bp=0
        self.C=(self.byte(0)<<16)
        self.CT=0
        self.bytein()
        self.C=(self.C<<7)&0xFFFFFFFF
        self.CT-=7
        self.A=0x8000
        self.ctx=[[0,0] for _ in range(19)]  # state,mps
        self.ctx[0][0]=4; self.ctx[17][0]=3; self.ctx[18][0]=46
        init=globals().get('INITCTX')
        if init:
            for i,v in enumerate(init):
                if v is not None: self.ctx[i]=list(v)
    def byte(self,i):
        return self.d[i] if 0<=i<len(self.d) else 0xFF
    def bytein(self):
        b=self.byte(self.bp)
        if b==0xFF:
            nb=self.byte(self.bp+1)
            if nb>0x8F:
                self.C=(self.C+0xFF00)&0xFFFFFFFF; self.CT=8
            else:
                self.bp+=1; b=self.byte(self.bp)
                self.C=(self.C+(b<<9))&0xFFFFFFFF; self.CT=7
        else:
            self.bp+=1; b=self.byte(self.bp)
            self.C=(self.C+(b<<8))&0xFFFFFFFF; self.CT=8
    def renorm(self):
        while True:
            if self.CT==0: self.bytein()
            self.A=(self.A<<1)&0xFFFF; self.C=(self.C<<1)&0xFFFFFFFF; self.CT-=1
            if self.A&0x8000: break
    def decode(self,cx):
        st,mps=self.ctx[cx]
        qe,nmps,nlps,sw=MQ_STATES[st]
        self.A-=qe
        if (self.C>>16)<qe:
            # LPS exchange
            if self.A<qe:
                self.A=qe; d=mps; self.ctx[cx][0]=nmps
            else:
                self.A=qe; d=1-mps
                if sw: self.ctx[cx][1]=1-mps
                self.ctx[cx][0]=nlps
            self.renorm(); return d
        else:
            self.C=(self.C-(qe<<16))&0xFFFFFFFF
            if self.A&0x8000:
                return mps
            # MPS exchange
            if self.A<qe:
                d=1-mps
                if sw: self.ctx[cx][1]=1-mps
                self.ctx[cx][0]=nlps
            else:
                d=mps; self.ctx[cx][0]=nmps
            self.renorm(); return d

class RawBits:
    def __init__(self,data):
        self.d=data; self.pos=0; self.prev=0; self.cur=0; self.left=0
    def bit(self):
        if self.left==0:
            b=self.d[self.pos] if self.pos<len(self.d) else 0xFF
            self.pos+=1
            if self.prev==0xFF:
                self.cur=b&0x7F; self.left=7
            else:
                self.cur=b; self.left=8
            self.prev=b
        self.left-=1
        return (self.cur>>self.left)&1

class HdrBits(RawBits):
    pass

class TagTree:
    def __init__(self,w,h):
        self.w=w; self.h=h; self.levels=[]
        while True:
            self.levels.append((w,h))
            if w==1 and h==1: break
            w=(w+1)//2; h=(h+1)//2
        self.levels.reverse()  # root first
        self.nodes=[[[ -1,0] for _ in range(w*h)] for (w,h) in self.levels]
    def decode(self,bits,x,y,threshold):
        # returns True if value < threshold known
        # path from root to leaf
        path=[]
        cx,cy=x,y
        for li in range(len(self.levels)-1,-1,-1):
            path.append((li,cx,cy)); cx//=2; cy//=2
        path.reverse()
        parent_low=0
        for (li,cx,cy) in path:
            w,h=self.levels[li]
            node=self.nodes[li][cy*w+cx]
            if node[1]<parent_low: node[1]=parent_low
            while node[0]<0 and node[1]<threshold:
                if bits.bit():
                    node[0]=node[1]
                else:
                    node[1]+=1
            if node[1]>=threshold:
                return False
            parent_low=node[0] if node[0]>=0 else node[1]
        return True
    def value(self,x,y):
        w,h=self.levels[-1]
        return self.nodes[-1][y*w+x][0]

# ---------- parametres ----------
class CompParam:
    def __init__(self):
        self.nl=0; self.cbw=6; self.cbh=6; self.style=0; self.trans=1
        self.precincts=None  # list (ppx,ppy) par resolution
        self.qstyle=0; self.guard=2; self.qexp=[]; self.qmant=[]
    def copy(self):
        c=CompParam(); c.__dict__.update(self.__dict__)
        c.precincts=list(self.precincts) if self.precincts else None
        c.qexp=list(self.qexp); c.qmant=list(self.qmant); return c
    def pp(self,r):
        if self.precincts and r<len(self.precincts): return self.precincts[r]
        return (15,15)
    def nbands(self): return 1+3*self.nl
    def band_index(self,r,b):
        return 0 if r==0 else 1+3*(r-1)+(b-1)

def parse_cod(payload,cp,main):
    # retourne (scod, prog, layers, mct) si main sinon scod
    i=0; scod=payload[i]; i+=1
    prog=layers=mct=None
    if main:
        prog=payload[i]; layers=struct.unpack('>H',payload[i+1:i+3])[0]; mct=payload[i+3]; i+=4
    cp.nl=payload[i]; cp.cbw=payload[i+1]+2; cp.cbh=payload[i+2]+2
    cp.style=payload[i+3]; cp.trans=payload[i+4]; i+=5
    if scod&1:
        cp.precincts=[(payload[i+k]&15,payload[i+k]>>4) for k in range(cp.nl+1)]
    else:
        cp.precincts=None
    return scod,prog,layers,mct

def parse_qcd(payload,cp):
    sq=payload[0]; cp.qstyle=sq&31; cp.guard=sq>>5
    rest=payload[1:]
    if cp.qstyle==0:
        cp.qexp=[b>>3 for b in rest]; cp.qmant=[0]*len(rest)
    elif cp.qstyle==1:
        v=struct.unpack('>H',rest[:2])[0]
        cp.qexp=[v>>11]; cp.qmant=[v&0x7FF]
    elif cp.qstyle==2:
        cp.qexp=[]; cp.qmant=[]
        for k in range(0,len(rest),2):
            v=struct.unpack('>H',rest[k:k+2])[0]
            cp.qexp.append(v>>11); cp.qmant.append(v&0x7FF)
    else:
        raise ValueError('qstyle')
    # etendre style1 (derived) plus tard selon nl

def quant_for(cp,band,r,b,depth):
    # retourne (exp,mant,delta)
    gain=0 if b==0 else (2 if b==3 else 1)
    if cp.qstyle==1:
        # derived: eps_b = eps0 - floor(log2?) : eps pour bande: 
        # spec: eps_b = eps_LL - (NL - r) pour r>0? verif empirique
        if r==0:
            e=cp.qexp[0]; m=cp.qmant[0]
        else:
            e=cp.qexp[0]-(r-1); m=cp.qmant[0]
    else:
        e=cp.qexp[band]; m=cp.qmant[band]
    Rb=depth+gain
    delta=(1.0+m/2048.0)*(2.0**(Rb-e))
    return e,m,delta

class Jp2Error(Exception): pass

def parse_container(data):
    if data[:2]==b'\xff\x4f':
        return data,None,None
    if len(data)<12 or data[:12]!=bytes.fromhex('0000000c6a5020200d0a870a'):
        raise Jp2Error('signature')
    cs=None; colr=None; cdef=None; ihdr=None
    i=0
    while i+8<=len(data):
        ln,typ=struct.unpack('>I4s',data[i:i+8])
        hdr=8
        if ln==1:
            ln=struct.unpack('>Q',data[i+8:i+16])[0]; hdr=16
        elif ln==0:
            ln=len(data)-i
        if ln<hdr or i+ln>len(data): raise Jp2Error('box len')
        body=data[i+hdr:i+ln]
        if typ==b'jp2c': cs=body
        elif typ==b'jp2h':
            k=0
            while k+8<=len(body):
                l2,t2=struct.unpack('>I4s',body[k:k+8])
                if l2<8 or k+l2>len(body): raise Jp2Error('subbox')
                b2=body[k+8:k+l2]
                if t2==b'ihdr': ihdr=b2
                elif t2==b'colr': colr=b2
                elif t2==b'cdef': cdef=b2
                elif t2 in (b'pclr',b'cmap'): raise Jp2Error('palette')
                k+=l2
        i+=ln
        if ln==0: break
    if cs is None: raise Jp2Error('no jp2c')
    return cs,colr,cdef

def markers_main(cs):
    # retourne dict + offset premier SOT
    pos=0; out=[]
    while pos+2<=len(cs):
        m=struct.unpack('>H',cs[pos:pos+2])[0]
        if m==0xFF90: break
        if m in (0xFF4F,):
            out.append((m,b'')); pos+=2; continue
        if pos+4>len(cs): raise Jp2Error('trunc marker')
        L=struct.unpack('>H',cs[pos+2:pos+4])[0]
        if L<2 or pos+2+L>len(cs): raise Jp2Error('marker len')
        out.append((m,cs[pos+4:pos+2+L])); pos+=2+L
    return out,pos

def decode(data,thumb=0,spans=None):
    cs,colr,cdef=parse_container(data)
    main_markers,pos=markers_main(cs)
    siz=None; cod=None; qcd=None; coc={}; qcc={}; poc=None; ppm=b''; rgn=False
    ppm_pending=0
    for m,p in main_markers:
        if m==0xFF51: siz=p
        elif m==0xFF52: cod=p
        elif m==0xFF5C: qcd=p
        elif m==0xFF53: coc[p]=True
        elif m==0xFF5D: qcc[p]=True
        elif m==0xFF5F: poc=p
        elif m==0xFF60:
            # PPM : Zppm, puis par partie Nppm(32 bits)+Ippm ; un Ippm
            # peut continuer au marqueur PPM suivant (ppm_pending)
            q=p[1:]
            while q:
                if ppm_pending==0:
                    if len(q)<4: raise Jp2Error('ppm trunc')
                    ppm_pending=struct.unpack('>I',q[:4])[0]; q=q[4:]
                k=min(ppm_pending,len(q))
                ppm+=q[:k]; q=q[k:]; ppm_pending-=k
        elif m==0xFF5E: rgn=True
    if siz is None or cod is None or qcd is None: raise Jp2Error('missing')
    if rgn: raise Jp2Error('rgn refuse')
    (rsiz,xsiz,ysiz,xosiz,yosiz,xtsiz,ytsiz,xtosiz,ytosiz,csiz)=struct.unpack('>HIIIIIIIIH',siz[:36])
    comps=[]
    for c in range(csiz):
        ssiz,xr,yr=siz[36+3*c:36+3*c+3]
        comps.append(dict(depth=(ssiz&127)+1,signed=bool(ssiz&128),xr=xr,yr=yr))
    if csiz>4: raise Jp2Error('csiz')
    base=CompParam(); scod,prog,layers,mct=parse_cod(cod,base,True)
    parse_qcd(qcd,base)
    params=[base.copy() for _ in range(csiz)]
    for p in coc:
        if csiz<257: c=p[0]; rest=p[1:]
        else: c=struct.unpack('>H',p[:2])[0]; rest=p[2:]
        # COC: Scoc + SPcoc
        cp=params[c]; parse_cod(rest,cp,False)
    for p in qcc:
        if csiz<257: c=p[0]; rest=p[1:]
        else: c=struct.unpack('>H',p[:2])[0]; rest=p[2:]
        parse_qcd(rest,params[c])
    poc_main=parse_poc(poc,csiz) if poc else None
    # tuiles
    ntx=ceildiv(xsiz-xtosiz,xtsiz); nty=ceildiv(ysiz-ytosiz,ytsiz)
    ntiles=ntx*nty
    # scan tile-parts
    tile_parts={t:[] for t in range(ntiles)}
    tile_params={}; tile_poc={}; tile_scod={}
    while pos+2<=len(cs):
        m=struct.unpack('>H',cs[pos:pos+2])[0]
        if m==0xFFD9: break
        if m!=0xFF90: raise Jp2Error(f'expected SOT {m:04x} @{pos}')
        if pos+12>len(cs): raise Jp2Error('sot trunc')
        L=struct.unpack('>H',cs[pos+2:pos+4])[0]
        isot,psot=struct.unpack('>HI',cs[pos+4:pos+10])
        tpsot,tnsot=cs[pos+10],cs[pos+11]
        part_start=pos
        pos+=2+L
        # tile header
        ppt=b''
        tparams=None; tpoc=None; tscod=None
        while True:
            if pos+2>len(cs): raise Jp2Error('tile hdr trunc')
            mm=struct.unpack('>H',cs[pos:pos+2])[0]
            if mm==0xFF93:
                pos+=2; break
            if pos+4>len(cs): raise Jp2Error('tile marker trunc')
            LL=struct.unpack('>H',cs[pos+2:pos+4])[0]
            p=cs[pos+4:pos+2+LL]
            if mm==0xFF52:
                if tparams is None: tparams=[x.copy() for x in params]
                cp0=CompParam(); s,pr,la,mc=parse_cod(p,cp0,True)
                # COD tuile: remplace params de tous comps? spec: defaut tuile
                for c in range(csiz):
                    keep_q=(tparams[c].qstyle,tparams[c].guard,tparams[c].qexp,tparams[c].qmant)
                    tparams[c]=cp0.copy()
                    tparams[c].qstyle,tparams[c].guard,tparams[c].qexp,tparams[c].qmant=keep_q
                tscod=s
                tile_prog_layers=(pr,la,mc)
                tile_params.setdefault(isot,{})['prog']=tile_prog_layers
            elif mm==0xFF53:
                if tparams is None: tparams=[x.copy() for x in params]
                if csiz<257: c=p[0]; rest=p[1:]
                else: c=struct.unpack('>H',p[:2])[0]; rest=p[2:]
                parse_cod(rest,tparams[c],False)
            elif mm==0xFF5C:
                if tparams is None: tparams=[x.copy() for x in params]
                for c in range(csiz): parse_qcd(p,tparams[c])
            elif mm==0xFF5D:
                if tparams is None: tparams=[x.copy() for x in params]
                if csiz<257: c=p[0]; rest=p[1:]
                else: c=struct.unpack('>H',p[:2])[0]; rest=p[2:]
                parse_qcd(rest,tparams[c])
            elif mm==0xFF5F:
                tpoc=parse_poc(p,csiz)
            elif mm==0xFF61:
                ppt+=p[1:]
            elif mm==0xFF5E:
                raise Jp2Error('rgn refuse')
            pos+=2+LL
        data_len=(part_start+psot-pos) if psot else (len(cs)-pos)
        if data_len<0 or pos+data_len>len(cs): raise Jp2Error('psot')
        tile_parts[isot].append((pos,data_len,ppt))
        if tparams is not None: tile_params.setdefault(isot,{})['params']=tparams
        if tpoc is not None: tile_poc[isot]=tpoc
        if tscod is not None: tile_scod[isot]=tscod
        pos=part_start+psot if psot else len(cs)
    # choix reduction
    min_nl=min(p.nl for p in params)
    dtotal=0
    if thumb:
        while dtotal<30:
            ow=ceildiv(xsiz,1<<dtotal)-ceildiv(xosiz,1<<dtotal)
            oh=ceildiv(ysiz,1<<dtotal)-ceildiv(yosiz,1<<dtotal)
            if max(ow,oh)<=thumb: break
            dtotal+=1
    d=min(dtotal,min_nl); extra=dtotal-d
    outw=ceildiv(xsiz,1<<dtotal)-ceildiv(xosiz,1<<dtotal)
    outh=ceildiv(ysiz,1<<dtotal)-ceildiv(yosiz,1<<dtotal)
    # plans composants reduits
    planes=[]
    for c in range(csiz):
        cw=ceildiv(xsiz,comps[c]['xr'])-ceildiv(xosiz,comps[c]['xr'])
        ch=ceildiv(ysiz,comps[c]['yr'])-ceildiv(yosiz,comps[c]['yr'])
        # dims reduites via coords: ceildiv(ceildiv(xsiz,xr),2^d)-...
        rw=ceildiv(ceildiv(xsiz,comps[c]['xr']),1<<d)-ceildiv(ceildiv(xosiz,comps[c]['xr']),1<<d)
        rh=ceildiv(ceildiv(ysiz,comps[c]['yr']),1<<d)-ceildiv(ceildiv(yosiz,comps[c]['yr']),1<<d)
        planes.append([0.0]*(rw*rh))
        comps[c]['rw']=rw; comps[c]['rh']=rh
        comps[c]['ox']=ceildiv(ceildiv(xosiz,comps[c]['xr']),1<<d)
        comps[c]['oy']=ceildiv(ceildiv(yosiz,comps[c]['yr']),1<<d)
    ppm_state={'bits':HdrBits(ppm) if ppm else None,'spans':spans}
    for t in range(ntiles):
        decode_tile(t,cs,tile_parts[t],params,tile_params.get(t,{}),tile_poc.get(t,poc_main),
                    tile_scod.get(t,scod),prog,layers,mct,comps,
                    (xsiz,ysiz,xosiz,yosiz,xtsiz,ytsiz,xtosiz,ytosiz,ntx),d,planes,ppm_state)
    # conversion BGRA
    # mapping canaux cdef
    order=list(range(csiz)); alpha=None
    if cdef:
        n=struct.unpack('>H',cdef[:2])[0]
        entries=[]
        for i in range(n):
            cn,typ,asoc=struct.unpack('>HHH',cdef[2+6*i:8+6*i])
            entries.append((cn,typ,asoc))
        cols=[cn for cn,typ,asoc in sorted([e for e in entries if e[1]==0],key=lambda e:e[2])]
        alph=[cn for cn,typ,asoc in entries if typ==1]
        if cols: order=cols
        if alph: alpha=alph[0]
    else:
        if csiz==2: order=[0]; alpha=1
        elif csiz==4: order=[0,1,2]; alpha=3
        else: order=list(range(csiz))
    # MCT deja applique dans tuile sur comps 0..2 (avant cdef; suppose ordre natif)
    out=bytearray(outw*outh*4)
    for oy in range(outh):
        for ox in range(outw):
            vals=[]
            for c in range(csiz):
                cx=min(comps[c]['rw']-1, (ox<<extra)//comps[c]['xr']) if comps[c]['rw'] else 0
                cy=min(comps[c]['rh']-1, (oy<<extra)//comps[c]['yr']) if comps[c]['rh'] else 0
                v=planes[c][cy*comps[c]['rw']+cx] if comps[c]['rw'] and comps[c]['rh'] else 0
                if not comps[c]['signed']:
                    v+=1<<(comps[c]['depth']-1)
                # echelle profondeur -> 8 bits
                dep=comps[c]['depth']
                if dep>8: v=v/(1<<(dep-8))
                elif dep<8: v=v*(255.0/((1<<dep)-1))
                vals.append(v)
            if len(order)>=3:
                r,g,b=vals[order[0]],vals[order[1]],vals[order[2]]
                # colr enum 18 sYCC : conversion ICT sur Y,Cb,Cr centres 128
                if colr and len(colr)>=7 and colr[0]==1 and struct.unpack('>I',colr[3:7])[0]==18:
                    yy,cb,cr=r,g-128.0,b-128.0
                    r=yy+1.402*cr
                    g=yy-0.34413*cb-0.71414*cr
                    b=yy+1.772*cb
            elif len(order)==1:
                r=g=b=vals[order[0]]
            elif len(order)==2:
                r,g,b=vals[order[0]],vals[order[1]],vals[order[1]]
            else:
                r=g=b=0
            a=vals[alpha] if alpha is not None else 255.0
            i=(oy*outw+ox)*4
            out[i]=clamp8(b); out[i+1]=clamp8(g); out[i+2]=clamp8(r); out[i+3]=clamp8(a)
    return outw,outh,bytes(out),(xsiz-xosiz,ysiz-yosiz)

def clamp8(v):
    v=int(math.floor(v+0.5))
    return 0 if v<0 else 255 if v>255 else v

def parse_poc(p,csiz):
    segs=[]; i=0
    cbytes=1 if csiz<257 else 2
    while i<len(p):
        rs=p[i]; i+=1
        if cbytes==1: cs_=p[i]; i+=1
        else: cs_=struct.unpack('>H',p[i:i+2])[0]; i+=2
        lye=struct.unpack('>H',p[i:i+2])[0]; i+=2
        re_=p[i]; i+=1
        if cbytes==1: ce=p[i]; i+=1
        else: ce=struct.unpack('>H',p[i:i+2])[0]; i+=2
        pp=p[i]; i+=1
        segs.append((rs,cs_,lye,re_,ce,pp))
    return segs

class Cblk:
    __slots__=('x0','y0','x1','y1','band','r','c','included','lblock','numpasses','data','segs','zbp','passes_total')
    def __init__(self,x0,y0,x1,y1,band,r,c):
        self.x0,self.y0,self.x1,self.y1=x0,y0,x1,y1
        self.band=band; self.r=r; self.c=c
        self.included=False; self.lblock=3; self.numpasses=0
        self.data=bytearray(); self.segs=[]  # (passes, length) cumules par segment
        self.zbp=None; self.passes_total=0

def band_coords(tcx0,tcy0,tcx1,tcy1,nl,r,b):
    if r==0:
        den=1<<nl
        return (ceildiv(tcx0,den),ceildiv(tcy0,den),ceildiv(tcx1,den),ceildiv(tcy1,den))
    sh=nl-r; den=1<<(sh+1)
    ox=(b&1)<<sh; oy=((b>>1)&1)<<sh
    return (ceildiv(tcx0-ox,den),ceildiv(tcy0-oy,den),ceildiv(tcx1-ox,den),ceildiv(tcy1-oy,den))

def res_coords(tcx0,tcy0,tcx1,tcy1,nl,r):
    den=1<<(nl-r)
    return (ceildiv(tcx0,den),ceildiv(tcy0,den),ceildiv(tcx1,den),ceildiv(tcy1,den))

def decode_tile(t,cs,parts,params,tileinfo,poc,scod,prog,layers,mct,comps,geom,d,planes,ppm_state):
    xsiz,ysiz,xosiz,yosiz,xtsiz,ytsiz,xtosiz,ytosiz,ntx=geom
    if 'params' in tileinfo: params=tileinfo['params']
    if 'prog' in tileinfo: prog,layers,mct=tileinfo['prog']
    csiz=len(comps)
    tx=t%ntx; ty=t//ntx
    tx0=max(xtosiz+tx*xtsiz,xosiz); tx1=min(xtosiz+(tx+1)*xtsiz,xsiz)
    ty0=max(ytosiz+ty*ytsiz,yosiz); ty1=min(ytosiz+(ty+1)*ytsiz,ysiz)
    # structure par comp/res/precinct/bande
    # precincts[c][r] = list of dict bande->(cblks, incl_tree, zbp_tree, grid)
    precincts={}; all_cblks=[]
    comp_geom=[]
    for c in range(csiz):
        xr,yr=comps[c]['xr'],comps[c]['yr']
        tcx0,tcy0=ceildiv(tx0,xr),ceildiv(ty0,yr)
        tcx1,tcy1=ceildiv(tx1,xr),ceildiv(ty1,yr)
        comp_geom.append((tcx0,tcy0,tcx1,tcy1))
        cp=params[c]
        for r in range(cp.nl+1):
            trx0,try0,trx1,try1=res_coords(tcx0,tcy0,tcx1,tcy1,cp.nl,r)
            ppx,ppy=cp.pp(r)
            if trx1>trx0 and try1>try0:
                npx=ceildiv(trx1,1<<ppx)-(trx0>>ppx)
                npy=ceildiv(try1,1<<ppy)-(try0>>ppy)
            else:
                npx=npy=0
            bands=[0] if r==0 else [1,2,3]
            plist=[]
            for py in range(npy):
                for px in range(npx):
                    pd={}
                    for b in bands:
                        bx0,by0,bx1,by1=band_coords(tcx0,tcy0,tcx1,tcy1,cp.nl,r,b)
                        cbw_exp=min(cp.cbw, ppx-(1 if r>0 else 0))
                        cbh_exp=min(cp.cbh, ppy-(1 if r>0 else 0))
                        cbw=1<<cbw_exp; cbh=1<<cbh_exp
                        # codeblocks de la bande dans ce precinct
                        cbs=[]
                        if bx1>bx0 and by1>by0:
                            ix0=bx0//cbw; ix1=ceildiv(bx1,cbw)
                            iy0=by0//cbh; iy1=ceildiv(by1,cbh)
                            for iy in range(iy0,iy1):
                                for ix in range(ix0,ix1):
                                    # precinct de ce codeblock
                                    if r==0:
                                        cpx=(ix*cbw)//(1<<ppx)-(trx0>>ppx)
                                        cpy=(iy*cbh)//(1<<ppy)-(try0>>ppy)
                                    else:
                                        cpx=(ix*cbw*2)//(1<<ppx)-(trx0>>ppx)
                                        cpy=(iy*cbh*2)//(1<<ppy)-(try0>>ppy)
                                    if cpx==px and cpy==py:
                                        cb=Cblk(max(bx0,ix*cbw),max(by0,iy*cbh),
                                                min(bx1,(ix+1)*cbw),min(by1,(iy+1)*cbh),b,r,c)
                                        cbs.append((ix,iy,cb)); all_cblks.append(cb)
                        if cbs:
                            ixs=[x for x,y,_ in cbs]; iys=[y for x,y,_ in cbs]
                            gx0,gx1=min(ixs),max(ixs); gy0,gy1=min(iys),max(iys)
                            gw,gh=gx1-gx0+1,gy1-gy0+1
                            grid={}
                            for ix,iy,cb in cbs: grid[(ix-gx0,iy-gy0)]=cb
                            ordered=[grid[(ix-gx0,iy-gy0)] for iy in range(gy0,gy1+1) for ix in range(gx0,gx1+1) if (ix-gx0,iy-gy0) in grid]
                            pd[b]=(ordered,TagTree(gw,gh),TagTree(gw,gh),gx0,gy0,grid)
                        else:
                            pd[b]=([],None,None,0,0,{})
                    # position ref du precinct (coin haut-gauche clamp)
                    rx=((trx0>>ppx)+px)*(1<<(ppx+cp.nl-r))*xr
                    ry=((try0>>ppy)+py)*(1<<(ppy+cp.nl-r))*yr
                    plist.append(dict(px=px,py=py,bands=pd,rx=max(rx,tx0),ry=max(ry,ty0)))
            precincts[(c,r)]=plist
    # liste des paquets + cle de tri selon progression/POC
    packets=[]
    segs=poc if poc else [(0,0,layers,32,csiz,prog)]
    for c in range(csiz):
        cp=params[c]
        for r in range(cp.nl+1):
            for pi,pd in enumerate(precincts[(c,r)]):
                for l in range(layers):
                    # segment POC couvrant
                    segidx=None
                    for si,(rs,cs_,lye,re_,ce,pp) in enumerate(segs):
                        if rs<=r<re_ and cs_<=c<ce and l<lye:
                            segidx=si; break
                    if segidx is None: continue
                    pp=segs[segidx][5]
                    rx,ry=pd['rx'],pd['ry']
                    if pp==0: key=(l,r,c,ry,rx)       # LRCP (precinct raster via ry,rx approx: pi)
                    elif pp==1: key=(r,l,c,ry,rx)     # RLCP
                    elif pp==2: key=(r,ry,rx,c,l)     # RPCL
                    elif pp==3: key=(ry,rx,c,r,l)     # PCRL
                    elif pp==4: key=(c,ry,rx,r,l)     # CPRL
                    else: raise Jp2Error('prog')
                    if pp in (0,1):
                        key=key+(pd['py'],pd['px'])
                    packets.append((segidx,key,l,r,c,pi))
    packets.sort(key=lambda x:(x[0],x[1]))
    # flux de donnees tuile : concatenation des parties, mais en-tetes PPT par partie
    # On traite partie par partie : les paquets se suivent dans l'ordre, les
    # frontieres de partie tombent entre paquets.
    pkt_idx=0
    sop_expected=0
    for (off,length,ppt) in parts:
        end=off+length; pos=off
        ppt_bits=HdrBits(ppt) if ppt else None
        while pos<end and pkt_idx<len(packets):
            segidx,key,l,r,c,pi=packets[pkt_idx]; pkt_idx+=1
            # SOP
            if scod&2:
                if pos+6>end or cs[pos:pos+2]!=b'\xff\x91': raise Jp2Error(f'SOP absent @{pos} pkt {pkt_idx-1} l{l}r{r}c{c}p{pi}')
                nsop=struct.unpack('>H',cs[pos+4:pos+6])[0]
                # print('SOP',nsop,'expected',sop_expected,l,r,c,pi)
                pos+=6; sop_expected+=1
            # en-tete paquet
            if ppm_state['bits'] is not None:
                bits=ppm_state['bits']; hdr_from_stream=False
            elif ppt_bits is not None:
                bits=ppt_bits; hdr_from_stream=False
            else:
                bits=HdrBits(cs[pos:end]); hdr_from_stream=True
            pd=precincts[(c,r)][pi]
            contributions=[]  # (cblk, passes, [seg lens])
            if bits.bit():
                bands=[0] if r==0 else [1,2,3]
                for b in bands:
                    ordered,incl,zbpt,gx0,gy0,grid=pd['bands'][b]
                    for cb in ordered:
                        # position dans grille precinct: retrouver via coord
                        # (on stocke via recherche: gx,gy depuis x0)
                        # calcul: index grille = ?
                        included=False
                        if cb.included:
                            included=bool(bits.bit())
                        else:
                            # coord grille
                            gx,gy=grid_pos(cb,pd,b)
                            if incl.decode(bits,gx,gy,l+1):
                                included=True; cb.included=True
                                zbpt.decode(bits,gx,gy,1000)
                                cb.zbp=zbpt.value(gx,gy)
                        if included:
                            np_=get_numpasses(bits)
                            while bits.bit():
                                cb.lblock+=1
                                if cb.lblock>40: raise Jp2Error('lblock')
                            seglens=segment_lengths(bits,cb,params[c].style,np_)
                            contributions.append((cb,np_,seglens))
            hdr_start=pos
            if hdr_from_stream:
                pos+=bits.pos
            else:
                bits.left=0  # en-tetes PPM/PPT alignes octet par paquet
            if scod&4:
                if pos+2>end or cs[pos:pos+2]!=b'\xff\x92': raise Jp2Error(f'EPH absent @{pos} pkt {pkt_idx-1} l{l}r{r}c{c}p{pi}')
                pos+=2
            # corps
            target_r=params[c].nl-d
            for cb,np_,seglens in contributions:
                total=sum(seglens)
                if pos+total>end: raise Jp2Error('packet body trunc')
                if r<=target_r:
                    # enregistrer segments (fusion avec precedent si meme segment logique)
                    add_contribution(cb,np_,seglens,cs[pos:pos+total],params[c].style)
                cb.numpasses+=np_
                pos+=total
            if hdr_from_stream and ppm_state.get('spans') is not None:
                ppm_state['spans'].append((hdr_start,bits.pos,pos))
        # fin partie: pos doit etre end (bourrage possible?)
        if pos!=end:
            # tolérer bourrage zero? sinon erreur de synchro
            if any(cs[pos:end]):
                raise Jp2Error(f'tile part desync pos {pos} end {end} pkt {pkt_idx}/{len(packets)}')
    if pkt_idx<len(packets):
        raise Jp2Error(f'paquets manquants {pkt_idx}/{len(packets)}')
    # tier1 + DWT par composant
    tile_planes=[]
    for c in range(csiz):
        cp=params[c]; tcx0,tcy0,tcx1,tcy1=comp_geom[c]
        R=cp.nl-d
        # coefficients par bande
        band_data={}
        for r in range(R+1):
            bands=[0] if r==0 else [1,2,3]
            for b in bands:
                bx0,by0,bx1,by1=band_coords(tcx0,tcy0,tcx1,tcy1,cp.nl,r,b)
                w=max(0,bx1-bx0); h=max(0,by1-by0)
                band_data[(r,b)]=([0.0]*(w*h),bx0,by0,w,h)
        for cb in all_cblks:
            if cb.c!=c or cb.r>R or cb.numpasses==0: continue
            coeffs=tier1(cb,cp,comps[c]['depth'])
            arr,bx0,by0,w,h=band_data[(cb.r,cb.band)]
            for yy in range(cb.y0,cb.y1):
                for xx in range(cb.x0,cb.x1):
                    arr[(yy-by0)*w+(xx-bx0)]=coeffs[(yy-cb.y0)*(cb.x1-cb.x0)+(xx-cb.x0)]
        # IDWT
        arr,bx0,by0,w,h=band_data[(0,0)]
        cur=arr; curx0,cury0,curw,curh=bx0,by0,w,h
        for r in range(1,R+1):
            trx0,try0,trx1,try1=res_coords(tcx0,tcy0,tcx1,tcy1,cp.nl,r)
            nw,nh=max(0,trx1-trx0),max(0,try1-try0)
            nxt=[0.0]*(nw*nh)
            # placer LL/HL/LH/HH aux positions parite
            place(nxt,trx0,try0,nw,nh,cur,curx0,cury0,curw,curh,0,0)
            for b,(px_,py_) in [(1,(1,0)),(2,(0,1)),(3,(1,1))]:
                arr,bx0,by0,w,h=band_data[(r,b)]
                place(nxt,trx0,try0,nw,nh,arr,bx0,by0,w,h,px_,py_)
            # inverse: lignes puis colonnes? (a valider) ; cas = origine
            idwt2d(nxt,nw,nh,trx0,try0,cp.trans)
            cur,curx0,cury0,curw,curh=nxt,trx0,try0,nw,nh
        tile_planes.append((cur,curx0,cury0,curw,curh))
    # MCT
    if mct and csiz>=3:
        (a,ax,ay,aw,ah),(b_,bx,by,bw,bh),(cc,cx,cy,cw,ch)=tile_planes[0],tile_planes[1],tile_planes[2]
        # suppose memes dims (xr=yr=1 pour MCT)
        for i in range(min(len(a),len(b_),len(cc))):
            Y,U,V=a[i],b_[i],cc[i]
            if params[0].trans==1:  # RCT
                G=Y-math.floor((U+V)/4)
                a[i]=V+G; b_[i]=G; cc[i]=U+G
            else:  # ICT
                a[i]=Y+1.402*V
                b_[i]=Y-0.34413*U-0.71414*V
                cc[i]=Y+1.772*U
    # copie dans plans
    for c in range(csiz):
        cur,curx0,cury0,curw,curh=tile_planes[c]
        rw,rh=comps[c]['rw'],comps[c]['rh']
        ox,oy=comps[c]['ox'],comps[c]['oy']
        for yy in range(curh):
            dy=cury0+yy-oy
            if 0<=dy<rh:
                for xx in range(curw):
                    dx=curx0+xx-ox
                    if 0<=dx<rw:
                        planes[c][dy*rw+dx]=cur[yy*curw+xx]

def grid_pos(cb,pd,b):
    ordered,incl,zbpt,gx0,gy0,grid=pd['bands'][b]
    for (gx,gy),o in grid.items():
        if o is cb: return gx,gy
    raise Jp2Error('grid pos')

def get_numpasses(bits):
    if not bits.bit(): return 1
    if not bits.bit(): return 2
    n=(bits.bit()<<1)|bits.bit()
    if n!=3: return 3+n
    n=0
    for _ in range(5): n=(n<<1)|bits.bit()
    if n!=31: return 6+n
    n=0
    for _ in range(7): n=(n<<1)|bits.bit()
    return 37+n

def seg_split(style,already,np_):
    # retourne liste de nombres de passes par segment pour cette contribution
    if style&4:  # TERMALL
        return [1]*np_
    if style&1:  # LAZY/bypass
        segs=[]; done=0
        while done<np_:
            p=already+done
            if p<10:
                take=min(10-p,np_-done)
            elif p%3==0:  # CUP seul
                take=1
            elif p%3==1:  # SPP+MRP
                take=min(2,np_-done)
            else:  # MRP seul (contribution commence au milieu)
                take=1
            segs.append(take); done+=take
        return segs
    return [np_]

def segment_lengths(bits,cb,style,np_):
    splits=seg_split(style,cb.numpasses,np_)
    lens=[]
    for sp in splits:
        nbits=cb.lblock+(sp.bit_length()-1)
        v=0
        for _ in range(nbits): v=(v<<1)|bits.bit()
        lens.append(v)
    return lens

def add_contribution(cb,np_,seglens,data,style):
    splits=seg_split(style,cb.numpasses,np_)
    off=0
    for sp,ln in zip(splits,seglens):
        # fusionner avec dernier segment si meme segment logique continue:
        # nouveau segment si: premier, TERMALL, LAZY frontiere, ou style defaut=jamais
        new_seg=True
        if cb.segs:
            if style&4: new_seg=True
            elif style&1:
                # frontiere si passe de depart est debut de segment lazy
                p=cb.passes_total
                new_seg=(p==10) or (p>10 and p%3!=2)
                # p%3==1 debut SPP, p%3==0 CUP; p%3==2 continuation SPP+MRP
                if p<10: new_seg=False
            else:
                new_seg=False
        if new_seg or not cb.segs:
            cb.segs.append([sp,ln])
        else:
            cb.segs[-1][0]+=sp; cb.segs[-1][1]+=ln
        cb.passes_total+=sp
        off+=ln
    cb.data+=data

# ---------- tier1 ----------
def sig_ctx(band,h,v,dd):
    if band==3:
        if dd>=3: return 8
        if dd==2: return 7 if h+v>=1 else 6
        if dd==1:
            return 5 if h+v>=2 else (4 if h+v==1 else 3)
        return 2 if h+v>=2 else (1 if h+v==1 else 0)
    if band==1: h,v=v,h
    if h==2: return 8
    if h==1:
        if v>=1: return 7
        return 6 if dd>=1 else 5
    if v==2: return 4
    if v==1: return 3
    if dd>=2: return 2
    return 1 if dd==1 else 0

def tier1(cb,cp,depth):
    w=cb.x1-cb.x0; h=cb.y1-cb.y0
    band=cb.band
    e,m,delta=quant_for(cp,cp.band_index(cb.r,band),cb.r,band,depth)
    Mb=cp.guard+e-1
    zbp=cb.zbp or 0
    numbps=Mb-zbp
    out=[0.0]*(w*h)
    if numbps<=0 or cb.numpasses==0:
        return out
    maxpasses=3*numbps-2
    total_passes=min(cb.numpasses,maxpasses)
    mag=[0]*(w*h); sign=[0]*(w*h); sig=[0]*(w*h); visited=[0]*(w*h); refined=[0]*(w*h); recon=[0]*(w*h)
    style=cp.style
    vsc=bool(style&8)
    def neighbors(x,y):
        # retourne h,v,d counts + sign contributions
        hc=vc=dc=0; hs=vs=0
        for dy in (-1,0,1):
            for dx in (-1,0,1):
                if dx==0 and dy==0: continue
                xx,yy=x+dx,y+dy
                if not (0<=xx<w and 0<=yy<h): continue
                if vsc and (y%4)==3 and dy==1: continue
                i=yy*w+xx
                if not sig[i]: continue
                contrib=-1 if sign[i] else 1
                if dy==0: hc+=1; hs+=contrib
                elif dx==0: vc+=1; vs+=contrib
                else: dc+=1
        return hc,vc,dc,hs,vs
    def decode_sign(x,y,dec,raw):
        hc,vc,dc,hs,vs=neighbors(x,y)
        H=max(-1,min(1,hs)); V=max(-1,min(1,vs))
        sm=globals().get('SIGNMODE',0)
        if sm==1: H,V=V,H
        elif sm==2: H,V=-H,-V
        elif sm==3: H=-H
        elif sm==4: V=-V
        table={(1,1):(13,0),(1,0):(12,0),(1,-1):(11,0),(0,1):(10,0),(0,0):(9,0),
               (0,-1):(10,1),(-1,1):(11,1),(-1,0):(12,1),(-1,-1):(13,1)}
        ctx,xor=table[(H,V)]
        smap=globals().get('SIGNMAP')
        if smap:
            classes={(0,0):0,(0,1):1,(0,-1):1,(1,0):2,(-1,0):2,(1,1):3,(-1,-1):3,(1,-1):4,(-1,1):4}
            ctx=smap[classes[(H,V)]]
        bit=dec.bit() if raw else dec.decode(ctx)
        return bit^xor
    # segments: (passes, octets)
    data=bytes(cb.data)
    seg_off=0; pass_idx=0
    for seg_passes,seg_len in cb.segs:
        if pass_idx>=total_passes: break
        seg_data=data[seg_off:seg_off+seg_len]; seg_off+=seg_len
        # bypass segment?
        is_raw=False
        if (style&1) and pass_idx>=10 and (pass_idx%3)!=0:
            is_raw=True
        if is_raw:
            dec=RawBits(seg_data)
        else:
            dec=MQ(seg_data)
            if style&2 and pass_idx>0:
                pass  # reset gere par passe ci-dessous
        for sp in range(seg_passes):
            if pass_idx>=total_passes: break
            if ((style&2) or globals().get('RESETMODE',0)==1 or (globals().get('RESETMODE',0)==2 and pass_idx%3==1)) and pass_idx>0 and not is_raw:
                dec.ctx=[[0,0] for _ in range(19)]
                dec.ctx[0][0]=4; dec.ctx[17][0]=3; dec.ctx[18][0]=46
            bp=numbps-1-(pass_idx//3) if pass_idx>0 else numbps-1
            # pass_idx 0: CUP bp=numbps-1; 1,2: SPP,MRP bp=numbps-2; 3: CUP...
            if pass_idx==0:
                ptype=2; bp=numbps-1
            else:
                ptype=globals().get('PASSORDER',(0,1,2))[(pass_idx-1)%3]  # 0 SPP 1 MRP 2 CUP
                bp=numbps-2-(pass_idx-1)//3
            raw=is_raw
            # balayage par bandes de 4 lignes, colonnes
            coords=[]
            if globals().get('SCAN',0)==1:
                coords=[(x,y) for y in range(h) for x in range(w)]
            elif globals().get('SCAN',0)==2:
                coords=[(x,y) for x in range(w) for y in range(h)]
            else:
                coords=[(x,y) for y0 in range(0,h,4) for x in range(w) for y in range(y0,min(y0+4,h))]
            for (x,y) in coords:
                if True:
                    if True:
                        i=y*w+x
                        if ptype==0:  # SPP
                            if sig[i]: continue
                            hc,vc,dc,hs,vs=neighbors(x,y)
                            if hc+vc+dc==0:
                                visited[i]=0; continue
                            visited[i]=1
                            ctx=sig_ctx(band,hc,vc,dc)
                            bit=dec.bit() if raw else dec.decode(ctx)
                            if bit:
                                sig[i]=1; mag[i]|=(1<<bp); recon[i]=bp
                                sign[i]=decode_sign(x,y,dec,raw)
                        elif ptype==1:  # MRP
                            if not sig[i]: continue
                            if mag[i] & (1<<(bp+1)): 
                                # deja significatif avant ce plan? en fait si bit au-dessus present
                                pass
                            # ne raffiner que si significatif avant ce bitplane:
                            if not (mag[i]>> (bp+1)):
                                continue
                            if raw:
                                bit=dec.bit()
                            else:
                                if not refined[i]:
                                    hc,vc,dc,hs,vs=neighbors(x,y)
                                    rc=globals().get('REFCTX',(14,15,16))
                                    ctx=rc[1] if hc+vc+dc>0 else rc[0]
                                else:
                                    ctx=globals().get('REFCTX',(14,15,16))[2]
                                bit=dec.decode(ctx)
                            refined[i]=1; recon[i]=bp
                            if bit: mag[i]|=(1<<bp)
                        else:  # CUP
                            if sig[i] or visited[i]:
                                visited[i]=0; continue
                            # run-length si colonne de 4 alignee et aucun voisin significatif
                            if (y%4)==0 and y+3<h:
                                # verifier les 4
                                run_ok=True
                                for yy in range(y,y+4):
                                    ii=yy*w+x
                                    if sig[ii] or visited[ii]: run_ok=False; break
                                    hc,vc,dc,hs,vs=neighbors(x,yy)
                                    if hc+vc+dc>0: run_ok=False; break
                                if run_ok:
                                    if raw:
                                        bit=dec.bit()
                                    else:
                                        bit=dec.decode(17)
                                    if not bit:
                                        for yy in range(y,y+4): visited[yy*w+x]=0
                                        # sauter les 3 suivants: marquer visited=2
                                        for yy in range(y+1,y+4): visited[yy*w+x]=2
                                        continue
                                    else:
                                        # 2 bits position
                                        if raw:
                                            pos2=(dec.bit()<<1)|dec.bit()
                                        else:
                                            pos2=(dec.decode(18)<<1)|dec.decode(18)
                                        for yy in range(y,y+pos2):
                                            visited[yy*w+x]=2
                                        yy=y+pos2
                                        ii=yy*w+x
                                        sig[ii]=1; mag[ii]|=(1<<bp); recon[ii]=bp
                                        sign[ii]=decode_sign(x,yy,dec,raw)
                                        visited[ii]=0
                                        for yy2 in range(yy+1,y+4): visited[yy2*w+x]=0
                                        continue
                            if visited[i]==2:
                                visited[i]=0; continue
                            hc,vc,dc,hs,vs=neighbors(x,y)
                            ctx=sig_ctx(band,hc,vc,dc)
                            bit=dec.bit() if raw else dec.decode(ctx)
                            if bit:
                                sig[i]=1; mag[i]|=(1<<bp); recon[i]=bp
                                sign[i]=decode_sign(x,y,dec,raw)
            if ptype==2 and (style&0x20) and not raw:
                # segmentation symbol
                v=0
                for _ in range(4): v=(v<<1)|dec.decode(18)
                # attendu 0xA
            pass_idx+=1
    # reconstruction
    # lowest bitplane decode
    if total_passes==0:
        lowest=numbps
    elif total_passes==1:
        lowest=numbps-1
    else:
        lowest=numbps-2-(total_passes-2)//3
    # positions absolues: bit bp correspond a 2^(bp) * 2^(?) ; mag bits aux positions bp
    # valeur = sign*(mag + offset)*delta, offset midpoint si 9/7 ou tronque
    if cp.trans==0:
        offset=0.5*(1<<max(lowest,0)) if lowest>=0 else 0.5
        # lowest peut etre 0 -> 0.5 ; si passes complets lowest=0
    else:
        offset=0.5*(1<<lowest) if lowest>0 else 0.0
    for i in range(w*h):
        if mag[i]:
            r=recon[i]
            off=0.5*(1<<r) if r>0 else (0.5 if cp.trans==0 else 0.0)
            v=(mag[i]+off)*delta
            out[i]=-v if sign[i] else v
    return out

def place(dst,dx0,dy0,dw,dh,src,sx0,sy0,sw,sh,parx,pary):
    # src sample (sx0+i) va a position absolue 2*(sx0+i)+parx dans dst coords
    for yy in range(sh):
        dy=2*(sy0+yy)+pary-dy0
        if not (0<=dy<dh): continue
        for xx in range(sw):
            dx=2*(sx0+xx)+parx-dx0
            if 0<=dx<dw:
                dst[dy*dw+dx]=src[yy*sw+xx]

def reflect(i,n):
    if n==1: return 0
    while i<0 or i>=n:
        if i<0: i=-i
        if i>=n: i=2*n-2-i
    return i

def idwt1d(a,cas,trans):
    n=len(a)
    if n==1: return [int(a[0]/2)] if cas==1 else a
    if n<1: return a
    # low indices: i%2==cas ; high: autre
    s={i:a[i] for i in range(n) if i%2==cas}
    d={i:a[i] for i in range(n) if i%2!=cas}
    def S(i):  # i = position absolue paire relative cas: index dans s par position
        return s[reflect(i,n)] if reflect(i,n)%2==cas else d[reflect(i,n)]
    def get(pos):
        rp=reflect(pos,n)
        return s[rp] if rp%2==cas else d[rp]
    if trans==1:  # 5/3
        # x_low = s - floor((d_left+d_right+2)/4)
        x=[0.0]*n
        for i in range(n):
            if i%2==cas:
                x[i]=s[i]-math.floor((get(i-1)+get(i+1)+2)/4)
        for i in range(n):
            if i%2!=cas:
                # voisins low (deja reconstruits, avec reflexion)
                def X(pos):
                    return x[reflect(pos,n)]
                x[i]=d[i]+math.floor((X(i-1)+X(i+1))/2)
        return x
    else:
        alpha=-1.586134342059924; beta=-0.052980118572961
        gamma=0.882911075530934; delta=0.443506852043971
        K=1.230174104914001
        s={i:v*K for i,v in s.items()}
        d={i:v/K for i,v in d.items()}
        def get2(pos):
            rp=reflect(pos,n)
            return s[rp] if rp%2==cas else d[rp]
        for i in list(s): s[i]-=delta*(get2(i-1)+get2(i+1))
        for i in list(d): d[i]-=gamma*(get2(i-1)+get2(i+1))
        for i in list(s): s[i]-=beta*(get2(i-1)+get2(i+1))
        for i in list(d): d[i]-=alpha*(get2(i-1)+get2(i+1))
        return [s[i] if i%2==cas else d[i] for i in range(n)]

def idwt2d(a,w,h,x0,y0,trans):
    # lignes (horizontal) puis colonnes
    for yy in range(h):
        row=a[yy*w:(yy+1)*w]
        a[yy*w:(yy+1)*w]=idwt1d(row,x0&1,trans)
    for xx in range(w):
        col=[a[yy*w+xx] for yy in range(h)]
        col=idwt1d(col,y0&1,trans)
        for yy in range(h): a[yy*w+xx]=col[yy]

if __name__=='__main__':
    import sys
    from PIL import Image
    for path in sys.argv[1:]:
        data=open(path,'rb').read()
        thumb=0
        w,h,bgra,src=decode(data,thumb)
        im=Image.open(path).convert('RGBA')
        print(path,'src',src,'out',w,h,'PIL',im.size)
        if im.size==(w,h):
            px=im.tobytes()
            mae=0; mx=0
            for i in range(w*h):
                for ch in range(3):
                    diff=abs(bgra[i*4+(2-ch)]-px[i*4+ch])
                    mae+=diff; mx=max(mx,diff)
            print('  MAE',mae/(w*h*3),'max',mx)
