"""Public format descriptions, synthetic independently constructed bitmaps; no game assets."""
import itertools,struct,tempfile,pathlib,subprocess,os,random,sys
import test_retro_atari_c64 as t
P=pathlib.Path
pack=lambda n:struct.pack('>H',n)
with tempfile.TemporaryDirectory() as work:
    t.TMP=work;t.build()
    paths=[]; expected_cases=0
    def trial(ext,blob,res,ctx,raw,bank,mono=False):
        global expected_cases
        w,h,n=t.ST_MODES[res]; words=struct.unpack('>16000H',raw)
        # Read each expected pixel directly from its plane words.
        pal=[(255,255,255),(0,0,0)] if mono else [t.st_word_rgb(v) for v in bank]
        colors=[bytes([b,g,r,255]) for r,g,b in pal]
        expected=b''.join(colors[sum(((words[(i//16)*n+p]>>(15-i%16))&1)<<p for p in range(n))] for i in range(w*h))
        t.expect(ext,t.M_EXT,blob,w,h,ctx,expected,ext)
        f=P(work)/('case%d.'%expected_cases+ext);f.write_bytes(blob);paths.append(str(f));expected_cases+=1
        if os.environ.get("ATARI_FIXTURES"):
            dest=P(os.environ["ATARI_FIXTURES"]);dest.mkdir(exist_ok=True);(dest/f.name).write_bytes(blob);(dest/(f.name+".bgra")).write_bytes(expected)
        for cut in sorted({0,1,2,len(blob)//4,len(blob)//2,len(blob)-1}):
            assert t.run(t.M_EXT,blob[:cut],ext)[0]!=1,(ext,cut)
        for limit in [1,31999]:
            rc,l=t.guard(t.M_EXT,blob,workcap=limit,ext=ext);assert rc==0 and 'rc=3' in l,(ext,l)
        rng=random.Random(67)
        for _ in range(10):
            b=bytearray(blob);j=rng.randrange(len(b));b[j]^=rng.randrange(1,256)
            rc,l=t.guard(t.M_EXT,b,ext=ext);assert rc==0,(ext,l)
    bank=[0x777]+[((i*3)&7)<<8|((i*5)&7)<<4|(i&7) for i in range(1,16)]; pb=struct.pack('>16H',*bank)
    for res in range(3):
        words=[(j*881+29)&65535 for j in range(16000)]
        words[:140]=[0x5a5a]*140; words[140:144]=[0x9090]*4
        raw=bytearray(32000)
        for j,(g,col,row) in enumerate(itertools.product(range(4),range(20),range(200))):
            i=(80*row+4*col+g)*2;raw[i:i+2]=pack(words[j])
        ctrl=b'\0'+pack(140)+b'\4\xfd\1'+pack(16000-147)
        dat=[words[0],words[140]]+words[144:]
        for animated in (False,True):
            blob=bytes([res+3*animated])+(b'\x0f\1\0\1' if animated else b'')+pb+pack(len(ctrl))+pack(len(dat))+ctrl+struct.pack('>%dH'%len(dat),*dat)
            ext='tny' if animated else 'tn'+str(res+1)
            trial(ext,blob,res,49 if animated else 50+res,raw,bank,res==2)
            if animated:trial("tn"+str(res+4),blob,res,57+res,raw,bank,res==2)
        vals=[bytes([(j*5+i*79)&255 for i in range(4)]) for j in range(40)]
        counts=[200]*40
        raw=b''.join(vals)*200
        hdr=pb+b'40\r\n160\r\n'
        trial(['lpk','mpk','hpk'][res],hdr+bytes(counts)+b''.join(vals),res,54+res,raw,bank,res==2)
        # CA escape 255 / delta 7 / stride 3, non-uniform traversal,
        # literals, escaped literals and every count form, then early stop.
        seq=bytes([1,255])+bytes([61])*4+bytes([62])*8+bytes([63])*301+bytes([7])*257
        encoded=bytes([1,255,255,255,3,61,255,0,7,62,255,1,1,44,63,255,2,1,0,255,2,0])
        coords=[i for phase in range(3) for i in range(phase,32000,3)]
        raw=bytearray([7])*32000
        for i,b in zip(coords,seq):raw[i]=b
        prefix=b'CA'+bytes([1,res])+pb[:[32,8,0][res]]
        trial('ca'+str(res+1),prefix+b'\xff\7\0\3'+encoded,res,46+res,raw,bank,res==2)
    for vert in (False,True):
        seq=bytes([42,73])+bytes([0])*200+bytes([81])*143+bytes([73])*31655
        assert len(seq)==32000
        enc=bytearray([42,73,253,199,254,81,142])
        n=31655
        while n:
            l=min(n,256);enc.extend((254,73,l-1));n-=l
        raw=bytes(seq) if not vert else bytes(seq[(i%80)*400+i//80] for i in range(32000))
        trial('pac',(b'pM86' if vert else b'pM85')+bytes([253,0,254])+enc,2,53,raw,bank,True)
    assert not t.FAILS,t.FAILS
    # Invoke production DecodeThumb/CacheLoad/CacheStore on synthetic corpus.
    import subprocess as S
    root=P(__file__).resolve().parents[1]; d=P(work); objs=d/'app.o'
    S.run([t.NASM,'-f','elf64','-I',str(root)+'/',str(root/'tests/profile/probe.asm'),'-o',str(objs)],cwd=root,check=True)
    cobj=d/'check.o';S.run(['cc','-O2','-pthread','-c',str(root/'tests/profile/probe.c'),'-o',str(cobj)],check=True)
    def sym(*args):return {s.split()[-1] for s in S.check_output(['nm',*args],text=True).splitlines() if s.strip()}
    stubs=d/'stubs.c';stubs.write_text('#include <stdlib.h>\n#include <stdint.h>\n'+'\n'.join('__attribute__((ms_abi)) uintptr_t '+n+'(void){abort();}' for n in sorted(sym('-u',str(objs))-sym('--defined-only',str(cobj)))))
    app=d/'app';S.run(['cc','-O2','-pthread','-no-pie',str(cobj),str(stubs),str(objs),'-o',str(app)],check=True)
    cache=d/'cache';cache.mkdir()
    S.run([str(app),str(cache),*paths],cwd=d,env=dict(os.environ,NAV_PROFILE='0'),check=True,timeout=120)
