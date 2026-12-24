# PLAN JP2 / JXL — aucun décodeur, reconnaissance + placeholder seulement

État au 2026-12-24 (v42 formats3) : **aucun décodeur JP2 ni JXL n'est
implémenté**, et aucun n'est ajouté à `anieps.inc`. Ce plan donne les
signatures exactes à reconnaître côté dispatch (`main.asm`, non modifié
ici), le retour/detail proposés, et une estimation honnête du chantier
si Jerome veut un jour les pixels. Corpus : `sample.jp2` (6 815 o,
320×200 RGB selon PIL/OpenJPEG), `sample1.jp2` (670 265 o, 2717×3701),
`sample.jxl` (3 635 o, codestream nu, PIL ne sait pas l'ouvrir ici).

## Signatures exactes à reconnaître côté dispatch

### JP2 (JPEG 2000 Part 1, conteneur ISOBMFF)

Signature box, 12 octets, au tout début du fichier :

```
00 00 00 0C 6A 50 20 20 0D 0A 87 0A     (longueur 12, type "jP  ")
```

Suivie normalement d'une box `ftyp` (vérifier, ne pas exiger l'offset
exact au-delà de la signature) :

```
00 00 00 14 66 74 79 70 6A 70 32 20 ...  (ftyp, major brand "jp2 ")
```

Brands voisins à classer pareil (placeholder, pas décodeur) : `jpx `
(JPEG 2000 Part 2), `jpm ` (Part 6). Codestream brut `.j2k`/`.jpc`
sans conteneur : `FF 4F FF 51` (SOC + SIZ) en tête — à reconnaître
aussi si l'extension suit, sinon un JPEG classique ne commence jamais
par `FF 4F`.

Proposition dispatch : signature JP2 (ou `FF 4F FF 51`) → retour 4
(sans décodeur, placeholder raison 7 côté main), detail 70.
Contexte proposé : `70 | (largeur<<8)` non, garder simple : detail 70
nu, ou `70 | (1<<8)` si codestream brut. Dimensions : lisibles dans la
box `ihdr` du `jp2h` (hauteur/largeur BE 32 bits) si on veut remplir
srcW/srcH du log sans décodeur — optionnel, ~40 lignes.

### JXL (JPEG XL)

Deux formes :

```
FF 0A                                    codestream nu (sample.jxl)
00 00 00 0C 4A 58 4C 20 0D 0A 87 0A     conteneur ISOBMFF ("JXL ")
00 00 00 14 66 74 79 70 6A 78 6C 20 ...  (ftyp, major brand "jxl ")
```

Attention : `FF 0A` seul est court — n'accepter le codestream nu que
si l'extension est `.jxl` (ou après échec des autres signatures),
sinon risque de faux positif sur un binaire quelconque commençant par
ces deux octets. La forme conteneur (12 octets) est sans ambiguïté.

Proposition dispatch : signature JXL → retour 4, detail 71.
Contexte proposé : `71 | (1<<8)` si conteneur, detail 71 nu si
codestream.

### Intégration main (à faire par le propriétaire de main.asm)

1. Tester les signatures ci-dessus dans la cascade signature de
   `DecodeNativeAll` (avant le scan SVG, après AVIF/ftyp : la forme
   conteneur JXL/JP2 n'a pas de `ftyp` en tête, elle commence par la
   signature box, donc pas de conflit avec le test `ftyp` à +4 —
   vérifier quand même : octets +4..+7 valent `6A 50 20 20` /
   `4A 58 4C 20`, pas `66 74 79 70`).
2. Retour 4 → placeholder raison 7, comme WebP animé/AVIF.
3. **Bilan detail** : le bilan actuel plafonne à 47
   (`cmp eax,47 / jbe` dans main.asm) ; detail 70 et 71 seraient
   comptés en detail 0 si on ne l'étend pas. Étendre le tableau de
   bilan et les lignes de log `detail 64-71` en même temps.
