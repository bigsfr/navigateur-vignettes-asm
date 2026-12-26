#!/usr/bin/env python3
"""Teste la boucle de déquantification NASM réellement utilisée (pas une copie).
Toutes les 19 formes; matrices Y/U/V, niveaux 0..15, plans 8/10/12 bits,
transformations 2D et cas sans matrice; signes, clips et modulo 24 bits.
Le banc ne mesure QUE la déquantification (pas l'ouverture d'une vignette).
--compare : autre avif3.inc avec support QM (p.ex. premier chemin scalaire).
"""
import argparse, ctypes as C, os, random, re, shutil, statistics, subprocess, tempfile, time
from pathlib import Path
srcdir=Path(__file__).resolve().parents[2]
TX=[(4,4),(8,8),(16,16),(32,32),(64,64),(4,8),(8,4),(8,16),(16,8),(16,32),(32,16),(32,64),(64,32),(4,16),(16,4),(8,32),(32,8),(16,64),(64,16)]
class Params(C.Structure):
    _fields_=[('quant',C.c_void_p),('out',C.c_void_p)]+[(s,C.c_int32) for s in ('plane','tx','tx_type','depth','dc','ac','qy','qu','qv','useqm','repeat')]
def build(tmp,path,name):
    source=path.read_text();info=(srcdir/'avif.inc').read_text(); defines=[]
    names=['ST_INFO','ST_PLANETX','ST_QUANT','ST_DEQUANT','ST_DQCLIPHI','AV_USING_QMATRIX','AV_QM_Y','AV_QM_U','AV_QM_V']
    for k in names:
        defines.append(re.search(r'^%define '+k+r'\s+\d+',source+'\n'+info,re.M)[0])
    core=source.split('A3Reconstruct:',1)[1]
    loop='.deq:\n'+core.split('.deq:\n',1)[1].split('.tx:\n',1)[0]
    table='A3_QM_OFFSETS:\n'+source.split('A3_QM_OFFSETS:\n',1)[1] if 'A3_QM_OFFSETS:\n' in source else ''
    consts=('A3_QM_RND: times 8 dd 16\nA3_QM_MASK: times 8 dd 0xffffff' if 'A3_QM_RND: times' in source else '')
    start="""
bits 64
default rel
global TestQuantKernel
section .bss
alignb 64
state: resb 2048
info: resb 8192
section .text
TestQuantKernel:
    push rbp
    push rbx
    push r12
    push r13
    push r14
    push r15
    mov rbp,rsp
    sub rsp,96
    lea r12,[state]
    lea rdx,[info]
    mov [r12+ST_INFO],rdx
    mov rax,[rdi]
    mov [r12+ST_QUANT],rax
    mov rax,[rdi+8]
    mov [r12+ST_DEQUANT],rax
    mov eax,[rdi+16]
    mov [rbp-4],eax
    mov eax,[rdi+20]
    mov [rbp-16],eax
    lea rcx,[txwidth]
    movzx esi,byte [rcx+rax]
    mov [rbp-20],esi
    lea rcx,[txheight]
    movzx esi,byte [rcx+rax]
    mov [rbp-24],esi
    mov esi,32
    mov ecx,[rbp-20]
    cmp ecx,esi
    cmova ecx,esi
    mov [rbp-28],ecx
    mov ecx,[rbp-24]
    cmp ecx,esi
    cmova ecx,esi
    mov [rbp-32],ecx
    lea rcx,[shift_table]
    movzx ecx,byte [rcx+rax]
    mov eax,1
    shl eax,cl
    mov [rbp-36],eax
    mov eax,[rdi+24]
    mov [r12+ST_PLANETX],eax
    mov ecx,[rdi+28]
    add ecx,7
    mov eax,1
    shl eax,cl
    dec eax
    mov [r12+ST_DQCLIPHI],eax
    mov eax,[rdi+32]
    mov [rbp-40],eax
    mov eax,[rdi+36]
    mov [rbp-44],eax
    mov eax,[rdi+40]
    mov [rdx+AV_QM_Y],eax
    mov eax,[rdi+44]
    mov [rdx+AV_QM_U],eax
    mov eax,[rdi+48]
    mov [rdx+AV_QM_V],eax
    mov eax,[rdi+52]
    mov [rdx+AV_USING_QMATRIX],eax
    mov eax,[rdi+56]
    mov [rbp-72],eax
"""
    if 'log2(dqDenom)' in core.split('.deq:\n')[0]:start=start.replace('mov [rbp-36],eax','mov [rbp-36],ecx')
    asm='\n'.join(defines)+start+loop+"""
.tx:
    dec dword [rbp-72]
    jnz .deq
    add rsp,96
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    pop rbp
    ret
section .rodata
align 32
"""+consts+'\ntxwidth: db '+','.join(str(w) for w,h in TX)+'\ntxheight: db '+','.join(str(h) for w,h in TX)+'\nshift_table: db '+','.join(str(0 if w*h<=256 else 1 if w*h<=1024 else 2) for w,h in TX)+'\n'+table
    obj=tmp/(name+'.o'); inp=tmp/(name+'.asm'); so=tmp/(name+'.so');inp.write_text(asm)
    subprocess.run([os.environ.get('NASM') or shutil.which('nasm') or 'nasm','-f','elf64',str(inp),'-o',str(obj)],check=True)
    subprocess.run(['ld','-shared','-z','noexecstack',str(obj),'-o',str(so)],check=True)
    dll=C.CDLL(str(so));fun=dll.TestQuantKernel;fun.argtypes=[C.POINTER(Params)];fun.restype=None;return fun
