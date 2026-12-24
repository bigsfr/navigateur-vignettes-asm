#!/usr/bin/env python3
# Reference VP8 keyframe decoder (test only) from RFC 6386.
import re, sys, os
BASE = os.path.join(os.path.dirname(__file__), '..', '..')
def load_table(name):
    txt = open(os.path.join(BASE, name)).read()
    vals = []
    for line in txt.splitlines():
        line = line.split(';')[0]
        m = re.search(r'\bdb\b(.*)', line)
        if m:
            vals += [int(x) for x in re.findall(r'\d+', m.group(1))]
    return vals
BMODE_PROB = load_table('vp8_table_bmode.inc')
DEF_PROBS = load_table('vp8_table_default.inc')
UPD_PROBS = load_table('vp8_table_update.inc')
DC_Q = [4,5,6,7,8,9,10,10,11,12,13,14,15,16,17,17,18,19,20,20,21,21,22,22,23,23,24,25,25,26,27,28,29,30,31,32,33,34,35,36,37,37,38,39,40,41,42,43,44,45,46,46,47,48,49,50,51,52,53,54,55,56,57,58,59,60,61,62,63,64,65,66,67,68,69,70,71,72,73,74,75,76,76,77,78,79,80,81,82,83,84,85,86,87,88,89,91,93,95,96,98,100,101,102,104,106,108,110,112,114,116,118,122,124,126,128,130,132,134,136,138,140,143,145,148,151,154,157]
AC_Q = [4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31,32,33,34,35,36,37,38,39,40,41,42,43,44,45,46,47,48,49,50,51,52,53,54,55,56,57,58,60,62,64,66,68,70,72,74,76,78,80,82,84,86,88,90,92,94,96,98,100,102,104,106,108,110,112,114,116,119,122,125,128,131,134,137,140,143,146,149,152,155,158,161,164,167,170,173,177,181,185,189,193,197,201,205,209,213,217,221,225,229,234,239,245,249,254,259,264,269,274,279,284]
assert len(DC_Q)==128 and len(AC_Q)==128, (len(DC_Q), len(AC_Q))
BANDS=[0,1,2,3,6,4,5,6,6,6,6,6,6,6,6,7]
ZIG=[0,1,4,8,5,2,3,6,9,12,13,10,7,11,14,15]
CAT_BASE=[5,7,11,19,35,67]
CAT_PROBS=[[159],[165,145],[173,148,140],[176,155,140,135],[180,157,141,134,130],[254,254,243,230,196,177,153,140,133,130,129]]
COEFF_TREE=[-11,2,0,4,-1,6,8,12,-2,10,-3,-4,14,16,-5,-6,18,20,-7,-8,-9,-10]
# tokens: 0..4 values, 5..10 cat1..6, 11 eob ; tree leaves -token (0 leaf =0)
def clamp(v,a,b): return a if v<a else b if v>b else v
def clamp255(v): return clamp(v,0,255)
class Bool:
    def __init__(self,data):
        self.data=data; self.pos=2; self.range=255; self.bit_count=0
        b0=data[0] if len(data)>0 else 0; b1=data[1] if len(data)>1 else 0
        self.value=(b0<<8)|b1
    def read(self,prob):
        split=1+(((self.range-1)*prob)>>8)
        if self.value >= (split<<8):
            bit=1; self.range-=split; self.value-=(split<<8)
        else:
            bit=0; self.range=split
        while self.range<128:
            self.value=(self.value<<1)&0xFFFFFFFF; self.range<<=1
            self.bit_count+=1
            if self.bit_count==8:
                self.bit_count=0
                nb=self.data[self.pos] if self.pos<len(self.data) else 0
                self.pos+=1; self.value|=nb
        return bit
    def lit(self,n):
        v=0
        for _ in range(n): v=(v<<1)|self.read(128)
        return v
    def signed(self,n):
        v=self.lit(n)
        return -v if self.read(128) else v
    def tree(self,tree,probs):
        i=0
        while True:
            i=tree[i+self.read(probs[i>>1])]
            if i<=0: return -i
def avg3(x,y,z): return (x+2*y+z+2)>>2
def avg2(x,y): return (x+y+1)>>1

