#!/usr/bin/env python3
"""Corpus SCT genere (ffmpeg/libaom cote test) + MAE0 + comptes.
Motifs ecran : rectangles plats, glyphes repetes, damier, motifs
repetes a distance, gradient+rectangles."""
import os, subprocess, sys, tempfile
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from PIL import Image, ImageDraw
import test_avif_sct as test_sct

def pattern(kind, w, h):
    im = Image.new('RGB', (w, h), (240, 240, 235))
    d = ImageDraw.Draw(im)
    cols = [(200,30,30),(30,160,60),(30,60,200),(230,200,40),(20,20,20),(240,240,235)]
    if kind == 'rects':
        for i in range(24):
            x = (i*37) % max(1,w-60); y = (i*53) % max(1,h-40)
            d.rectangle([x,y,x+50,y+30], fill=cols[i%6])
    elif kind == 'glyphs':
        for row in range(0, h, 24):
            for col in range(0, w, 16):
                c = cols[(row//24+col//16) % 5]
                d.rectangle([col+2,row+3,col+11,row+5], fill=c)
                d.rectangle([col+2,row+3,col+4,row+18], fill=c)
                d.rectangle([col+2,row+16,col+11,row+18], fill=c)
                if (col//16) % 3 == 0:
                    d.rectangle([col+9,row+3,col+11,row+18], fill=c)
    elif kind == 'checker':
        s = 16
        for y in range(0,h,s):
            for x in range(0,w,s):
                d.rectangle([x,y,x+s-1,y+s-1], fill=cols[((x//s)+(y//s))%2*4])
    elif kind == 'repeat':
        # motif 48x32 repete a distance (IBC), decalages impairs
        for oy in range(0, h, 65):
            for ox in range(0, w, 97):
                for i in range(6):
                    d.rectangle([ox+i*7, oy+i*5, ox+i*7+20, oy+i*5+12],
                                fill=cols[i%6])
    elif kind == 'grad':
        for x in range(w):
            v = x*255//max(1,w-1)
            d.line([(x,0),(x,h)], fill=(v, 255-v, 128))
        for i in range(12):
            x=(i*61)%max(1,w-70); y=(i*41)%max(1,h-50)
            d.rectangle([x,y,x+64,y+40], fill=cols[i%6])
    return im

# nom, motif, w,h, crf, pix, palette, intrabc, aom-params, extra ffmpeg
CASES = [
 ('pal_rects_420', 'rects',256,192,30,'yuv420p',1,0,'',[]),
 ('pal_glyphs_420', 'glyphs',256,192,30,'yuv420p',1,0,'enable-restoration=1:enable-cdef=1',[]),
 ('pal_checker_444', 'checker',192,160,20,'yuv444p',1,0,'',[]),
 ('pal_rects_422', 'rects',256,192,30,'yuv422p',1,0,'',[]),
 ('pal_glyphs_444_10', 'glyphs',256,192,30,'yuv444p10le',1,0,'',[]),
 ('pal_rects_420_10', 'rects',192,144,25,'yuv420p10le',1,0,'',[]),
 ('pal_rects_422_12', 'rects',192,144,25,'yuv422p12le',1,0,'',[]),
 ('pal_glyphs_444_12', 'glyphs',192,144,25,'yuv444p12le',1,0,'',[]),
 ('pal_mono', 'glyphs',192,144,30,'gray',1,0,'',[]),
 ('pal_mono10', 'rects',192,144,30,'gray10le',1,0,'',[]),
 ('pal_odd', 'glyphs',130,98,30,'yuv420p',1,0,'',[]),
 ('pal_ll', 'rects',192,144,0,'yuv420p',1,0,'',[]),
 ('pal_crf50', 'glyphs',256,192,50,'yuv420p',1,0,'',[]),
 ('pal_crf10', 'rects',256,192,10,'yuv444p',1,0,'',[]),
 ('pal_sb128', 'glyphs',384,288,30,'yuv420p',1,0,'sb-size=128',[]),
 ('pal_tiles', 'glyphs',384,288,30,'yuv420p',1,0,'',['-tile-columns','1','-tile-rows','1']),
 ('pal_reducedtx', 'rects',256,192,30,'yuv420p',1,0,'reduced-tx-type-set=1',[]),
 ('ibc_repeat_420', 'repeat',384,288,30,'yuv420p',1,1,'',[]),
 ('ibc_glyphs_420', 'glyphs',384,288,30,'yuv420p',1,1,'',[]),
 ('ibc_checker_444', 'checker',256,192,20,'yuv444p',1,1,'',[]),
 ('ibc_repeat_422', 'repeat',320,240,30,'yuv422p',1,1,'',[]),
 ('ibc_repeat_444_10', 'repeat',320,240,30,'yuv444p10le',1,1,'',[]),
 ('ibc_repeat_420_12', 'repeat',256,192,30,'yuv420p12le',1,1,'',[]),
 ('ibc_ll', 'repeat',256,192,0,'yuv420p',1,1,'',[]),
 ('ibc_crf50', 'glyphs',384,288,50,'yuv420p',1,1,'',[]),
 ('ibc_crf10', 'repeat',384,288,10,'yuv420p',1,1,'',[]),
 ('ibc_odd', 'repeat',261,195,30,'yuv420p',1,1,'',[]),
 ('ibc_sb128', 'repeat',384,288,30,'yuv420p',1,1,'sb-size=128',[]),
 ('ibc_tiles', 'repeat',384,288,30,'yuv420p',1,1,'',['-tile-columns','1','-tile-rows','1']),
 ('ibc_mono', 'glyphs',256,192,30,'gray',1,1,'',[]),
 ('ibc_grad', 'grad',320,240,35,'yuv420p',1,1,'',[]),
 ('ibc_reducedtx', 'repeat',320,240,30,'yuv420p',1,1,'reduced-tx-type-set=1',[]),
]

def main():
    outdir = sys.argv[1] if len(sys.argv)>1 else '/tmp/sctcorpus'
    os.makedirs(outdir, exist_ok=True)
    results = []
    with tempfile.TemporaryDirectory() as tmp:
        exe = test_sct.build(tmp)
        for name,kind,w,h,crf,pix,pal,ibc,aom,extra in CASES:
            png = os.path.join(tmp,name+'.png')
            pattern(kind,w,h).save(png)
            avif = os.path.join(outdir,name+'.avif')
            cmd = ['ffmpeg','-v','error','-y','-i',png,'-c:v','libaom-av1',
                   '-still-picture','1','-crf',str(crf),'-b:v','0',
                   '-cpu-used','2','-pix_fmt',pix,
                   '-enable-palette',str(pal),'-enable-intrabc',str(ibc)]
            if aom: cmd += ['-aom-params',aom]
            cmd += extra + [avif]
            r = subprocess.run(cmd, capture_output=True, text=True)
            if r.returncode != 0:
                print(f'{name}: ENCODEUR REFUSE {r.stderr.strip()[:160]}')
                results.append((name,'encodeur-refuse'))
                continue
            try:
                test_sct.check(exe, avif, tmp)
                results.append((name,'MAE0'))
            except AssertionError as e:
                print(f'{name}: ECHEC {e}')
                results.append((name,'ECHEC'))
    print('== bilan ==')
    for n,s in results: print(n,s)
    bad = [n for n,s in results if s=='ECHEC']
    print(f'{sum(1 for _,s in results if s=="MAE0")}/{len(results)} MAE0, echecs={bad}')

if __name__ == '__main__':
    main()