def run(args,tmp):
    source=srcdir/'avif3.inc'; f=build(tmp,source,'tested')
    tables={}
    for m in re.finditer(r'^A3_QM_(\d+)x(\d+):\n((?:\s*db [^\n]+\n)+)',source.read_text(),re.M):
        w,h=map(int,m.group(1,2));tables[w,h]=bytes(map(int,re.findall(r'\b\d+\b',m[3])))
    qbuf=(C.c_int32*4096)(); out=(C.c_int32*4096)()
    rng=random.Random(8402); count=positions=0
    for tx,(w,h) in enumerate(TX):
        tw,th=min(w,32),min(h,32);area=tw*th; shift=0 if w*h<=256 else 1 if w*h<=1024 else 2
        for lev in range(16):
            for plane in range(3):
                for txt in [0,5,8,9,10,16]:
                    depth=[8,10,12][(tx+lev+txt+plane)%3]; cap=(1<<(depth+7))-1
                    # Valeurs Q réelles aux extrémités, y compris Q12 maximal.
                    dc={8:1336,10:5347,12:21387}[depth]; ac={8:1828,10:7312,12:29247}[depth]
                    qm=[(lev+6)%16,(lev+10)%16,(lev+9)%16];qm[plane]=lev
                    sel=(lev*2+(plane!=0))*area
                    vals=[rng.choice([0,0,0,-1,1,-17,17,-1048575,1048575,rng.randint(-1048575,1048575)]) for _ in range(area)]
                    qbuf[:area]=vals
                    # Marque les zones non réécrites : les hautes fréquences de taille 64 doivent sortir nulles.
                    C.memset(out,0xa5,C.sizeof(out))
                    par=Params(C.addressof(qbuf),C.addressof(out),plane,tx,txt,depth,dc,ac,*qm,1,1)
                    f(C.byref(par))
                    exp=[0]*(w*h); wt=tables[tw,th]; use=(lev!=15 and txt<9)
                    for i,coef in enumerate(vals):
                        coefq=ac if i else dc
                        if use:coefq=(coefq*wt[sel+i]+16)>>5
                        n=((abs(coef)*coefq)&0xffffff)>>shift
                        y,x=divmod(i,tw);exp[y*w+x]=max(-cap-1,min(cap,-n if coef<0 else n))
                    got=[z for y in range(h) for z in out[y*64:y*64+w]]
                    assert got==exp,(tx,lev,plane,txt,depth,next((i for i in range(len(exp)) if exp[i]!=got[i]),None))
                    count+=1;positions+=w*h
    print('KERNEL exact',count,'combinations',positions,'positions: 19 tx sizes x 16 levels x 3 planes x 6 transform types; depths 8/10/12, 24-bit wrap and clipping')
    if not args.compare:return
    g=build(tmp,Path(args.compare),'compare'); times=[]
    for tx in [0,1,2,3,6,8]:
        w,h=TX[tx];area=w*h
        rng=random.Random(84)
        qbuf[:area]=[rng.randint(-128,128) if rng.random()<0.3 else 0 for _ in range(area)]
        p=Params(C.addressof(qbuf),C.addressof(out),1,tx,0,10,809,1201,1,4,12,1,max(2000,1500000//area))
        obs=[[],[]]
        for i in range(9):
            for v in ([0,1] if i%2==0 else [1,0]):
                before=time.process_time_ns(); [g,f][v](C.byref(p));dt=time.process_time_ns()-before
                if i:obs[v].append(dt/(p.repeat*area))
        m=[statistics.median(c) for c in obs]
        print('BENCH_KERNEL',f'{w}x{h}','reference',round(m[0],3),'tested',round(m[1],3),'ns/coeff','ratio',round(m[0]/m[1],2),flush=True)
if __name__=='__main__':
    ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--compare')
    args=ap.parse_args()
    with tempfile.TemporaryDirectory() as t:run(args,Path(t))
