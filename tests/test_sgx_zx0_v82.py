"""Synthetic SGX compressed by official ZX0 v2; no external code in runtime."""
from pathlib import Path as P
import tempfile,struct,os,subprocess as S,random
import test_retro_misc as t
from test_symbos_sgx import part
from PIL import Image
zx0=os.environ['ZX0'];dzx0=os.environ['DZX0'];recoil=os.environ['RECOIL2PNG']
with tempfile.TemporaryDirectory() as work:
    t.TMP=work;t.build();paths=[];d=P(work);fixtures=[];seq=0
    def compressed(raw,k):
        global seq
        seq+=1;nh=3 if not k else 8; pix=raw[nh:]; assert len(pix)>4
        inp=d/f'{seq}.bin';z=d/f'{seq}.zx0';out=d/f'{seq}.dec';inp.write_bytes(pix[:-4])
        S.run([zx0,'-q',str(inp),str(z)],check=True,stdout=S.DEVNULL)
        S.run([dzx0,str(z),str(out)],check=True,stdout=S.DEVNULL)
        assert out.read_bytes()==pix[:-4]
        block=pix[-4:]+b'\0\0'+z.read_bytes()
        return bytes([raw[0]|128])+raw[1:nh]+struct.pack('<H',len(block))+block,len(pix)
    def trial(name,data,w,h,pix,need,raw=None):
        t.expect_ok(name,'s',data,w,h,pix,workneed=need)
        p=d/(name+'.sgx');p.write_bytes(data);paths.append(str(p));fixtures.append(data)
        if raw is not None:
            r=d/(name+'-raw.sgx');r.write_bytes(raw);png=r.with_suffix('.png')
            S.run([recoil,'-o',str(png),str(r)],check=True)
            im=Image.open(png).convert('RGBA');assert im.size==(w,h) and im.tobytes('raw','BGRA')==pix
            paths.append(str(r))
        rc,txt=t.guard('s',data);assert rc==0 and t.parse_guard(txt).get('rc')=='1',txt
        for args,want in [((w*h*4-1,need),2),((w*h*4,need-1),3),((w*h*4,need,1),0)]:
            q,txt=t.guard('s',data,*args);assert q==0 and t.parse_guard(txt).get('rc')==str(want),txt
    for k,w,h in [(0,20,1),(0,17,7),(0,252,255),(1,29,5),(2,24,11),(2,508,100)]:
        raw,rows=part(k,w,h,0);c,n=compressed(raw,k)
        trial(f'compressed{k}_{w}',c,w,h,b''.join(rows),n,raw if k!=1 else None)
    rng=random.Random(822)
    pal=[0xffff80,0,0xff8000,0x800000,0x00ffff,0x000080,0x8080ff,0x0000ff,0xffffff,0x008000,0x00ff00,0xff00ff,0xffff00,0x808080,0xff8080,0xff0000]
    for i in range(3):
        w,h=128,32;seqbytes=bytes(rng.randrange(256) for _ in range(512))
        raster=(seqbytes+seqbytes[111:400]+b'\x21'*700+seqbytes)[:2048].ljust(2048,b'\x41')
        raw=struct.pack('<BBHHH',64,5,64,w,h)+raster
        pix=b''.join(struct.pack('<I',0xff000000|pal[v]) for b0 in raster for v in (b0>>4,b0&15))
        ccx,n=compressed(raw,2);trial(f'complex{i}',ccx,w,h,pix,n,raw)
    a,ra=part(0,8,7,0);b,rb=part(0,9,7,1);c,rc=part(2,17,5,3)
    aa,na=compressed(a,0);cc,nc=compressed(c,2);raw=a+b+b'\xff\0\0'+c+b'\0\0\0'
    data=aa+b+b'\xff\0\0'+cc+b'\0\0\0';p=b''.join(x+y for x,y in zip(ra,rb))+b''.join(rc)
    trial('mixed',data,17,12,p,max(na,nc))
    hdr=bytearray(128);hdr[18]=2;hdr[64:67]=len(data).to_bytes(3,'little');hdr[67:69]=sum(hdr[:67]).to_bytes(2,'little')
    trial('amsdos',bytes(hdr)+data,17,12,p,max(na,nc))
    # Wrong compressed size, nonzero prefix, unsupported code, absent EOF.
    bad=[b'',aa[:5],aa[:-1],bytes([0x80])+aa[1:],aa[:3]+b'\xff\xff'+aa[5:],aa[:9]+b'\x01'+aa[10:]]
    for x in bad:
        q,txt=t.guard('s',x); assert q==0 and t.parse_guard(txt).get('rc')=='0',txt
    rng=random.Random(82);rejected=0
    for x in fixtures:
        for i in range(25):
            m=bytearray(x);m[rng.randrange(len(m))]^=rng.randrange(1,256)
            q,txt=t.guard('s',m);assert q==0,txt;rejected+=t.parse_guard(txt).get('rc')=='0'
    assert not t.FAILS,t.FAILS
    print(f'{len(fixtures)} compressed SGX pixel exact; {len(bad)} refusals; {25*len(fixtures)} guarded mutations ({rejected} refused)')
    if os.environ.get('PIPELINE','1')=='1':
        root=P(__file__).resolve().parents[1];objs=d/'app.o'
        S.run([t.NASM,'-f','elf64','-I',str(root)+'/',str(root/'tests/profile/probe.asm'),'-o',str(objs)],cwd=root,check=True)
        cobj=d/'check.o';S.run(['cc','-O2','-pthread','-c',str(root/'tests/profile/probe.c'),'-o',str(cobj)],check=True)
        def sym(*args):return {s.split()[-1] for s in S.check_output(['nm',*args],text=True).splitlines() if s.strip()}
        stubs=d/'stubs.c';stubs.write_text('#include <stdlib.h>\n#include <stdint.h>\n'+'\n'.join('__attribute__((ms_abi)) uintptr_t '+n+'(void){abort();}' for n in sorted(sym('-u',str(objs))-sym('--defined-only',str(cobj)))))
        app=d/'app';S.run(['cc','-O2','-pthread','-no-pie',str(cobj),str(stubs),str(objs),'-o',str(app)],check=True)
        cache=d/'cache';cache.mkdir()
        S.run([str(app),str(cache),*paths],cwd=d,env=dict(os.environ,NAV_PROFILE='0'),check=True,timeout=120)
