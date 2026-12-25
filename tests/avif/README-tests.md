# Tests parseur AVIF phase 1 (avif.inc)

Regenerer le corpus : python3 gen_corpus.py
(ffmpeg/libaom-av1 + Pillow cote build uniquement, rien dans le binaire ;
47 fichiers : encodes reels 1x1..1024x768, 420/422/444/mono/GBR,
8/10/12 bits, lossless, tuiles, alpha, avis + synthetiques conteneur/
OBU/bitstreams, manifest.json avec statuts et valeurs spot attendus.)

Verifier : python3 test_avif.py
Compile le harnais Linux (nasm -f elf64 + ld, meme avif.inc que le
binaire Windows), compare champ par champ a ref_avif.py (parseur
Python de reference independant) : statut, structure info, table des
tuiles, MiCol/MiRowStarts, extraction item primaire et alpha
byte-exacte. Puis 36 corruptions ciblees (refus propre, aucun crash)
et 300 fuzz deterministes (aucun crash, accord succes/echec).

Resultat 2026-12-23 : corpus 47/47, corruptions 36/36 (codes
identiques), fuzz 300 sans probleme.

# Tests tuile AVIF v48 (avif3.inc + av1_tables.inc + wrapper)

Verifier : python3 test_avif3.py [--quick]
Harnais Linux harness_avif3.asm (memes sources integrees que
main.asm) : corpus contraint MAE=0 contre ffmpeg/dav1d, variantes
generees smooth/CfL/angle-delta/mono jusqu'a 1024x768 MAE=0,
corpus phase1 0/47 decode (0/27 reels, refus propres), wrapper
DecodeAvifNative extrait de main.asm (BGRA exact, refus detail 72,
grow work/pix, budget 33), fuzz 300, assemblage win64.
Resultat 2026-12-25 : OK (voir RAPPORT-AVIF-V48.md).
