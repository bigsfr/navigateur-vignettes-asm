#!/usr/bin/env python3
"""Cinq portraits 875x1485 de contenus et densités variés. Tester les deux
oracles dav1d/libaom et le vrai wrapper, sans ouvrir d'images personnelles.
Réutilise le harnais produit par test_avif_qmatrix_v84.py --artifacts DIR.
"""
import argparse,hashlib,subprocess
from pathlib import Path
from PIL import Image,ImageDraw
import test_avif3 as common
import test_avif_v51_chroma_depth as native
from ref_avif import parse_avif
def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('artifacts',type=Path);args=parser.parse_args()
    base=args.artifacts.resolve();wrap=str(base/'harness_wrap'); w,h=875,1485
    # Motif synthétique avec une région de type texte, de hautes fréquences,
    # une zone uniforme, un dégradé et une zone pseudo-aléatoire déterministe.
    rgb=Image.new('RGB',(w,h)); px=rgb.load(); st=1
    for y in range(h):
        for x in range(w):
            st=(1664525*st+1013904223)&0xffffffff
            grad=(x*150//w+50,y*160//h+25,(x+y)*140//(w+h)+60)
            if (x+y//3)%w<w//3: px[x,y]=tuple(min(255,max(0,c+((st>>24)-128)//3)) for c in grad)
            elif y<h//2: px[x,y]=grad
            elif x<w//2: px[x,y]=(240,40,120) if (x//7+y//5)%2 else (10,110,220)
            else:px[x,y]=(50,120,190)
    dr=ImageDraw.Draw(rgb)
    for y in range(10,h,83):dr.text((10,y),'V84 - mire synthetique 0123456789 / ABCDEFG / #',fill=(244,244,240))
    p=base/'portrait-mixte-source.png';rgb.save(p)
    for crf,pix,level in [(18,'yuv420p',0),(30,'yuv420p',8),(40,'yuv420p',14),(25,'yuv444p10le',4),(35,'gray',10)]:
        out=base/f'portrait-mixte-{crf}-{pix}.avif'
        subprocess.run(['ffmpeg','-y','-v','error','-i',str(p),'-c:v','libaom-av1','-still-picture','1','-cpu-used','7','-crf',str(crf),'-pix_fmt',pix,'-enable-palette','0','-enable-intrabc','0','-aom-params',f'enable-qm=1:qm-min={level}:qm-max={level}',str(out)],check=True)
        r=parse_avif(out.read_bytes())[0];assert (r['frame_w'],r['frame_h'],r['qm_y'])==(w,h,level)
        raw=[]
        for codec in ('libdav1d','libaom-av1'):
            raw.append(subprocess.run(['ffmpeg','-v','error','-c:v',codec,'-i',str(out),'-map','0:v:0','-frames:v','1','-pix_fmt',native.pix_of(r),'-f','rawvideo','-'],capture_output=True,check=True).stdout)
        assert raw[0]==raw[1],out
        from array import array
        samples=array('H');samples.frombytes(raw[0]) if r['depth']>8 else samples.extend(raw[0])
        bgra=native.ref_bgra16(samples,r)
        result=common.run_wrap(wrap,str(out),str(base))
        assert result['code']==1 and result['bgra']==bgra,(out,result['code'],result['detail'],result['diag'])
        print(out.name,out.stat().st_size,'octets',len(samples),'echantillons de reference','BGRA exact',hashlib.sha256(bgra).hexdigest()[:16],flush=True)
if __name__=='__main__':main()