4. Extensions `jp2`, `j2k`, `jpx`, `jxl` dans formats.inc si absentes
   (reconnaissance seule, route placeholder).

## Estimation honnête du chantier décodeur

Références de taille : le décodeur JPEG maison + perf v42 fait
plusieurs milliers de lignes ; VP8 maison aussi. JP2 et JXL sont
chacun **plus gros que JPEG baseline** et sans raccourci « aperçu »
(comme l'EPS/TIFF) : il faut le vrai codec.

### JP2 / JPEG 2000 — estimation 5 000 à 7 000 lignes ASM

| Étage | Lignes estimées |
|---|---|
| Boxes JP2 (ftyp/jp2h/ihdr/colr, jp2c) | ~400 |
| Codestream : marqueurs SOC/SIZ/COD/QCD/SOT/SOD, tuiles | ~600 |
| Tier-2 : parsing des paquets, couches, progressions | ~800 |
| Décodeur arithmétique MQ | ~400 |
| Tier-1 EBCOT : bit-planes, contextes, passes SPP/MRP/CUP | 1 500–2 500 |
| DWT inverse 5/3 (lossless) et 9/7 (lossy, flottant/fixe) | ~800 |
| MCT (RCT/ICT), quantification inverse, clamp, BGRA | ~300 |
| Résolutions réduites (vignette sans tout décoder), budget, fuzz | ~600 |

Points durs : EBCOT est le cœur (contextes dépendants des voisins,
états de signification) ; la 9/7 exige une arithmétique soignée pour
rester proche d'OpenJPEG ; les progressions (LRCP/RLCP/…) et les
tuiles multiplient les cas. Un sous-ensemble « lossless 5/3, une
tuile, une couche » réduirait à ~3 500 lignes mais ne décoderait ni
`sample1.jp2` (à vérifier : probablement lossy) ni la plupart des
fichiers réels. Validation : PIL/OpenJPEG présent ici comme oracle
pixel (lossless exact, lossy à tolérance ±1).

### JXL / JPEG XL — estimation 8 000 à 12 000 lignes ASM

| Étage | Lignes estimées |
|---|---|
| Conteneur ISOBMFF + codestream headers (SizeHeader, ImageMetadata, FrameHeader, TOC, groupes) | ~800 |
| Entropie : ANS (alias tables, rANS) + Huffman, contextes, LZ77 hybride | ~1 200 |
| Modular : MA tree, prédicteurs, squeeze, palettes, RCT | ~2 000 |
| VarDCT : DCT 2×2..32×32, déquantification, chroma-from-luma, blocs adaptatifs | ~3 000 |
| Filtres : Gaborish, EPF (edge-preserving), restauration | ~800 |
| Couleur XYB → linéaire → sRGB, ICC, alpha/extra channels | ~600 |
| Budget, fuzz, harnais, oracle | ~600 |

Points durs : deux codecs en un (Modular **et** VarDCT, un fichier
réel peut mélanger) ; l'entropie ANS/contextes est partout ; pas
d'oracle local ici (PIL ne lit pas le JXL de Jerome, pas de `djxl`
installé) — il faudrait d'abord un oracle de référence avant
d'écrire une ligne. C'est le plus gros chantier des deux, et de loin.

## Recommandation

1. **Maintenant** : reconnaissance signature + retour 4, detail 70
   (JP2) / 71 (JXL), bilan étendu. Placeholder propre et journalisé,
   comme AVIF phase 1.
2. **Si un décodeur est voulu un jour** : JP2 d'abord (oracle
   OpenJPEG disponible, sous-ensemble lossless testable), par étapes
   prouvées : boxes+ihdr (dims) → MQ+EBCOT sur tuile unique lossless
   → DWT 5/3 → 9/7 → tuiles/progressions. Chaque étape pixel-prouvée
   contre PIL avant la suivante.
3. JXL seulement avec un oracle installé et en acceptant un chantier
   de plusieurs semaines d'itérations ; sinon placeholder définitif.
