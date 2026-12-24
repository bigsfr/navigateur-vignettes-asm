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