def predict_block(mode,A,L,P,size):
    # A,L lists size, P corner; returns list of lists
    B=[[0]*size for _ in range(size)]
    if mode==0: # DC handled by caller for 16/8 (edge rules); here generic avg all
        v=(sum(A)+sum(L)+(size))//(2*size) if False else (sum(A)+sum(L)+size)//(2*size)
        # rounding: (sum + size) >> log2(2size) ; size=16 -> +16>>5 ; 8->+8>>4 ; 4->+4>>3
        sh={16:5,8:4,4:3}[size]; v=(sum(A)+sum(L)+(1<<(sh-1)))>>sh
        for r in range(size): B[r]=[v]*size
    elif mode==1:
        for r in range(size): B[r]=list(A)
    elif mode==2:
        for r in range(size): B[r]=[L[r]]*size
    elif mode==3:
        for r in range(size):
            for c in range(size): B[r][c]=clamp255(L[r]+A[c]-P)
    return B

def predict_b(mode,A8,L,P):
    # A8: 8 above, L:4 left, P corner. A array with A[-1]=P conceptually
    A=[P]+list(A8)  # A[1]=above0 ... index shift +1
    def a(i): return A[i+1]  # a(-1)=P, a(0..7)
    E=[L[3],L[2],L[1],L[0],P,a(0),a(1),a(2),a(3)]
    def avg3p_a(i): return avg3(a(i-1),a(i),a(i+1))
    def avg2p_a(i): return avg2(a(i),a(i+1))
    def avg3p_e(i): return avg3(E[i-1],E[i],E[i+1])
    def avg2p_e(i): return avg2(E[i],E[i+1])
    B=[[0]*4 for _ in range(4)]
    if mode==0:
        v=(4+sum(a(i) for i in range(4))+sum(L))>>3
        B=[[v]*4 for _ in range(4)]
    elif mode==1:
        for r in range(4):
            for c in range(4): B[r][c]=clamp255(L[r]+a(c)-P)
    elif mode==2:
        for c in range(4):
            v=avg3p_a(c)
            for r in range(4): B[r][c]=v
    elif mode==3:
        vals=[avg3(P,L[0],L[1]),avg3(L[0],L[1],L[2]),avg3(L[1],L[2],L[3]),avg3(L[2],L[3],L[3])]
        for r in range(4): B[r]=[vals[r]]*4
    elif mode==4: # LD
        vals=[avg3p_a(1),avg3p_a(2),avg3p_a(3),avg3p_a(4),avg3p_a(5),avg3p_a(6),avg3(a(6),a(7),a(7))]
        for r in range(4):
            for c in range(4): B[r][c]=vals[r+c]
    elif mode==5: # RD
        # B[r][c] depends r-c: 3->E1,2->E2,1->E3,0->E4,-1->E5,-2->E6,-3->E7 avg3p
        for r in range(4):
            for c in range(4): B[r][c]=avg3p_e(4-(r-c))
    elif mode==6: # VR
        B[3][0]=avg3p_e(2); B[2][0]=avg3p_e(3)
        B[3][1]=B[1][0]=avg3p_e(4); B[2][1]=B[0][0]=avg2p_e(4)
        B[3][2]=B[1][1]=avg3p_e(5); B[2][2]=B[0][1]=avg2p_e(5)
        B[3][3]=B[1][2]=avg3p_e(6); B[2][3]=B[0][2]=avg2p_e(6)
        B[1][3]=avg3p_e(7); B[0][3]=avg2p_e(7)
    elif mode==7: # VL
        B[0][0]=avg2p_a(0); B[1][0]=avg3p_a(1)
        B[2][0]=B[0][1]=avg2p_a(1); B[1][1]=B[3][0]=avg3p_a(2)
        B[2][1]=B[0][2]=avg2p_a(2); B[3][1]=B[1][2]=avg3p_a(3)
        B[2][2]=B[0][3]=avg2p_a(3); B[3][2]=B[1][3]=avg3p_a(4)
        B[2][3]=avg3p_a(5); B[3][3]=avg3p_a(6)
    elif mode==8: # HD
        B[3][0]=avg2p_e(0); B[3][1]=avg3p_e(1)
        B[2][0]=B[3][2]=avg2p_e(1); B[2][1]=B[3][3]=avg3p_e(2)
        B[2][2]=B[1][0]=avg2p_e(2); B[2][3]=B[1][1]=avg3p_e(3)
        B[1][2]=B[0][0]=avg2p_e(3); B[1][3]=B[0][1]=avg3p_e(4)
        B[0][2]=avg3p_e(5); B[0][3]=avg3p_e(6)
    elif mode==9: # HU
        # L with L[-1]=P
        def avg3p_l(i): return avg3(P if i==0 else L[i-1],L[i],L[i+1])
        def avg2p_l(i): return avg2(L[i],L[i+1])
        B[0][0]=avg2p_l(0); B[0][1]=avg3p_l(1)
        B[0][2]=B[1][0]=avg2p_l(1); B[0][3]=B[1][1]=avg3p_l(2)
        B[1][2]=B[2][0]=avg2p_l(2); B[1][3]=B[2][1]=avg3(L[2],L[3],L[3])
        for r,c in [(2,2),(2,3),(3,0),(3,1),(3,2),(3,3)]: B[r][c]=L[3]
    return B

