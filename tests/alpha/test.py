import struct,os,pathlib as P,subprocess as S,tempfile,sys
from PIL import Image,ImageDraw
R=P.Path(__file__).resolve().parents[2]
with tempfile.TemporaryDirectory() as td:
 d=P.Path(td);o=d/'probe.o'
 S.run(['nasm','-f','elf64','-I',str(R)+'/',str(R/'tests/profile/probe.asm'),'-o',str(o)],cwd=R,check=True)
 S.run(['cc','-O2','-pthread','-c',str(R/'tests/alpha/probe.c'),'-o',str(d/'probe-c.o')],check=True)
 defs={l.split()[-1] for l in S.check_output(['nm','--defined-only',str(d/'probe-c.o')],text=True).splitlines() if l.strip()}
 und={l.split()[-1] for l in S.check_output(['nm','-u',str(o)],text=True).splitlines() if l.strip()}
 (d/'stubs.c').write_text('#include <stdlib.h>\n#include <stdio.h>\n#include <stdint.h>\n'+'\n'.join(f'__attribute__((ms_abi)) uintptr_t {n}(void){{fprintf(stderr,"unexpected Win32 shim: {n}\\n");abort();}}' for n in sorted(und-defs)))
 S.run(['cc','-O2','-pthread','-no-pie',str(d/'probe-c.o'),str(d/'stubs.c'),str(o),'-o',str(d/'test')],check=True)
 (d/'a.svg').write_text('<svg xmlns="http://www.w3.org/2000/svg" width="160" height="160"><rect x="12" y="12" width="52" height="120" fill="black"/><circle cx="92" cy="68" r="44" fill="#d03050" opacity="0.5"/><rect x="92" y="92" width="44" height="44" fill="#1569c9"/></svg>')
 i=Image.new('RGBA',(320,240),(0,0,0,0));dr=ImageDraw.Draw(i);dr.rectangle((20,20,110,220),fill=(0,0,0,255));dr.rectangle((125,20,200,220),fill=(255,0,0,128));dr.rectangle((215,20,300,220),fill=(50,180,255,255));i.save(d/'rgba.png');i.save(d/'alpha.webp',lossless=True);i.resize((64,64)).save(d/'alpha.ico')
 i.convert('P',colors=16).save(d/'palette.png',transparency=0)
 g=Image.new('RGB',(320,240),(255,0,255));ImageDraw.Draw(g).rectangle((50,50,250,180),fill=(0,0,0));g.save(d/'key.png',transparency=(255,0,255));g.save(d/'opaque.bmp')
 g.convert('P').save(d/'key.gif',transparency=0)
 # QOI: RGBA alpha=128 followed by RGB op (must preserve alpha).
 (d/'test.qoi').write_bytes(b'qoif'+struct.pack('>IIBB',2,1,4,0)+bytes([255,200,30,50,128,254,30,200,50])+b'\0'*7+b'\1')
 # TGA: 32-bit fourth byte reserved (descriptor attribute bits zero).
 (d/'reserved.tga').write_bytes(struct.pack('<BBBHHBHHHHBB',0,0,2,0,0,0,0,0,2,2,32,32)+bytes([0,0,0,0])*4)
 files=['a.svg','rgba.png','alpha.webp','alpha.ico','palette.png','key.png','opaque.bmp','key.gif','test.qoi','reserved.tga']
 if len(sys.argv)>1:
  (d/'provided.svg').write_bytes(P.Path(sys.argv[1]).read_bytes());files.append('provided.svg')
 c=d/'cache';c.mkdir()
 S.run([str(d/'test'),str(c),*map(lambda f:str(d/f),files)],cwd=d,env=dict(os.environ,NAV_PROFILE='0'),check=True,timeout=120)
 a=Image.frombytes('RGBA',(160,160),(d/'alpha-raw.bin').read_bytes(),'raw','BGRA').convert('RGB')
 b=Image.frombytes('RGBA',(160,160),(d/'alpha-display.bin').read_bytes(),'raw','BGRA').convert('RGB')
 out=Image.new('RGB',(680,372),'white');out.paste(a.resize((320,320),Image.Resampling.NEAREST),(10,40));out.paste(b.resize((320,320),Image.Resampling.NEAREST),(350,40))
 draw=ImageDraw.Draw(out);draw.text((10,12),'Avant : alpha ignore',fill='black');draw.text((350,12),'V67 : damier sur transparence',fill='black')
 out.save(P.Path(os.environ.get("ALPHA_COMPARISON",str(R.parent/"v67-artifacts/alpha-comparison.png"))))
