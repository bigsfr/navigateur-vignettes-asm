"""Encodeur JPEG progressif maison (test v30) : scripts de scans
arbitraires, echantillonnages, restart, tables Huffman standard
Annexe K (tables optimisees : couvertes par Pillow/libjpeg)."""
import math, struct
ZIG=[0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,12,19,26,33,40,48,41,34,27,20,13,6,7,14,21,28,35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63]
QLUM=[16,11,10,16,24,40,51,61,12,12,14,19,26,58,60,55,14,13,16,24,40,57,69,56,14,17,22,29,51,87,80,62,18,22,37,56,68,109,103,77,24,35,55,64,81,104,113,92,49,64,78,87,103,121,120,101,72,92,95,98,112,100,103,99]
QCHR=[17,18,24,47,99,99,99,99,18,21,26,66,99,99,99,99,24,26,56,99,99,99,99,99,47,66,99,99,99,99,99,99]+[99]*32
# tables Huffman standard Annexe K : (counts[16], symbols)
DC_LUM=([0,1,5,1,1,1,1,1,1,0,0,0,0,0,0,0],list(range(12)))
DC_CHR=([0,3,1,1,1,1,1,1,1,1,1,0,0,0,0,0],list(range(12)))
AC_LUM=([0,2,1,3,3,2,4,3,5,5,4,4,0,0,1,0x7d],
 [0x01,0x02,0x03,0x00,0x04,0x11,0x05,0x12,0x21,0x31,0x41,0x06,0x13,0x51,0x61,0x07,0x22,0x71,0x14,0x32,0x81,0x91,0xa1,0x08,0x23,0x42,0xb1,0xc1,0x15,0x52,0xd1,0xf0,0x24,0x33,0x62,0x72,0x82,0x09,0x0a,0x16,0x17,0x18,0x19,0x1a,0x25,0x26,0x27,0x28,0x29,0x2a,0x34,0x35,0x36,0x37,0x38,0x39,0x3a,0x43,0x44,0x45,0x46,0x47,0x48,0x49,0x4a,0x53,0x54,0x55,0x56,0x57,0x58,0x59,0x5a,0x63,0x64,0x65,0x66,0x67,0x68,0x69,0x6a,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7a,0x83,0x84,0x85,0x86,0x87,0x88,0x89,0x8a,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9a,0xa2,0xa3,0xa4,0xa5,0xa6,0xa7,0xa8,0xa9,0xaa,0xb2,0xb3,0xb4,0xb5,0xb6,0xb7,0xb8,0xb9,0xba,0xc2,0xc3,0xc4,0xc5,0xc6,0xc7,0xc8,0xc9,0xca,0xd2,0xd3,0xd4,0xd5,0xd6,0xd7,0xd8,0xd9,0xda,0xe1,0xe2,0xe3,0xe4,0xe5,0xe6,0xe7,0xe8,0xe9,0xea,0xf1,0xf2,0xf3,0xf4,0xf5,0xf6,0xf7,0xf8,0xf9,0xfa])
AC_CHR=([0,2,1,2,4,4,3,4,7,5,4,4,0,1,2,0x77],
 [0x00,0x01,0x02,0x03,0x11,0x04,0x05,0x21,0x31,0x06,0x12,0x41,0x51,0x07,0x61,0x71,0x13,0x22,0x32,0x81,0x08,0x14,0x42,0x91,0xa1,0xb1,0xc1,0x09,0x23,0x33,0x52,0xf0,0x15,0x62,0x72,0xd1,0x0a,0x16,0x24,0x34,0xe1,0x25,0xf1,0x17,0x18,0x19,0x1a,0x26,0x27,0x28,0x29,0x2a,0x35,0x36,0x37,0x38,0x39,0x3a,0x43,0x44,0x45,0x46,0x47,0x48,0x49,0x4a,0x53,0x54,0x55,0x56,0x57,0x58,0x59,0x5a,0x63,0x64,0x65,0x66,0x67,0x68,0x69,0x6a,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7a,0x82,0x83,0x84,0x85,0x86,0x87,0x88,0x89,0x8a,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9a,0xa2,0xa3,0xa4,0xa5,0xa6,0xa7,0xa8,0xa9,0xaa,0xb2,0xb3,0xb4,0xb5,0xb6,0xb7,0xb8,0xb9,0xba,0xc2,0xc3,0xc4,0xc5,0xc6,0xc7,0xc8,0xc9,0xca,0xd2,0xd3,0xd4,0xd5,0xd6,0xd7,0xd8,0xd9,0xda,0xe2,0xe3,0xe4,0xe5,0xe6,0xe7,0xe8,0xe9,0xea,0xf2,0xf3,0xf4,0xf5,0xf6,0xf7,0xf8,0xf9,0xfa])
