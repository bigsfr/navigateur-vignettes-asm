"""Public RECOIL executable (not linked), project-owned synthetic fixtures."""
import os, random, struct, tempfile, subprocess
from pathlib import Path
from PIL import Image
import test_retro_misc as t
rng=random.Random(77)
recoil=os.environ.get('RECOIL2PNG','recoil2png')
with tempfile.TemporaryDirectory() as d:
    t.TMP=d
    t.build()
    for ext,mode,n in [('dhr','e',16384),('dhgr','e',16384),('3200','8',38400),('sh3','8',38400),('shr','8',32768)]:
        for i in range(5):
            data=bytearray(rng.randbytes(n))
            if n==32768:
                for j in range(200): data[32000+j]=(j%16) | 0
            p=Path(d)/('tile.'+ext); p.write_bytes(data); png=Path(d)/'oracle.png'
            meta,b=t.run_asm(mode,data)
            if os.environ.get('NO_EXTERNAL_RECOIL')=='1':
                # Independent raster oracle: documented Apple display address map,
                # banks alternate groups of seven pixels, each row repeated twice.
                if n==16384:
                    ref=bytearray()
                    for band in range(3):
                        for scan in range(64):
                            y=band*64+scan
                            address=(scan%8)*1024+(scan//8)*128+band*40
                            row=b''.join(bytes([255 if data[address+j+bank]&(1<<bit) else 0])*3+b'\xff' for j in range(40) for bank in (0,8192) for bit in range(7))
                            ref+=row*2
                    assert bytes(ref)==b
                else:
                    w,h,ref=t.ref_shr(data);assert ref==b and meta[1:3]==(w,h)
            else:
                subprocess.run([recoil,'-o',str(png),str(p)],check=True)
                im=Image.open(png).convert('RGBA')
                if im.size==(640,400): im=im.crop((0,0,640,400)).resize((640,200),Image.Resampling.NEAREST)
                assert im.tobytes('raw','BGRA')==b,(ext,i,im.size,len(b))
        for cut in (1,n//2,n-1,n+1):
            rc,out=t.guard(mode,bytes(cut)); assert rc==0 and t.parse_guard(out)['rc']=='0',(ext,cut,out,rc)
        print('PASS',ext,'5 mathematical reference rasters, 4 size boundaries' if os.environ.get('NO_EXTERNAL_RECOIL')=='1' else '5 RECOIL rasters, 4 size boundaries',flush=True)
