"""Imagic native exact source pixels and real DecodeThumb pipeline.
Optional pinned public-domain disk fixture; extract images only as data.
No external assets redistributed or programs executed.
"""
from pathlib import Path as P
import tempfile,struct,os,subprocess as S,random,hashlib
from PIL import Image
import test_retro_atari_c64 as t

def pd_disk(path):
    b=P(path).read_bytes();assert hashlib.sha256(b).hexdigest()=='3b5109ae72e928a8a71a06b58e05660a18b85da0e3c62d832e40d149120e8b83'
    assert struct.unpack_from('>5H',b)==(0xe0f,10,0,0,79)
    p=10;out=bytearray()
    for _ in range(80):
        n=struct.unpack_from('>H',b,p)[0];p+=2;s=b[p:p+n];p+=n
        if n==5120:out+=s;continue
        q=0;r=bytearray()
        while q<n:
            x=s[q];q+=1
            if x==229:
                y=s[q];k=int.from_bytes(s[q+1:q+3],'big');q+=3;assert 0<k<=5120-len(r);r+=bytes([y])*k
            else:r.append(x)
        assert len(r)==5120;out+=r
    assert p==len(b) and len(out)==409600
    fat=out[512:512+2560]; root=5632;datas=9216
    for i in range(root,root+112*32,32):
        x=out[i:i+32];ext=x[8:11]
        if ext not in (b'IC1',b'IC2',b'IC3'):continue
        cl=int.from_bytes(x[26:28],'little');nb=int.from_bytes(x[28:32],'little');r=bytearray();seen=set()
        while 2<=cl<4080:
            assert cl not in seen;seen.add(cl);r+=out[datas+(cl-2)*1024:datas+(cl-1)*1024];v=int.from_bytes(fat[cl*3//2:cl*3//2+2],'little');cl=v>>4 if cl&1 else v&4095
        assert len(r)>=nb
        yield x[:8].decode().strip()+'.'+ext.decode().lower(),bytes(r[:nb])

def encode(seq,esc):
    r=bytearray();i=0
    while i<len(seq):
        j=i+1
        while j<len(seq) and seq[j]==seq[i] and j-i<512:j+=1
        n=j-i;v=seq[i]
        if n>=257:r.extend([esc,1,0,n-257,v])
        elif n>=3 and n-1 not in (esc,2):r.extend([esc,n-1,v])
        elif n>=3 or n==2:r.extend([esc,0,n-1,v])
        else:r.extend([esc,esc] if v==esc else [v])
        i=j
    return bytes(r)

def synthetic(res,seed):
    rng=random.Random(seed);pal=t.st_palette();seq=bytes([0xfb,1,7])+bytes([0x34])*301+bytes([0x45])*3+bytes([0,0])+bytes(rng.randrange(256) for _ in range(32000-309))
    assert len(seq)==32000
    raw=bytearray(32000)
    for i,v in enumerate(seq):raw[(i%200)*160+i//200]=v
    esc=0xfb;data=encode(seq,esc)+bytes([esc,2,0]);head=bytearray(67);head[:4]=b'IMDC';head[4:6]=struct.pack('>H',res);head[6:38]=struct.pack('>16H',*pal);head[64:67]=bytes([200,2,esc]);
    if (len(data)+67)&1:data+=b'\xff'
    head[50:52]=struct.pack('>H',len(data)+3)
    w,h,planes=t.ST_MODES[res];words=struct.unpack('>16000H',raw)
    colors=[(255,255,255),(0,0,0)] if res==2 else [t.st_word_rgb(v) for v in pal]
    pix=b''.join(bytes([colors[k][2],colors[k][1],colors[k][0],255]) for k in (sum(((words[(i//16)*planes+p]>>(15-i%16))&1)<<p for p in range(planes)) for i in range(w*h)))
    return bytes(head)+data,w,h,pix

if __name__=='__main__':
    recoil=os.environ['RECOIL2PNG']
    with tempfile.TemporaryDirectory() as work:
        t.TMP=work;t.build();d=P(work);paths=[];fixtures=[];g=0;bad=0;mutations=0;refusals=0;real_count=0
        def trial(name,data,expected=None):
            global g,bad,mutations,refusals
            ext=name.rsplit('.',1)[1];res=int(ext[-1])-1;w,h,_=t.ST_MODES[res];p=d/(str(len(paths))+'-'+name);p.write_bytes(data);paths.append(str(p));fixtures.append(data)
            png=p.with_suffix('.png');S.run([recoil,'-o',str(png),str(p)],check=True)
            img=Image.open(png).convert('RGBA');raw=img.tobytes('raw','BGRA')
            if res==1:
                assert img.size==(w,h*2);assert all(raw[y*w*4:(y+1)*w*4]==raw[(y+1)*w*4:(y+2)*w*4] for y in range(0,h*2,2))
                raw=b''.join(raw[y*w*4:(y+1)*w*4] for y in range(0,h*2,2))
            else:assert img.size==(w,h)
            if expected is not None:assert raw==expected,name
            t.expect(name,t.M_EXT,data,w,h,73+res,raw,ext)
            assert not t.FAILS,t.FAILS
            for lims, want in [({'outcap':w*h*4-1},2),({'workcap':31999},3),({'budget':1},0)]:
                q,x=t.guard(t.M_EXT,data,ext=ext,**lims);assert q==0 and f'rc={want}' in x,x;g+=1
            for cut in (0,1,4,50,66,67,len(data)//2,len(data)-1):
                q,x=t.guard(t.M_EXT,data[:cut],ext=ext);assert q==0 and 'rc=0' in x,x;bad+=1
            rng=random.Random(len(paths)*82)
            for _ in range(10):
                m=bytearray(data);m[rng.randrange(len(m))]^=rng.randrange(1,256);q,x=t.guard(t.M_EXT,m,ext=ext);assert q==0,x;mutations+=1;refusals+=('rc=0' in x)
        for res in range(3):
            b,w,h,pix=synthetic(res,82+res);trial('synthetic.ic'+str(res+1),b,pix)
        if os.environ.get('IMAGIC_PD_DISK'):
            for n,b in pd_disk(os.environ['IMAGIC_PD_DISK']):trial(n,b);real_count+=1
        else:print('NOTICE: real PD disk not supplied; synthetic oracle only')
        print(f'PASS {len(paths)} source rasters exact, {real_count} real files; {g} cap/budget refusals; {bad} truncations; {mutations} guarded mutations ({refusals} refused)')
        if os.environ.get('PIPELINE','1')=='1':
            root=P(__file__).resolve().parents[1];objs=d/'app.o'
            S.run([t.NASM,'-f','elf64','-I',str(root)+'/',str(root/'tests/profile/probe.asm'),'-o',str(objs)],cwd=root,check=True)
            cobj=d/'check.o';S.run(['cc','-O2','-pthread','-c',str(root/'tests/profile/probe.c'),'-o',str(cobj)],check=True)
            def sym(*args):return {s.split()[-1] for s in S.check_output(['nm',*args],text=True).splitlines() if s.strip()}
            stubs=d/'stubs.c';stubs.write_text('#include <stdlib.h>\n#include <stdint.h>\n'+'\n'.join('__attribute__((ms_abi)) uintptr_t '+n+'(void){abort();}' for n in sorted(sym('-u',str(objs))-sym('--defined-only',str(cobj)))))
            app=d/'app';S.run(['cc','-O2','-pthread','-no-pie',str(cobj),str(stubs),str(objs),'-o',str(app)],check=True)
            cache=d/'cache';cache.mkdir()
            S.run([str(app),str(cache),*paths],cwd=d,env=dict(os.environ,NAV_PROFILE='0'),check=True,timeout=120)