def codes(table):
    counts,syms=table;out={};code=0;i=0
    for ln in range(1,17):
        for _ in range(counts[ln-1]):
            out[syms[i]]=(code,ln);i+=1;code+=1
        code<<=1
    return out
def opt_table(freq):
    # Huffman limite 16 (methode libjpeg simplifiee : longueurs puis clamp+reparation Kraft)
    import heapq
    items=[(f,s) for s,f in freq.items() if f>0]
    if not items: items=[(1,0)]
    if len(items)==1:
        counts=[0]*16;counts[0]=1;return counts,[items[0][1]]
    heap=[(f,i,[s]) for i,(f,s) in enumerate(items)];heapq.heapify(heap);depth={s:0 for f,s in items};n=len(heap)
    while len(heap)>1:
        f1,_,g1=heapq.heappop(heap);f2,_,g2=heapq.heappop(heap)
        for s in g1+g2:depth[s]+=1
        heapq.heappush(heap,(f1+f2,n,g1+g2));n+=1
    # limiter a 16 : aplatir (rare en pratique sur nos corpus)
    for s in depth:
        if depth[s]>16:depth[s]=16
    # reparer Kraft si sur-souscrit
    def kraft():return sum(2.0**-d for d in depth.values())
    while kraft()>1.0:
        s=max(depth,key=lambda s:(depth[s],freq[s]))
        if depth[s]>=16:break
        depth[s]+=1
    syms=sorted(depth,key=lambda s:(depth[s],s))
    counts=[0]*16
    for s in syms:counts[depth[s]-1]+=1
    return counts,syms
class BitWriter:
    def __init__(self):self.out=bytearray();self.acc=0;self.n=0
    def put(self,val,ln):
        if ln==0:return
        self.acc=(self.acc<<ln)|(val&((1<<ln)-1));self.n+=ln
        while self.n>=8:
            b=(self.acc>>(self.n-8))&255;self.out.append(b)
            if b==255:self.out.append(0)
            self.n-=8
        self.acc&= (1<<self.n)-1 if self.n else 0
    def align(self):
        if self.n:self.put((1<<(8-self.n))-1,8-self.n)
    def marker(self,m):
        self.align();self.out+=b'\xff'+bytes([m])
def cat(v):
    v=abs(v);n=0
    while v:v>>=1;n+=1
    return n
def enc_val(v,n):
    return v if v>=0 else v+(1<<n)-1
class Comp:
    pass
