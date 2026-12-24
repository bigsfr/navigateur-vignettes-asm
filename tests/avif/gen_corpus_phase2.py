#!/usr/bin/env python3
"""Genere corpus_phase2/ : AVIF reels contraints au sous-ensemble vise
par la phase 2 (masque Avif2Coverage == 0) : 8 bits 4:2:0, 1 tuile,
CDEF/restoration/filter-intra/edge-filter desactives cote encodeur.
Ce sont les cibles du futur decodeur de tuile ; aucun n'est decode
aujourd'hui (placeholder raison=7). ffmpeg/libaom cote test uniquement.
Usage : python3 gen_corpus_phase2.py
"""
import os, subprocess
from PIL import Image, ImageDraw
HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, 'corpus_phase2')
os.makedirs(OUT, exist_ok=True)
OPTS = ('enable-cdef=0:enable-restoration=0:enable-filter-intra=0:'
        'enable-intra-edge-filter=0:enable-smooth-intra=0:'
        'enable-angle-delta=0:enable-cfl-intra=0:loopfilter-control=0')
for name, (w, h) in {'subset_1x1': (1, 1), 'subset_16x16': (16, 16),
                     'subset_64x48': (64, 48),
                     'subset_127x63': (127, 63)}.items():
    im = Image.new('RGB', (w, h))
    px = im.load()
    for y in range(h):
        for x in range(w):
            px[x, y] = (x * 255 // max(w - 1, 1),
                        y * 255 // max(h - 1, 1), (x * 3 + y * 5) % 256)
    if w > 20:
        ImageDraw.Draw(im).ellipse(
            [w // 5, h // 5, 4 * w // 5, 4 * h // 5], fill=(220, 40, 40))
    png = os.path.join(OUT, name + '.png')
    im.save(png)
    avif = os.path.join(OUT, name + '.avif')
    subprocess.run(['ffmpeg', '-y', '-v', 'error', '-i', png,
                    '-frames:v', '1', '-c:v', 'libaom-av1',
                    '-still-picture', '1', '-cpu-used', '8',
                    '-pix_fmt', 'yuv420p', '-crf', '30',
                    '-aom-params', OPTS, avif], check=True)
    print(name, os.path.getsize(avif))
