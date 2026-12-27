"""DecodeGifNative: first image rectangle on the logical screen.
Independent reference uses spec background colour when opaque and a transparent
canvas when GCE declares transparency. Pillow cross-checks compatible cases.
Synthetic data only. Usage: python tests/test_gif_canvas.py HARNESS NEW-DIR
"""
from pathlib import Path
import itertools, struct, random, io, subprocess, sys
from PIL import Image
from test_gif_decode import _frame, expected_bgra, run_case

GP=[(20,30,40),(100,110,120),(200,210,220),(250,30,180)]
LP=[(1,2,3),(4,5,6),(7,8,9),(10,11,12)]
def make(w,h,fw,fh,left,top,pix,bg,tr,local,interlace,global_palette=True):
    colors=GP if global_palette else None
    hbuf=b'GIF89a'+struct.pack('<HHBBB',w,h,0xF1 if colors else 0,bg,0)
    if colors:hbuf+=b''.join(bytes(c) for c in colors)
    if tr is not None:hbuf+=b'\x21\xf9\x04\x01\x00\x00'+bytes([tr,0])
    f=_frame(fw,fh,pix,interlace,LP if local else None)
    f=f[:1]+struct.pack('<HH',left,top)+f[5:]
    return hbuf+f+b'\x3b'
def oracle(w,h,fw,fh,left,top,pixels,bg,tr,local,gct):
    pal=LP if local else GP
    fill=(*pal[tr],0) if tr is not None else ((*GP[bg],255) if gct else (0,0,0,0))
    im=Image.new('RGBA',(w,h),fill)
    values=[(*pal[i],0 if i==tr else 255) for i in pixels]
    for y in range(fh):
        for x in range(fw):im.putpixel((left+x,top+y),values[y*fw+x])
    return im

def main(harness,work):
    work.mkdir();r=random.Random(327);count=0;pillow=0
    shapes=[(7,6,3,3,2,1),(15,11,2,7,13,4),(5,8,4,1,1,7),(8,7,8,7,0,0),(7,7,1,1,0,0),(9,9,5,6,0,3)]
    for shape in shapes:
        w,h,fw,fh,l,t=shape
        pixels=[r.randrange(4) for _ in range(fw*fh)]
        for bg,tr,local,interlace,gct in itertools.product((0,2),(None,0,3),(False,True),(False,True),(False,True)):
            if not gct and not local:continue
            data=make(*shape,pixels,bg,tr,local,interlace,gct)
            expected=oracle(*shape,pixels,bg,tr,local,gct)
            raw=expected.tobytes('raw','BGRA')
            name=f'case-{count:03}'
            run_case(harness,work,name,data,w,h,raw)
            # Pillow uses active palette index 0 for opaque uncovered pixels.
            # Cross-check transparent/interlaced and full-canvas cases exactly.
            if tr is not None or (not local and gct and bg==0) or (fw,fh)==(w,h):
                pi=Image.open(io.BytesIO(data)).convert('RGBA')
                assert pi.tobytes()==expected.tobytes(),name
                pillow+=1
            if count%16==0:expected.save(work/(name+'.png'))
            count+=1
    print(count,'raw BGRA logical-canvas cases exact;',pillow,'Pillow independent cross-checks')
if __name__=='__main__': main(Path(sys.argv[1]).resolve(),Path(sys.argv[2]).resolve())