def make_comps(im,sampling,quality=85):
    # sampling: liste (h,v) par composant Y,Cb,Cr ; ids 1,2,3 ; tq 0,1,1
    # DCT separable numpy (meme quantification/zigzag que la version lente).
    import numpy as np
    w,h=im.size
    rgb=np.asarray(im.convert('RGB'),dtype=np.float64)
    planes=[0.299*rgb[:,:,0]+0.587*rgb[:,:,1]+0.114*rgb[:,:,2],
            -0.168736*rgb[:,:,0]-0.331264*rgb[:,:,1]+0.5*rgb[:,:,2]+128,
            0.5*rgb[:,:,0]-0.418688*rgb[:,:,1]-0.081312*rgb[:,:,2]+128]
    hmax=max(s[0] for s in sampling);vmax=max(s[1] for s in sampling)
    scale=5000//quality if quality<50 else 200-2*quality
    C=np.zeros((8,8))
    for u in range(8):
        for x in range(8):
            C[u,x]=math.cos((2*x+1)*u*math.pi/16)*(1/math.sqrt(2) if u==0 else 1)
    comps=[]
    for ci,(hh,vv) in enumerate(sampling):
        c=Comp();c.id=ci+1;c.h=hh;c.v=vv;c.tq=0 if ci==0 else 1
        c.cw=(w*hh+hmax-1)//hmax;c.ch=(h*vv+vmax-1)//vmax
        c.bx=(c.cw+7)//8;c.by=(c.ch+7)//8
        mcux=(w+hmax*8-1)//(hmax*8);mcuy=(h+vmax*8-1)//(vmax*8)
        c.pbx=mcux*hh;c.pby=mcuy*vv
        qbase=QLUM if ci==0 else QCHR
        c.quant=[max(1,min(255,(q*scale+50)//100)) for q in qbase]
        xs=np.minimum(w-1,(np.arange(c.pbx*8)*hmax//hh)).astype(int)
        ys=np.minimum(h-1,(np.arange(c.pby*8)*vmax//vv)).astype(int)
        plane=planes[ci][np.ix_(ys,xs)]-128.0
        blocks=plane.reshape(c.pby,8,c.pbx,8).transpose(0,2,1,3).reshape(-1,8,8)
        coef=0.25*np.matmul(np.matmul(C,blocks),C.T)
        q=np.array(c.quant,dtype=np.float64).reshape(8,8)
        coef=np.rint(coef/q).astype(int)
        c.coeffs=[[int(coef[b].flat[ZIG[k]]) for k in range(64)] for b in range(len(blocks))]
        comps.append(c)
    return comps,hmax,vmax
def seg(m,payload):return b'\xff'+bytes([m])+struct.pack('>H',len(payload)+2)+payload
def encode(im,sampling,script,quality=85,restart=0,optimize=False,extra_before=b'',extra_between=None,trailer=b'\xff\xd9'):
    """script: liste de scans (comps[list idx],Ss,Se,Ah,Al). Retourne bytes."""
    w,h=im.size;comps,hmax,vmax=make_comps(im,sampling,quality)
    out=bytearray(b'\xff\xd8');out+=extra_before
    out+=seg(0xe0,b'JFIF\x00\x01\x01\x00\x00\x01\x00\x01\x00\x00')
    for tq in (0,1):
        q=comps[0].quant if tq==0 else comps[1].quant
        out+=seg(0xdb,bytes([tq])+bytes(q[ZIG[k]] for k in range(64)))
    sof=bytes([8])+struct.pack('>HH',h,w)+bytes([len(comps)])
    for c in comps:sof+=bytes([c.id,(c.h<<4)|c.v,c.tq])
    out+=seg(0xc2,sof)
    if restart:out+=seg(0xdd,struct.pack('>H',restart))
    # etat coefficients transmis (pour raffinement) : valeur deja codee par bloc
    sent=[[0]*64 for c in comps for _ in c.coeffs]
    # index sent par composant
    sent=[[[0]*64 for _ in c.coeffs] for c in comps]
    for si,(cidx,Ss,Se,Ah,Al) in enumerate(script):
        if extra_between and si in extra_between:out+=extra_between[si]
        # generer evenements du scan : liste par unite de (symbole,extra_val,extra_len,table_key)
        # on encode en deux passes si optimize (frequences), sinon tables standard
        events=[]  # (kind, ...) reconstruit par encode_scan avec tables donnees
        def gen():
            ev=[];pred={i:0 for i in cidx};eobrun=[0]
            units=scan_units(comps,cidx,w,h,hmax,vmax)
            for ui,unit in enumerate(units):
                if restart and ui>0 and ui%restart==0:
                    ev.append(('rst',(ui//restart-1)%8));pred={i:0 for i in cidx};eobrun[0]=0
                for (ci,bx,by) in unit:
                    c=comps[ci];coef=c.coeffs[by*c.pbx+bx];st=sent[ci][by*c.pbx+bx]
                    if Ss==0:
                        if Ah==0:
                            v=coef[0]>>Al;diff=v-pred[ci];pred[ci]=v
                            n=cat(diff);ev.append(('sym',('dc',ci),n,enc_val(diff,n),n));st[0]=v<<Al
                        else:
                            bit=(coef[0]>>Al)&1;ev.append(('bits',bit,1));st[0]|=(bit<<Al) if coef[0]>=0 else 0
                            # note: reconstruction exacte cote decodeur via or; sent approximatif
                    else:
                        if Ah==0:
                            if eobrun[0]>0:eobrun[0]-=1;continue
                            k=Ss
                            while k<=Se:
                                # compter zeros / EOB
                                if all((coef[kk]>>Al)==0 for kk in range(k,Se+1)):
                                    # EOBRUN : longueur = blocs restants dans le run (calcul simplifie : 1 bloc, symbole r=0)
                                    # mais regrouper les blocs suivants tout-zero serait mieux ; r=0 suffit (valide)
                                    ev.append(('sym',('ac',ci),0x00,0,0));eobrun[0]=0;break
                                run=0
                                while k+run<=Se and (coef[k+run]>>Al)==0:run+=1
                                while run>=16:
                                    ev.append(('sym',('ac',ci),0xf0,0,0));run-=16;k+=16
                                v=coef[k+run]>>Al;n=cat(v)
                                ev.append(('sym',('ac',ci),(run<<4)|n,enc_val(v,n),n))
                                st[k+run]=v<<Al;k+=run+1
                        else:
                            # raffinement AC
                            if eobrun[0]>0:
                                for kk in range(Ss,Se+1):
                                    if st[kk]!=0:ev.append(('bits',(abs(coef[kk])>>Al)&1,1))
                                eobrun[0]-=1;continue
                            k=Ss
                            while k<=Se:
                                # nouveaux coefficients restants ?
                                newpos=[kk for kk in range(k,Se+1) if st[kk]==0 and (abs(coef[kk])>>Al)!=0 and (abs(coef[kk])>>(Al+1))==0]
                                if not newpos:
                                    ev.append(('sym',('ac',ci),0x00,0,0))
                                    for kk in range(k,Se+1):
                                        if st[kk]!=0:ev.append(('bits',(abs(coef[kk])>>Al)&1,1))
                                    break
                                run=0;kk=k
                                # avancer jusqu'au prochain nouveau en comptant zeros (st==0 et pas nouveau)
                                while kk<=Se and not (st[kk]==0 and (abs(coef[kk])>>Al)!=0 and (abs(coef[kk])>>(Al+1))==0):
                                    if st[kk]==0:run+=1
                                    kk+=1
                                while run>=16:
                                    ev.append(('sym',('ac',ci),0xf0,0,0))
                                    # raffiner non-nuls pendant 16 zeros
                                    cnt=0
                                    while cnt<16 and k<=Se:
                                        if st[k]!=0:ev.append(('bits',(abs(coef[k])>>Al)&1,1))
                                        else:cnt+=1
                                        k+=1
                                    run-=16
                                # symbole (run<<4)|1 + bit signe, en raffinant les non-nuls avant la position
                                ev.append(('sym',('ac',ci),(run<<4)|1,1 if coef[kk]>0 else 0,1))
                                cnt=0
                                while k<kk:
                                    if st[k]!=0:ev.append(('bits',(abs(coef[k])>>Al)&1,1))
                                    k+=1
                                st[kk]=(1<<Al) if coef[kk]>0 else -(1<<Al)
                                k=kk+1
            return ev
        ev=gen()
        # tables
        if optimize:
            tables={}
            for key in set(e[1] for e in ev if e[0]=='sym'):
                freq={}
                for e in ev:
                    if e[0]=='sym' and e[1]==key:freq[e[2]]=freq.get(e[2],0)+1
                tables[key]=opt_table(freq)
        else:
            tables={('dc',0):DC_LUM,('dc',1):DC_CHR,('dc',2):DC_CHR,
                    ('ac',0):AC_LUM,('ac',1):AC_CHR,('ac',2):AC_CHR}
        # DHT : une table par (classe,id) utilisee ; id = 0 luma,1 chroma
        used={}
        for (kind,ci),tab in tables.items():
            if any(e[0]=='sym' and e[1]==(kind,ci) for e in ev):
                used[(kind,0 if ci==0 else 1)]=tab
        for (kind,tid),tab in sorted(used.items()):
            counts,syms=tab
            out+=seg(0xc4,bytes([((0 if kind=='dc' else 1)<<4)|tid])+bytes(counts)+bytes(syms))
        sos=bytes([len(cidx)])
        for ci in cidx:
            tid=0 if ci==0 else 1;sos+=bytes([comps[ci].id,(tid<<4)|tid])
        sos+=bytes([Ss,Se,(Ah<<4)|Al])
        out+=seg(0xda,sos)
        bw=BitWriter();codemap={k:codes(t) for k,t in tables.items()}
        for e in ev:
            if e[0]=='rst':bw.marker(0xd0+e[1])
            elif e[0]=='bits':bw.put(e[1],e[2])
            else:
                code,ln=codemap[e[1]][e[2]];bw.put(code,ln)
                if e[4]:bw.put(e[3],e[4])
        bw.align();out+=bw.out
    out+=trailer
    return bytes(out)
def scan_units(comps,cidx,w,h,hmax,vmax):
    units=[]
    if len(cidx)==1:
        c=comps[cidx[0]]
        for by in range(c.by):
            for bx in range(c.bx):units.append([(cidx[0],bx,by)])
    else:
        mcux=(w+hmax*8-1)//(hmax*8);mcuy=(h+vmax*8-1)//(vmax*8)
        for my in range(mcuy):
            for mx in range(mcux):
                unit=[]
                for ci in cidx:
                    c=comps[ci]
                    for v in range(c.v):
                        for hh in range(c.h):unit.append((ci,mx*c.h+hh,my*c.v+v))
                units.append(unit)
    return units
