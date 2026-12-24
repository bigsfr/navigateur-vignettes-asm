# Tests decodeur WebP lossless (webp.inc)
Regenerer le corpus : python3 gen.py ; python3 gen_batch2.py
Compiler : nasm -f elf64 harness.asm -o harness.o && gcc -O2 harness.c harness.o -o harness
Verifier : pour chaque X.webp (hors b_lossy/b_anim), ./harness X.webp out.bgra && cmp out.bgra X.bgra
Resultat 2026-12-23 : 18 fichiers t* + 28 fichiers b_* pixel-exacts (diff 0),
b_lossy et b_anim refuses rc=0, 60 corruptions/tronctions sans crash.
ref.py : decodeur Python de reference (debug, non livre dans le navigateur).

Classification etendue post-v28 : `python3 gen_classif.py` (17 cas :
VP8, VP8X+ALPH+VP8, VP8X+VP8+EXIF, anime, VP8X+VP8L, ALPH/EXIF/VP8/
ANMF tronques, garbage apres RIFF, ICCP tronque avant image detail 29,
EXIF tronque apres VP8L decode) puis `python3 test_classif.py`
(rc, raison simulee des deux voies navigateur, detail, src canvas).
Resultat : 17/17. Detail info+64 : sous-code (16 outCap, 17 workCap,
27 sans decodeur, 28 conteneur, 29 chunk tronque, 30 VP8L en-tete,
31 VP8L decode) | code chunk<<8 | flags VP8X<<16 | masque vu<<24.

## Classification v30 (log v29 ajimg detail 0x0838031D)
ICCP tronque avant chunk image -> retour 4 sans decodeur (raison=7,
detail 29 conserve), chunk inconnu tronque -> retour 0 (raison=3).
`python3 gen_classif.py` puis `python3 test_classif.py` : 19/19,
dont ajimg_iccp_trunc_2048.webp detail=137888541 exact du log,
rc=4 raison=7 src=2048x2048, et unknown_trunc_2048.webp rc=0
raison=3 meme detail. Regression lossless regeneree en /tmp :
44/44 pixel-exacts, b_lossy/b_anim rc=4 (gen.py s'arrete a t13_wide
16384 px, ValueError Pillow preexistante, cas suivants non generes).
