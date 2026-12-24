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

## Facebook progressifs v30 (log v29 details 0xC2030812 / 0xC2030818)
`python3 gen_jpeg_v30.py` puis `python3 test_jpeg_v30.py` (harnais
pleine resolution harness_full.c, MAE vs Pillow). 35 cas : Pillow/
libjpeg progressif 2048x1536 et 1511x2015 q85 420 optimize, APP0
JFIF/APP1 EXIF/APP2 ICC/APP13 FBMD/COM, restart 8 ; APP13/garbage/
APP13 tronque apres le dernier scan sans EOI et scan progressif
ulterieur tronque (dernier scan 50%, scan 5) -> finition partielle
rc=1 MAE 1,26-2,12 ; premier scan tronque et baseline tronque
refuses detail 24, EOI sans scan refuse detail 18 (0xC2030812) ;
scripts maison jpeg_enc_v30.py (libjpeg/dc_single/multi_refine/
spectral_split/ac_before_dc/moz_like, restart, 422/444/411/440,
751x1007) MAE 1,51-4,85. Resultat : 35/35. Regression v28 : 15/15.
