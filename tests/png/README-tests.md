# Tests décodeur PNG (decoders.inc) — v27

Régénérer le corpus : `python3 gen_png.py` (96 fichiers, ~143 Mio avec
les captures 4K bruit ; non inclus dans le zip sources, régénérable).
Vérifier : `python3 test_png.py` — compile le harnais Linux (même
`decoders.inc` que le binaire Windows), compare pixel par pixel à
Pillow (BGRA, diff=0).

Corpus : palette 1/2/4/8 (+tRNS), gris 1/2/4/8/16 (+tRNS), gris+alpha
8/16, RGB/RGBA 8/16 (+tRNS), entrelacé Adam7 tous types, APNG,
filtres 0-4 et mixtes, ancillary (gAMA/cHRM/sRGB/iCCP/pHYs/tEXt/zTXt/
iTXt/tIME/bKGD/sBIT), zlib stored/fixed/RLE/filtered/niveaux 0-9/
fenêtres 9-15 bits/Z_SYNC_FLUSH, IDAT 1 octet/7 octets+ vides/
64 Kio/impairs, IDAT vide premier/dernier/intercalé, ancillary entre
IDAT, captures 1366×768 à 3840×2160 RGB/RGBA, bords 1×1/1×N/N×1/
8192×16.

Résultat 2026-12-24 : 95/96 pixel-exacts, 1 sémantique (tRNS gris
ignoré par le décodeur, alpha=255, RGB exact). Bug corrigé en v27 :
IDAT vide intercalé rejeté. Détail diagnostic info+64 : sous-code |
profondeur<<8 | type<<16 | entrelacé<<24 (1=chunks 2=IHDR/IDAT absent
3=zlib 4=inflate 5=filtre 6=EOF-IDAT 7=huffman).

## Captures post-v28 (capacites reelles)
`python3 gen_captures_v28.py` puis `python3 test_captures_v28.py` :
captures RGBA type 6 1920x1080/2560x1440/3840x2160 (ancillary
sRGB/gAMA/pHYs/iTXt/tEXt, iCCP ~600 Kio, PLTE suggere, IDAT multiples
64 Kio/8 Kio/impairs/vide), scroll 800x20000 et 20000x800, region
800x600, cas limites pre-IDAT. Harnais `harness_caps.c` reproduit
DecodeViaDecoder : pixCap init 4 Mio, workCap 16 Mio, GrowBuffer
arrondi Mio, max 4 essais. Resultat : 26/26, pixel-exact Pillow pour
les valides (1920/2560 en 2 essais, 3840/scroll en 3).
Detail info+64 : sous-code distinct par point d'echec (1 signature,
2 chunk pre-IDAT tronque, 3 IEND sans IDAT, 4 IHDR court, 5 dims
zero, 6 dim>65535, 7 >64Mpx, 8 entrelace, 9 type, 10 profondeur,
11 zlib, 12 inflate, 13 filtre, 14 EOF IDAT, 15 huffman, 16 outCap,
17 workCap) | profondeur<<8 | type<<16 | entrelace<<24 ; srcW/H
poses des IHDR.

## Captures v30 (log v29 detail 0x00060802)
`python3 gen_captures_v30.py` puis `python3 test_captures_v30.py` :
captures 1920x1050 RGBA8 type Snipping/WIC (pHYs, gAMA/cHRM/sRGB/
iTXt/iTXt compresse/tEXt, PLTE/tRNS sur RGBA), flux zlib sync-flush
sans bloc final/Adler (+ tEXt tronque apres IDAT, sans IEND),
longueur ancillary surestimee/hors fichier avant IDAT et entre IDAT
(IDAT intact derriere, retrouve par CRC32 exact). Resultat :
11/11, pixel-exact contre l'image d'origine pour les 9 cas decodes,
negatifs sans IDAT recuperable refuses detail 2/3. Corpus PNG
96 : 95 pixel-exacts + 1 semantique tRNS, captures v28 : 26/26.

## Budget dur par fichier (log v30, workers bloques 46 s+)
`python3 test_budget_png.py` (15 cas, harnais `harness_guard.c` mode
guard = fichier colle a une page PROT_NONE, timeout 5 s/cas) et
`python3 fuzz_png.py [n]` (defaut 1200, graine fixe, timeout 2 s/cas,
mutations ancillary/IDAT/zlib/tronctions). Causes prouvees avant
correctif : scan de recuperation quadratique sur faux candidats IDAT
repetes (CRC32 bit a bit par candidat : motif 32 Kio 3,4 s, 64 Kio
11,4 s, 128 Kio >30 s), blocs inflate vides fixes/dynamiques repetes
(HuffBuild par bloc : 1,6 M blocs fixes vides dans 2 Mio = 22,5 s),
longueur IDAT surdeclaree lue hors fichier par les refills rapides
(SIGSEGV en mode guard, blocs stored vides sur le residu du buffer).
Correctifs decoders.inc : longueur IDAT bornee au fichier, CRC32 par
table, compteurs decrements — blocs inflate <= 8192+min(brut>>12,
24576), symboles <= brut+blocs+4096, recuperation <= min(8*taille
fichier+4 Mio, 256 Mio) unites (position scannee 4, octet CRC 1,
table 4096, transition de chunk 16). Depassement = rc 0 detail
sous-code 32 (contexte PNG conserve), jamais de defiltrage de
tolerance apres depassement. Resultat : budget 15/15, fuzz 2000 cas
0 blocage/crash (max 0,157 s/cas, 267 detail 32), corpus 96 et
captures 26/26 + 11/11 maintenus.
