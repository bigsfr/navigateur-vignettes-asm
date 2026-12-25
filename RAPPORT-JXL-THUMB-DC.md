# Aperçu JPEG XL VarDCT DC réduit — candidat expérimental

Base exacte : PR #11 `1ddea390403bf17ff023a39c5e66ab8914b5d217`.
La base `main` et la tête PR #11 ont été vérifiées en lecture. Aucun push,
merge, installation ou accès PC pour cette étape.

## Résultat

Un aperçu approximatif de sources 4K sans raster plein : en-tête, permutation
TOC logique/physique (Lehmer, Huffman, LZ77 et bornes), groupes DC indexés,
réassemblage de la grille 1/8, déquantification, lissage DC global, XYB→BGRA
SDR puis redimensionnement d'aire entier exact. Tout ce chemin est NASM x64,
compatible Haswell AVX2/FMA3 ; aucune bibliothèque externe dans l'application.
Une image 3840×2160 emploie une grille 480×270, puis 80×45, 160×90, 256×144.

**Ce n'est pas le décodage complet.** Les fréquences AC n'étant pas lues,
leur intégrité n'est pas vérifiée et les détails intrabloc / filtres pleine
résolution ne sont pas reconstruits. Ne pas présenter ces pixels comme un
rendu exact. Le build normal (sans option) ne change pas de comportement.
L'option `JXL_DC_PREVIEW_EXPERIMENT` est désactivée par défaut ; elle donne
le titre `v56-DC-preview`, un cache distinct (54) et un diagnostic `JXLD`
(`INF_DIAG1=0x4a584c44`), `INF_DETAIL=71|(80<<8)`. Le vrai wrapper
`DecodeJxlNative` demande 32 Mio de scratch au lieu du raster plein ;
les dimensions source et résultat sont conservées séparément. N'a pas
été exécuté dans la GUI Windows ; titre/diagnostic/cache seulement vérifiés
par le code et l'assemblage Win64. Aucun EXE Windows livré.
Les aperçus JXLD sont explicitement exclus de `CacheStore`. Le cache
disque ne stocke donc pas un aperçu comme rendu final. La concurrence du
zoom reste à traiter : CacheKey, CacheStore et MakeThumb lisent thumbSize
global indépendamment. Il faudra figer la taille/génération, tester le zoom
et la réouverture sur fixture avant une intégration normale.

## Qualité mesurée

Quatre encodages fictifs originaux 3840×2160, cjxl 0.11.1, effort 7,
distance 4 ou 8, EPF1. Comparaison vs FFmpeg/libjxl pleine résolution puis
`scale=...:flags=area`. MAE en niveaux 8 bits, erreur max, PSNR dB :

| Motif | Distance | 80×45 | 160×90 | 256×144 |
|---|---:|---|---|---|
| Gradients + motif | 4 | 0,222 / 2 / 54,59 | 0,267 / 4 / 53,08 | 0,692 / 15 / 43,66 |
| Gradients + motif | 8 | 0,208 / 2 / 54,81 | 0,274 / 4 / 52,89 | 0,730 / 17 / 43,61 |
| Contrastes + détails fins | 4 | 6,195 / 20 / 30,82 | 6,607 / 30 / 30,04 | 6,974 / 56 / 29,03 |
| Contrastes + détails fins | 8 | 5,337 / 23 / 32,21 | 5,842 / 31 / 31,03 | 6,209 / 50 / 30,06 |

Test supplémentaire 1920×1080 (texte et diagonales), sans patches/bruit :
160×90 MAE 5,050 / max57 / PSNR28,69 dB à d4 ; MAE5,048 / max57 /
PSNR28,73 dB à d8. Temps natif 9,8–16,9 ms. 256×144 explicitement refusée
car la grille DC 240×135 serait agrandie. Les encodages par défaut avec
flags supplémentaires ont été refusés avant le décodage DC.

Le motif fin montre une perte visible possible : le résultat ne satisfait
pas une exigence de qualité universelle. D'où l'option expérimentale,
non activée dans le build standard. Quatre autres encodages 4K d'essai
(effort 3, distances 1/4/8 ; effort 7, distance 1) refusent l'état ANS DC.

Benchmark cloud, 5 répétitions alternées (processus inclus, gradient d4,
256×144), mesure par `wait4`, non un benchmark Haswell :

