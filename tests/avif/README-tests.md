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

# Tests AVIF v49 (filter-intra + edge, fusion)

Verifier : python3 test_avif_v49.py [--quick] [--write-corpus]
Corpus combine FI+edge sans CDEF/deblock (18 generes + 8 stockes
corpus_fi_edge/) MAE=0 vs ffmpeg/dav1d, traces type6/type9,
CDEF/deblock exacts v50, negatif restoration refuse, corpus
reel 27 mesure via wrapper (7/27 decodes exacts v50), fuzz 500.
Rejouer aussi : test_filter_intra.py (319 blocs, corpus stocke
corpus_filter_intra/), test_avif_edge.py (22 cas, corpus_edge/,
helpers spec), test_avif3.py, test_avif2.py (masque sans bit
32768/128/512 : FI+edge+CDEF+deblock acceptes, delta_lf bit 131072).
Resultat 2026-12-25 : OK (voir RAPPORT-AVIF-V49.md).

# Tests AVIF v50 (deblock 7.14 + CDEF 7.15, fusion)

Verifier : python3 test_avif_v50.py [--quick]  (combine)
          python3 test_avif_cdef.py [--quick] [--write-corpus]
          python3 test_avif_deblock.py [--quick] [--write-corpus]
Combine libaom CDEF on + loopfilter-control=1 (12 generes) MAE=0
vs ffmpeg/dav1d, traces type10/11 CDEF + type12 bords deblock
(renumerote a la fusion), chirurgie LF sur fichier combine,
negatifs restoration/delta_lf refuses code 1, wrapper BGRA exact,
corpus reel 27 : 7/27 decodes exacts, 20 refuses propres
(real_800x8_420 refuse restoration sequence), fuzz 500.
CDEF seul : 21 generes + 8 stockes corpus_cdef/, helpers spec
7.15 (harness_cdef_helpers.asm). Deblock seul : 16 naturels +
chirurgies niveaux/sharpness 0-7/deltas (dont -64) + 9 stockes
corpus_deblock/, champs info asm vs ref (harness_info.asm).
Resultat 2026-12-25 : OK (voir RAPPORT-AVIF-V50.md).

# Tests AVIF v51 fusion (integre en v54 : chroma/profondeur +
# restoration/delta + tuiles/SB128/alpha/lossless)

Verifier : python3 test_avif_v51.py [--quick]        (croises)
          python3 test_avif_v51_chroma_depth.py [--quick]
          python3 test_avif_restoration.py [--quick] [--write-corpus]
          python3 test_avif_v51_tiles_alpha.py [--quick]
Harnais natif harness_avif3_v51.asm (en-tete 32 o, plans uint16
natifs) ; le harnais historique harness_avif3.asm reduit en octets
((v+arrondi)>>shift). MAE=0 contre ffmpeg/libdav1d au pix_fmt
natif. Croises : restoration x 422/444 x 8/10/12 bits,
restoration/delta_q/delta_lf x SB128 et x multi-tuiles,
tuiles/SB128 x chroma/profondeur, lossless x 422/444 x 10/12
bits et x tuiles/SB128, alpha corpus BGRA+alpha exact (la
generation alpha n'est pas emise par ce ffmpeg : cas generes
sautes documentes), negatifs GBR/SCT/grain, corpus reel 27 :
24/27 decodes exacts, 3 refuses (avis SCT, denoise grain, gbr),
fuzz sources croisees sans crash.
Resultat 2026-12-25 : OK (voir RAPPORT-AVIF-V51.md).