def idct4(inp):
    # inp 16 raster dequantized; returns 16 residue
    tmp=[0]*16
    for i in range(4):
        ip=[inp[i],inp[4+i],inp[8+i],inp[12+i]]
        a1=ip[0]+ip[2]; b1=ip[0]-ip[2]
        t1=(ip[1]*35468)>>16; t2=ip[3]+((ip[3]*20091)>>16); c1=t1-t2
        t1=ip[1]+((ip[1]*20091)>>16); t2=(ip[3]*35468)>>16; d1=t1+t2
        tmp[i]=a1+d1; tmp[12+i]=a1-d1; tmp[4+i]=b1+c1; tmp[8+i]=b1-c1
    out=[0]*16
    for i in range(4):
        ip=tmp[i*4:(i+1)*4]
        a1=ip[0]+ip[2]; b1=ip[0]-ip[2]
        t1=(ip[1]*35468)>>16; t2=ip[3]+((ip[3]*20091)>>16); c1=t1-t2
        t1=ip[1]+((ip[1]*20091)>>16); t2=(ip[3]*35468)>>16; d1=t1+t2
        out[i*4]=(a1+d1+4)>>3; out[i*4+3]=(a1-d1+4)>>3
        out[i*4+1]=(b1+c1+4)>>3; out[i*4+2]=(b1-c1+4)>>3
    return out
def iwht4(inp):
    tmp=[0]*16
    for i in range(4):
        a1=inp[i]+inp[12+i]; b1=inp[4+i]+inp[8+i]; c1=inp[4+i]-inp[8+i]; d1=inp[i]-inp[12+i]
        tmp[i]=a1+b1; tmp[4+i]=c1+d1; tmp[8+i]=a1-b1; tmp[12+i]=d1-c1
    out=[0]*16
    for i in range(4):
        ip=tmp[i*4:(i+1)*4]
        a1=ip[0]+ip[3]; b1=ip[1]+ip[2]; c1=ip[1]-ip[2]; d1=ip[0]-ip[3]
        out[i*4]=((a1+b1)+3)>>3; out[i*4+1]=((c1+d1)+3)>>3
        out[i*4+2]=((a1-b1)+3)>>3; out[i*4+3]=((d1-c1)+3)>>3
    return out

class Frame:
    pass

def parse_webp(data):
    assert data[:4]==b'RIFF' and data[8:12]==b'WEBP'
    pos=12; vp8=None; alph=None; canvas=None
    while pos+8<=len(data):
        four=data[pos:pos+4]; size=int.from_bytes(data[pos+4:pos+8],'little')
        chunk=data[pos+8:pos+8+size]
        if four==b'VP8 ': vp8=chunk
        elif four==b'ALPH': alph=chunk
        elif four==b'VP8X':
            canvas=(int.from_bytes(chunk[4:7],'little')+1,int.from_bytes(chunk[7:10],'little')+1)
        pos+=8+size+(size&1)
    return vp8,alph,canvas