- Aperçu DC : médiane 61,05 ms (53,83..67,41), RSS maximale médiane
  11 520 KiB (11,25 Mio), scratch virtuel borné 32 Mio.
- FFmpeg/libjxl complet + resize : médiane 262,26 ms (235,20..407,92),
  RSS maximale médiane 104 228 KiB (101,79 Mio).
- Environ 4,3× plus rapide et 9× moins de RSS dans ce seul test. Le
  processus FFmpeg et ses bibliothèques sont inclus ; ni vitesse UI ni
  vitesse du PC de Jérôme n'en sont déduites.

## Contrôles

- 12 comparaisons pixel/qualité, 4 capacités, 80 troncatures/modifications
  avec pages de garde et sentinelles : 16 aperçus (les modifications AC
  ne sont pas vérifiées), aucun crash et aucune écriture de pixel au refus.
- Point d'entrée réel `DecodeJxlNative` : 3 tailles × 3 capacités,
  diagnostic JXLD, besoin 32 Mio, petit fichier PR11 inchangé.
- Régression PR11 : 13/30 VarDCT exacts à ±1, 17 refus; fichier privé
  320×200 MAE 0,213042, max1, 12 conteneurs/capacités, 4 capacités natives,
  160 contrôles de troncatures/modifications, Modular 8 bits 10/10 identiques
  dont 5 pixel-exacts. Aucun changement de jxl_modular.inc et aucun test
  ni extension du chantier distinct Modular 10/12 bits.
- NASM Win64 de main.asm et des harnais : réussi dans le cloud. Pas de
  lancement de la GUI, pas de test du cache disque réel ni du PC.

## Raffinement AC : prérequis établis, résultat non livré

Lecture des métadonnées AC indexées des quatre groupes DC : gradient
(34 080 stratégies) et contraste d8 (17 773 stratégies) réussie, avec fin
exacte de section à 0..7 bits de padding nul. Le gradient a 135 groupes
AC, 14 contextes, 2 bins QF, 1 ensemble d'histogrammes et 56 clusters ;
les permutations AC sont lues jusqu'au bit 15 056 (exact). Le contraste d8
échoue au décodage de la carte de contextes (état final entropy), sans
pixels AC. Le contraste d4 refuse aussi les métadonnées AC. Plusieurs
stratégies DCT4/AFV (1, 3, 4, 14..17) sont présentes et ne sont pas
implémentées dans PR11. `JXL_AC_PERM_EXPERIMENT` reste distinct et réservé
au banc de syntaxe `refinement_probe`, pas au build DC. Aucun faux rendu
AC. Prochain travail : cartes de contextes imbriquées correctes, stratégies
non couvertes, déquantification et IDCT à résolution de vignette avec halo
filtrage, puis qualité systématiquement comparée sur détails fins.

## Reproduction

Linux, NASM/cc/gcc, cjxl 0.11.1, FFmpeg avec libjxl, Python NumPy :

```
python3 tests/jxl/thumb_dc/test_dc_preview.py
# Facultatif : --text1080 (Pillow + DejaVu Sans)
python3 tests/jxl/thumb_dc/test_wrapper.py
python3 tests/jxl/native_vardct/test_end_to_end.py --sample /chemin/prive/sample.jxl
nasm -DJXL_DC_PREVIEW_EXPERIMENT -f win64 -I./ main.asm -o navigateur-dc-preview.obj
```

Les deux nouveaux scripts peuvent recevoir `--sample` pour vérifier
facultativement l'absence de changement du petit fichier PR11. Aucun
original ni dérivé privé, ni fichier de pixels, objet ou binaire dans
l'archive. Le patch est relatif à la tête PR #11, pas à main courant.

## Périmètre borné

8-bit RGB XYB sans alpha, image fixe régulière, une passe, dimensions multiples
  de 8, max 8192 par axe et 16 Mpx, 2..1024 groupes AC, 1..16 groupes DC,
maximum source >= 8 × taille cible (80..256), codestream <=16 Mio, préfixes
et entropie pris en charge seulement. Entrée wrapper contiguë nu/jxlc ;
jxlp segmenté, petits fichiers, images plus petites que le rapport 8× ou
autres variantes restent sur PR11/son refus. Le chemin optionnel exige
5 Mio de scratch initial (navigateur en fournit 16 Mio, puis demande 32 Mio).
