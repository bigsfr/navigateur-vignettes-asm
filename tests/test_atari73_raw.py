"""Known-pixel fixtures, generated from color indices without commercial art."""
import struct, tempfile, pathlib
import test_retro_atari_c64 as t
with tempfile.TemporaryDirectory() as work:
    t.TMP=work
    t.build()
    for ext,ctx,res in [('doo',42,2),('sd0',43,0),('sd1',44,1),('sd2',45,2),('ca1',46,0),('ca2',47,1),('ca3',48,2)]:
        w,h,n=t.ST_MODES[res]; idx=t.st_indices(res); pix=t.st_screen_interleaved(idx,n)
        for ste in (False,True) if res<2 else (False,):
            pal=t.st_palette(16,ste)
            bank=struct.pack('>16H',*pal)
            if ext.startswith('ca'): prefix=b'CA'+bytes([0,res])+bank[:[32,8,0][res]]
            elif ext.startswith('sd'): prefix=bytes(4)+bank+bytes([0x45])*92
            else: prefix=b''
            f=prefix+pix
            expected=(t.st_expected(idx,pal,ste) if res<2 else t.bgra([((0,0,0) if z else (255,255,255)) for row in idx for z in row]))
            t.expect(ext+' STE='+str(ste),t.M_EXT,f,w,h,ctx,expected,ext='.'+ext.upper())
            for bad in [f[:1],f[:-1],f+b'X']+([b'ZZ'+f[2:],f[:2]+b'\1'+f[3:],f[:3]+b'\xff'+f[4:]] if ext.startswith('ca') else [b'BAD!'+f[4:]] if ext.startswith('sd') else []):
                assert t.run(t.M_EXT,bad,ext)[0]!=1, ext
            assert t.run(t.M_EXT,f,'zzz')[0]!=1
            code,out=t.guard(t.M_EXT,f,outcap=w*h*4-1,ext=ext); assert code==0 and 'rc=2' in out,(ext,out)
    assert not t.FAILS,t.FAILS
    # Test via exact app classification, DecodeThumb, and cache readback.
    import os, subprocess as S
    from pathlib import Path as P
    root=P(__file__).resolve().parents[1]; d=P(work); objs=d/'app.o'
    paths=[]
    def add(ext,b):
        p=d/('sample.'+ext);p.write_bytes(b);paths.append(str(p))
    for res in range(3):
        w,h,n=t.ST_MODES[res]; i=t.st_indices(res); pix=t.st_screen_interleaved(i,n)
        bank=struct.pack('>16H',*t.st_palette())
        add('sd'+str(res),bytes(4)+bank+bytes(92)+pix)
        add('ca'+str(res+1),b'CA'+bytes([0,res])+bank[:[32,8,0][res]]+pix)
        add('pc'+str(res+1),struct.pack('>H',32768+res)+bank+t.packbits40(t.st_screen_plane_scanline(i,n)))
        if res==2:add('doo',pix)
    i,pal=t.spectrum_picture()
    add('spu',bytes(160)+t.st_screen_interleaved(i,4)+b''.join(struct.pack('>48H',*row) for row in pal))
    xp=[(0,0,0),(1000,1000,1000)]
    add('ximg',t.gem_header(1,32,8,ximg_pal=xp)+b''.join(t.gem_literal(line) for line in t.gem_planar_lines([[x%2 for x in range(32)] for y in range(8)],1)))
    S.run([t.NASM,'-f','elf64','-I',str(root)+'/',str(root/'tests/profile/probe.asm'),'-o',str(objs)],cwd=root,check=True)
    cobj=d/'check.o';S.run(['cc','-O2','-pthread','-c',str(root/'tests/profile/probe.c'),'-o',str(cobj)],check=True)
    def sym(*args):return {s.split()[-1] for s in S.check_output(['nm',*args],text=True).splitlines() if s.strip()}
    stubs=d/'stubs.c';stubs.write_text('#include <stdlib.h>\n#include <stdint.h>\n'+'\n'.join('__attribute__((ms_abi)) uintptr_t '+n+'(void){abort();}' for n in sorted(sym('-u',str(objs))-sym('--defined-only',str(cobj)))))
    app=d/'app';S.run(['cc','-O2','-pthread','-no-pie',str(cobj),str(stubs),str(objs),'-o',str(app)],check=True)
    cache=d/'cache';cache.mkdir()
    S.run([str(app),str(cache),*paths],cwd=d,env=dict(os.environ,NAV_PROFILE='0'),check=True,timeout=120)