def decode_vp8(data):
    f=Frame()
    tag=int.from_bytes(data[0:3],'little')
    assert (tag&1)==0, 'not keyframe'
    f.version=(tag>>1)&7; first_size=(tag>>5)&0x7FFFF
    assert data[3:6]==b'\x9d\x01\x2a'
    f.W=int.from_bytes(data[6:8],'little')&0x3FFF
    f.H=int.from_bytes(data[8:10],'little')&0x3FFF
    f.mbW=(f.W+15)//16; f.mbH=(f.H+15)//16
    first=data[10:10+first_size]
    rest=data[10+first_size:]
    d=Bool(first)
    f.color_space=d.lit(1); f.clamping=d.lit(1)
    f.seg_enabled=d.lit(1)
    f.seg_update_map=0; f.seg_feature_mode=0
    f.seg_quant=[0]*4; f.seg_lf=[0]*4; f.seg_probs=[255]*3
    if f.seg_enabled:
        f.seg_update_map=d.lit(1); upd_feat=d.lit(1)
        if upd_feat:
            f.seg_feature_mode=d.lit(1)
            for i in range(4):
                if d.lit(1): f.seg_quant[i]=d.signed(7)
            for i in range(4):
                if d.lit(1): f.seg_lf[i]=d.signed(6)
        if f.seg_update_map:
            for i in range(3):
                if d.lit(1): f.seg_probs[i]=d.lit(8)
    f.filter_type=d.lit(1); f.lf_level=d.lit(6); f.sharpness=d.lit(3)
    f.lf_delta_enabled=d.lit(1); f.ref_lf=[0]*4; f.mode_lf=[0]*4
    if f.lf_delta_enabled:
        if d.lit(1):
            for i in range(4):
                if d.lit(1): f.ref_lf[i]=d.signed(6)
            for i in range(4):
                if d.lit(1): f.mode_lf[i]=d.signed(6)
    f.log2_parts=d.lit(2); nparts=1<<f.log2_parts
    f.base_q=d.lit(7)
    def qdelta():
        return d.signed(4) if d.lit(1) else 0
    f.ydc_delta=qdelta(); f.y2dc_delta=qdelta(); f.y2ac_delta=qdelta()
    f.uvdc_delta=qdelta(); f.uvac_delta=qdelta()
    f.refresh_entropy=d.lit(1)
    probs=list(DEF_PROBS)
    for i in range(1056):
        if d.read(UPD_PROBS[i]):
            probs[i]=d.lit(8)
    f.probs=probs
    f.mb_no_skip=d.lit(1)
    f.prob_skip=d.lit(8) if f.mb_no_skip else 0
    # token partitions
    parts=[]
    if nparts>1:
        sizes=[]
        for i in range(nparts-1):
            sizes.append(int.from_bytes(rest[i*3:i*3+3],'little'))
        off=3*(nparts-1)
        for s in sizes:
            parts.append(rest[off:off+s]); off+=s
        parts.append(rest[off:])
    else:
        parts=[rest]
    f.part_decoders=[Bool(p) for p in parts]
    # MB modes
    mbs=[]
    above_bmode=[0]*(f.mbW*4)
    for my in range(f.mbH):
        left_bmode=[0]*4
        for mx in range(f.mbW):
            mb={}
            mb['seg']=0
            if f.seg_enabled and f.seg_update_map:
                mb['seg']=d.tree([2,4,0,-1,-2,-3],f.seg_probs)
            mb['skip']=d.read(f.prob_skip) if f.mb_no_skip else 0
            ymode=d.tree([-4,2,4,6,0,-1,-2,-3],[145,156,163,128])
            mb['ymode']=ymode
            bmodes=[0]*16
            if ymode==4:
                for j in range(16):
                    r,c=j//4,j%4
                    A=above_bmode[mx*4+c] if r==0 else bmodes[j-4]
                    L=left_bmode[r] if c==0 else bmodes[j-1]
                    probs9=BMODE_PROB[(A*10+L)*9:(A*10+L)*9+9]
                    bmodes[j]=d.tree([0,2,-1,4,-2,6,8,12,-3,10,-5,-6,-4,14,-7,16,-8,-9],probs9)
            else:
                mapped=[0,2,3,1][ymode]
                bmodes=[mapped]*16
            mb['bmodes']=bmodes
            mb['uvmode']=d.tree([0,2,-1,4,-2,-3],[142,114,183])
            mbs.append(mb)
            for c in range(4): above_bmode[mx*4+c]=bmodes[12+c]
            for r in range(4): left_bmode[r]=bmodes[r*4+3]
    f.mbs=mbs
    # planes padded
    pw=f.mbW*16; ph=f.mbH*16
    Y=bytearray(pw*ph); U=bytearray((pw//2)*(ph//2)); V=bytearray((pw//2)*(ph//2))
    f.Y,f.U,f.V,f.pw,f.ph=Y,U,V,pw,ph
    above_ctx=[[0]*9 for _ in range(f.mbW)]
    for my in range(f.mbH):
        td=f.part_decoders[my % nparts]
        left_ctx=[0]*9
        for mx in range(f.mbW):
            mb=mbs[my*f.mbW+mx]
            decode_mb(f,td,mx,my,mb,above_ctx[mx],left_ctx)
    loop_filter(f)
    return f

def dequant_factors(f,seg):
    if f.seg_enabled:
        qi=f.seg_quant[seg] if f.seg_feature_mode==1 else f.base_q+f.seg_quant[seg]
    else:
        qi=f.base_q
    qi=clamp(qi,0,127)
    def cl(v): return clamp(v,0,127)
    ydc=DC_Q[cl(qi+f.ydc_delta)]; yac=AC_Q[qi]
    y2dc=DC_Q[cl(qi+f.y2dc_delta)]*2
    y2ac=max(8,AC_Q[cl(qi+f.y2ac_delta)]*155//100)
    uvdc=min(132,DC_Q[cl(qi+f.uvdc_delta)]); uvac=AC_Q[cl(qi+f.uvac_delta)]
    return (ydc,yac,y2dc,y2ac,uvdc,uvac)

def decode_block(f,td,plane,first,ctx):
    coeffs=[0]*16; prev_zero=False; ctx3=ctx; nz=False
    for i in range(first,16):
        band=BANDS[i]
        base=((plane*8+band)*3+ctx3)*11
        probs=f.probs[base:base+11]
        if prev_zero:
            # start at node 2
            node=2
            while True:
                node=COEFF_TREE[node+td.read(probs[node>>1])]
                if node<=0: token=-node; break
        else:
            token=td.tree(COEFF_TREE,probs)
        if token==11: break
        if token==0:
            val=0
        else:
            if token<=4: val=token
            else:
                cat=token-5; v=0
                for p in CAT_PROBS[cat]: v=v+v+td.read(p)
                val=CAT_BASE[cat]+v
            if td.read(128): val=-val
            nz=True
        coeffs[ZIG[i]]=val
        av=abs(val)
        ctx3=0 if av==0 else 1 if av==1 else 2
        prev_zero=(val==0)
    return coeffs,nz

def get_above(plane,pw,x,y,n,default=127):
    if y==0: return [default]*n
    off=(y-1)*pw+x
    return list(plane[off:off+n])
def get_left(plane,pw,x,y,n,default=129):
    if x==0: return [default]*n
    return [plane[(y+i)*pw+x-1] for i in range(n)]
def get_corner(plane,pw,x,y):
    if y==0: return 127
    if x==0: return 129
    return plane[(y-1)*pw+x-1]

def predict_mb_plane(plane,pw,x,y,size,mode):
    A=get_above(plane,pw,x,y,size); L=get_left(plane,pw,x,y,size); P=get_corner(plane,pw,x,y)
    if mode==0:
        if x==0 and y==0: v=128
        elif y==0:
            sh={16:4,8:3}[size]; v=(sum(L)+(1<<(sh-1)))>>sh
        elif x==0:
            sh={16:4,8:3}[size]; v=(sum(A)+(1<<(sh-1)))>>sh
        else:
            sh={16:5,8:4}[size]; v=(sum(A)+sum(L)+(1<<(sh-1)))>>sh
        B=[[v]*size for _ in range(size)]
    else:
        B=predict_block(mode,A,L,P,size)
    for r in range(size):
        for c in range(size):
            plane[(y+r)*pw+x+c]=B[r][c]

def decode_mb(f,td,mx,my,mb,above_ctx,left_ctx):
    ymode=mb['ymode']; has_y2=(ymode!=4)
    ydc,yac,y2dc,y2ac,uvdc,uvac=dequant_factors(f,mb['seg'])
    # prediction
    if ymode!=4:
        predict_mb_plane(f.Y,f.pw,mx*16,my*16,16,ymode)
    predict_mb_plane(f.U,f.pw//2,mx*8,my*8,8,mb['uvmode'])
    predict_mb_plane(f.V,f.pw//2,mx*8,my*8,8,mb['uvmode'])
    if mb['skip']:
        # reset contexts except Y2 preserved
        for i in range(8): above_ctx[i]=0; left_ctx[i]=0
        if ymode==4:
            # B_PRED prediction still needed subblock by subblock (no residue)
            for j in range(16):
                predict_subblock(f,mx,my,j,mb['bmodes'][j],None)
        mb['eob']=0
        return
    # Y2
    y2dc_vals=[0]*16
    if has_y2:
        ctx=above_ctx[8]+left_ctx[8]
        coeffs,nz=decode_block(f,td,1,0,ctx)
        above_ctx[8]=1 if nz else 0; left_ctx[8]=1 if nz else 0
        dq=[c*(y2dc if i==0 else y2ac) for i,c in enumerate(coeffs)]
        # store as int16 wrap
        dq=[((v+32768)&0xFFFF)-32768 for v in dq]
        y2dc_vals=iwht4(dq)
    eob_any=False
    # Y blocks: decode all coeffs first? B_PRED prediction needs residue of previous
    # subblocks, so decode+reconstruct sequentially. For 16x16 prediction already done.
    for j in range(16):
        r,c=j//4,j%4
        ctx_a=above_ctx[c] if r==0 else mb.setdefault('y_nz',[0]*16)[j-4]
        ctx_l=left_ctx[r] if c==0 else mb['y_nz'][j-1]
        plane=0 if has_y2 else 3
        first=1 if has_y2 else 0
        coeffs,nz=decode_block(f,td,plane,first,ctx_a+ctx_l)
        mb.setdefault('y_nz',[0]*16)[j]=1 if nz else 0
        if r==3: above_ctx[c]=1 if nz else 0
        if c==3: left_ctx[r]=1 if nz else 0
        if nz: eob_any=True
        dq=[0]*16
        for i in range(16):
            if i==0 and has_y2:
                dq[0]=y2dc_vals[j]
            else:
                dq[i]=coeffs[i]*(ydc if i==0 else yac)
        dq=[((v+32768)&0xFFFF)-32768 for v in dq]
        residue=idct4(dq)
        if ymode==4:
            predict_subblock(f,mx,my,j,mb['bmodes'][j],residue)
        else:
            add_residue(f.Y,f.pw,mx*16+c*4,my*16+r*4,residue)
    # chroma
    for pi,plane_buf in enumerate([f.U,f.V]):
        slot0=4 if pi==0 else 6
        nzarr=[0]*4
        for j in range(4):
            r,c=j//2,j%2
            ctx_a=above_ctx[slot0+c] if r==0 else nzarr[j-2]
            ctx_l=left_ctx[slot0+r] if c==0 else nzarr[j-1]
            coeffs,nz=decode_block(f,td,2,0,ctx_a+ctx_l)
            nzarr[j]=1 if nz else 0
            if r==1: above_ctx[slot0+c]=1 if nz else 0
            if c==1: left_ctx[slot0+r]=1 if nz else 0
            if nz: eob_any=True
            dq=[coeffs[i]*(uvdc if i==0 else uvac) for i in range(16)]
            dq=[((v+32768)&0xFFFF)-32768 for v in dq]
            residue=idct4(dq)
            add_residue(plane_buf,f.pw//2,mx*8+c*4,my*8+r*4,residue)
    mb['eob']=1 if eob_any else 0

def add_residue(plane,pw,x,y,residue):
    for r in range(4):
        for c in range(4):
            idx=(y+r)*pw+x+c
            plane[idx]=clamp255(plane[idx]+residue[r*4+c])

def predict_subblock(f,mx,my,j,mode,residue):
    r,c=j//4,j%4
    x=mx*16+c*4; y=my*16+r*4; pw=f.pw; Y=f.Y
    # above 8
    if y==0:
        A8=[127]*8; P=127
    else:
        A8=[Y[(y-1)*pw+x+i] for i in range(4)]
        if c<3:
            A8+=[Y[(y-1)*pw+x+4+i] for i in range(4)]
        elif my==0:
            A8+=[127]*4
        else:
            for i in range(4):
                xx=min(mx*16+16+i,pw-1)
                A8.append(Y[(my*16-1)*pw+xx])
        P=129 if x==0 else Y[(y-1)*pw+x-1]
    if x==0:
        L=[129]*4
        if y>0: P=129
    else:
        L=[Y[(y+i)*pw+x-1] for i in range(4)]
    B=predict_b(mode,A8,L,P)
    for rr in range(4):
        for cc in range(4):
            v=B[rr][cc]+(residue[rr*4+cc] if residue else 0)
            Y[(y+rr)*pw+x+cc]=clamp255(v)

# ---- loop filter ----
def c8(v): return clamp(v,-128,127)
def common_adjust(use_outer,p1,p0,q0,q1):
    # returns (new_p0,new_q0,a) pixel values
    sp1,sp0,sq0,sq1=p1-128,p0-128,q0-128,q1-128
    a=c8((c8(sp1-sq1) if use_outer else 0)+3*(sq0-sp0))
    b=c8(a+3)>>3
    a=c8(a+4)>>3
    return clamp255(sp0+b+128),clamp255(sq0-a+128),a
def filter_yes(I,E,p3,p2,p1,p0,q0,q1,q2,q3):
    return ((abs(p0-q0)*2+abs(p1-q1)//2)<=E and abs(p3-p2)<=I and abs(p2-p1)<=I
            and abs(p1-p0)<=I and abs(q3-q2)<=I and abs(q2-q1)<=I and abs(q1-q0)<=I)
def hev(thr,p1,p0,q0,q1):
    return abs(p1-p0)>thr or abs(q1-q0)>thr

def mb_lf_level(f,mb):
    lvl=f.lf_level
    if f.seg_enabled:
        if f.seg_feature_mode==1: lvl=f.seg_lf[mb['seg']]
        else: lvl+=f.seg_lf[mb['seg']]
    if f.lf_delta_enabled:
        lvl+=f.ref_lf[0]
        if mb['ymode']==4: lvl+=f.mode_lf[0]
    return clamp(lvl,0,63)

def loop_filter(f):
    if f.lf_level==0 and not f.seg_enabled:
        # still may have segment levels; handled per MB below
        pass
    for my in range(f.mbH):
        for mx in range(f.mbW):
            mb=f.mbs[my*f.mbW+mx]
            lvl=mb_lf_level(f,mb)
            if lvl==0: continue
            interior=lvl
            if f.sharpness:
                interior>>= 2 if f.sharpness>4 else 1
                if interior>9-f.sharpness: interior=9-f.sharpness
            if interior==0: interior=1
            mb_limit=(lvl+2)*2+interior
            sub_limit=lvl*2+interior
            hev_thr=2 if lvl>=40 else 1 if lvl>=15 else 0
            skip_sub = (mb['ymode']!=4 and not mb.get('eob',0) and not mb['skip']==0)
            # eob: if skip coeff, no coeffs; if decoded and none nz, eob=0
            skip_sub = (mb['ymode']!=4 and (mb['skip'] or not mb.get('eob',0)))
            planes=[(f.Y,f.pw,16),(f.U,f.pw//2,8),(f.V,f.pw//2,8)]
            if f.filter_type==1:
                planes=planes[:1]
            # 1 left MB edge (vertical)
            if mx>0:
                for plane,pw,size in planes:
                    x=mx*size; y=my*size
                    for i in range(size):
                        filter_segment(f,plane,pw,x,y+i,1,True,interior,mb_limit,hev_thr)
            # 2 vertical subblock edges
            if not skip_sub:
                for plane,pw,size in planes:
                    step=4
                    for ex in range(step,size,step):
                        x=mx*size+ex; y=my*size
                        for i in range(size):
                            filter_segment(f,plane,pw,x,y+i,1,False,interior,sub_limit,hev_thr)
            # 3 top MB edge (horizontal)
            if my>0:
                for plane,pw,size in planes:
                    x=mx*size; y=my*size
                    for i in range(size):
                        filter_segment(f,plane,pw,x+i,y,0,True,interior,mb_limit,hev_thr)
            # 4 horizontal subblock edges
            if not skip_sub:
                for plane,pw,size in planes:
                    for ey in range(4,size,4):
                        x=mx*size; y=my*size+ey
                        for i in range(size):
                            filter_segment(f,plane,pw,x+i,y,0,False,interior,sub_limit,hev_thr)

def filter_segment(f,plane,pw,x,y,vertical,is_mb,interior,limit,hev_thr):
    # edge between (x-1,y)-(x,y) if vertical else (x,y-1)-(x,y)
    pts=[]
    for k in range(-4,4):
        if vertical: pts.append(plane[y*pw+x+k])
        else: pts.append(plane[(y+k)*pw+x])
    p3,p2,p1,p0,q0,q1,q2,q3=pts
    def put(idx,val):
        k=idx-4
        if vertical: plane[y*pw+x+k]=val
        else: plane[(y+k)*pw+x]=val
    if f.filter_type==1:
        if abs(p0-q0)*2+abs(p1-q1)//2<=limit:
            np0,nq0,a=common_adjust(1,p1,p0,q0,q1)
            put(3,np0); put(4,nq0)
        return
    if not filter_yes(interior,limit,p3,p2,p1,p0,q0,q1,q2,q3):
        return
    hv=hev(hev_thr,p1,p0,q0,q1)
    if is_mb:
        if not hv:
            sp1,sp0,sq0,sq1,sp2,sq2=p1-128,p0-128,q0-128,q1-128,p2-128,q2-128
            w=c8(c8(sp1-sq1)+3*(sq0-sp0))
            a=c8((27*w+63)>>7); put(4,clamp255(sq0-a+128)); put(3,clamp255(sp0+a+128))
            a=c8((18*w+63)>>7); put(5,clamp255(sq1-a+128)); put(2,clamp255(sp1+a+128))
            a=c8((9*w+63)>>7); put(6,clamp255(sq2-a+128)); put(1,clamp255(sp2+a+128))
        else:
            np0,nq0,a=common_adjust(1,p1,p0,q0,q1); put(3,np0); put(4,nq0)
    else:
        np0,nq0,a0=common_adjust(1 if hv else 0,p1,p0,q0,q1)
        put(3,np0); put(4,nq0)
        if not hv:
            a=(a0+1)>>1
            put(5,clamp255(q1-128-a+128)); put(2,clamp255(p1-128+a+128))

def to_rgb(f):
    # libwebp-ish BT601 limited, nearest chroma (for reference comparison)
    out=bytearray(f.W*f.H*3)
    for y in range(f.H):
        for x in range(f.W):
            Yv=f.Y[y*f.pw+x]; Uv=f.U[(y//2)*(f.pw//2)+x//2]; Vv=f.V[(y//2)*(f.pw//2)+x//2]
            r=clamp255(round(1.164*(Yv-16)+1.596*(Vv-128)))
            g=clamp255(round(1.164*(Yv-16)-0.813*(Vv-128)-0.391*(Uv-128)))
            b=clamp255(round(1.164*(Yv-16)+2.018*(Uv-128)))
            i=(y*f.W+x)*3; out[i]=r; out[i+1]=g; out[i+2]=b
    return bytes(out)

if __name__=='__main__':
    data=open(sys.argv[1],'rb').read()
    vp8,alph,canvas=parse_webp(data)
    f=decode_vp8(vp8)
    print(f.W,f.H,'q',f.base_q,'lf',f.lf_level,f.filter_type,'sharp',f.sharpness,
          'seg',f.seg_enabled,'parts',1<<f.log2_parts,'skipflag',f.mb_no_skip)
    if len(sys.argv)>2:
        open(sys.argv[2],'wb').write(to_rgb(f))
        # also dump YUV
        open(sys.argv[2]+'.yuv','wb').write(bytes(f.Y)+bytes(f.U)+bytes(f.V))
