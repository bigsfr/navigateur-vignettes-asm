#!/usr/bin/env python3
"""Genere corpus_filter_intra/ : AVIF contraints filter-intra v49
(enable-filter-intra=1, intra-edge-filter=0, CDEF/restoration off,
loopfilter-control=0 = pas de deblock, palette/intrabc off).
Motifs + bruit deterministe (voir test_filter_intra.py : sans bruit,
libaom detecte du screen-content et pose allow_sct=1, refuse).
ffmpeg/libaom cote test uniquement.
Usage : python3 gen_corpus_filter_intra.py
"""
import os
from test_filter_intra import FI_FORCED, FI_FULL, encode

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, 'corpus_filter_intra')
os.makedirs(OUT, exist_ok=True)
CASES = [
    ('fi_sinus_128', 'sinus', 128, 96, 15, FI_FORCED, 'yuv420p', 2, 10),
    ('fi_walk_128', 'walk', 128, 96, 15, FI_FORCED, 'yuv420p', 2, 10),
    ('fi_vramp_128', 'vramp', 128, 96, 15, FI_FORCED, 'yuv420p', 2, 10),
    ('fi_sinus_full', 'sinus', 128, 96, 15, FI_FULL, 'yuv420p', 2, 10),
    ('fi_gray_64', 'sinus', 64, 48, 15, FI_FORCED, 'gray', 2, 10),
    ('fi_odd_63x65', 'walk', 63, 65, 20, FI_FORCED, 'yuv420p', 2, 10),
]
for name, pat, w, h, crf, opts, pix, cpu, amp in CASES:
    p = encode(OUT, name, pat, w, h, crf, opts, pix, cpu, amp)
    os.unlink(os.path.join(OUT, name + '.png'))
    print(name, os.path.getsize(p))
