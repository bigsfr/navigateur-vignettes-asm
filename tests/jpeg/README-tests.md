# Tests decodeur JPEG (decoders.inc) — post-v28
`python3 gen_jpeg_v28.py` puis `python3 test_jpeg_v28.py` (harnais
capacites reelles tests/png/harness_caps mode j).
15 cas : baseline/progressif/restart/CMYK/gris/sans EOI decodent ;
arithmetique SOF9, lossless SOF3, hierarchique SOF5, precision
12/16 bits refuses detail 20 (marqueur/precision/ncomp/dims dans
detail+src), scan tronque detail 24, segment tronque detail 19,
signature detail 18. Resultat : 15/15.
Detail info+64 : sous-code (18 marqueur/EOI, 19 segment, 20 SOF/
precision, 21 dims/ncomp/sampling, 22 DQT/DHT, 23 SOS, 24 scan,
25 finition, 16 outCap, 17 workCap) | precision<<8 | ncomp<<16 |
marqueur SOF<<24 ; srcW/H poses des SOF.
