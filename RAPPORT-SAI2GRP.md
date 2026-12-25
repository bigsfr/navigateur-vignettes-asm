# SAI2 (thum/jssf) + GRP (SZDD/BMP) — décodeurs maison, TGA vérifié

`sai2grp.inc` (1032 lignes), 100 % assembleur NASM Haswell, aucune
librairie, aucun appel Windows dans les décodeurs. ABI commune
`rcx=buf, rdx=len, r8d=thumbSize, r9=info` (`INF_*`), sortie BGRA,
retours 1 ok / 0 échec / 2 outCap / 3 workCap / 4 variante non
supportée. `main.asm` et la version n'ont pas été touchés : ce rapport
donne les points d'intégration.

À inclure après `decoders.inc`, `jpeg-perf-v42.inc`,
`jpeg-perf-v43.inc` et `bmpfix.inc` (dépendances :
`DecodeJpegNative`, `DecodeBmpRleNative`, `BudgetInit/BudgetCharge`).

## DecodeSai2Native — detail 78, INF_FMT='2'

- En-tête 64 o `SAI-CANVAS-TYPE0`, canvas u32 à +20/+24, N chunks
  u32 à +32, liste de chunks de 16 o à +64 (`asci4, id, offset, 0`).
  Fin d'un chunk = plus petit offset strictement supérieur, sinon
  fin de fichier.
- Chunk `thum` : `thumbW, thumbH, format`. Seul `jssf` est décodé ;
  `dpcm` (vignette lossless, ou composite `intg` en tuiles dpcm)
  retourne 4 (étape 3). Pas de `thum` : retour 4 (étape 2). Le
  composite plein format des calques n'est pas implémenté : la
  vignette embarquée est rendue, `srcW/srcH` = canvas,
  `outW/outH` = vignette éventuellement réduite par le dénominateur
  DCT du décodeur JPEG selon `thumbSize` (`INF_SCALE` = dénominateur).
- `jssf` : `u16 w, u16 h, u16 canaux` (1 gris ou 3 YCbCr 4:4:4,
  sinon retour 4 étape 4), quantifications JPEG 64 o (1 ou 2 tables,
  ordre zigzag tel que stocké, aucun octet nul), puis
  `ceil(h/8)` rangées de MCU préfixées par leur longueur u16 LE
  (flux entropique Huffman standard Annexe K, `FF00` inclus),
  bourrage nul final ≤ 16 o toléré (1 o dans le fichier de Jerome).
- Conversion en JPEG standard dans le work (SOI, DQT du fichier,
  SOF0 4:4:4, DHT standard, DRI = `ceil(w/8)`, SOS, rangées séparées
  par RSTn cycliques, EOI) puis `DecodeJpegNative` existant.
  Work : `[0, jpegWorkEst)` réservé au décodeur JPEG
  (`JPG_PLANES` + plans au dénominateur choisi), JPEG assemblé
  ensuite ; `INF_WORKSIZE` réduit pendant l'appel, restauré après.
- Bornes : canvas 1..262144/côté, N 1..4096, vignette 1..16384/côté
  et ≤ 64 Mpx, dimensions jssf = thum, lectures bornées par la fin
  du chunk. Budget : chunk/4 + 4096, plus celui du décodeur JPEG.
- Étapes `78 | étape<<8` : 1 signature/canvas, 2 liste/thum absent,
  3 en-tête thum/format, 4 jssf/canaux/quant/rangées, 5 capacités,
  6 décodeur JPEG (detail JPEG d'origine dans `INF_DIAG0`).

## DecodeGrpNative — detail 79, INF_FMT='Z'

- GRP = SZDD : en-tête 14 o (`SZDD`, `88 F0 27 33`, octet libre,
  `00`, taille décompressée u32 LE), flux LZSS anneau 4096 o
  initialisé à des espaces, curseur initial **4080** (4096−16, et
  non 4078 comme le LZSS Okumura des `.iaf`), drapeaux LSB d'abord,
  bit 1 = littéral, bit 0 = match 2 o
  (`pos = b0 | ((b1 & 0xF0) << 4)`, `longueur = (b1 & 0x0F) + 3`),
  copie octet par octet, recouvrements compris.
- Contenu décompressé obligatoirement BMP (`BM`, sinon retour 4
  étape 4), décodé par `DecodeBmpRleNative` existant (le
  `DecodeBmpNative` de la demande). Work : anneau @0, réserve
  palette @4096, BMP @8192 ; `INF_WORKSIZE` réduit à 8192 pendant
  l'appel, restauré après. `src = out` = dimensions du BMP,
  `INF_SCALE=1`, `INF_DIAG0` = taille décompressée,
  `INF_DIAG1` = taille du fichier.
- Bornes : décompressé 18..256 Mio, flux tronqué = échec étape 3.
  Budget : (décompressé + len)/4 + 4096, plus celui du décodeur BMP.
- Étapes `79 | étape<<8` : 1 signature/taille, 2 capacité work,
  3 LZSS tronqué, 4 contenu non-BMP, 5 décodeur BMP.

## TGA existant vérifié sur fresnelBasic.tga

Le décodeur TGA de `main.asm` (`DecodeTga`/`TgaPixel`, branche
`.tga` de `DecodeNative`) a été extrait tel quel par le test et
exécuté dans un cadre `DecodeNative` simulé (mêmes contrôles
d'en-tête que la branche) :

- `fresnelBasic.tga` : type 2, 512×1, 24 bpp, descripteur 0,
  aucun ID ni palette → rc 1, 512×1, SHA-256 BGRA
  `67fb8153d4c11f6f066d51f50f168aedeca53a22629c2a0728a8576688e0eed7`,
  identique à Pillow. Aucun correctif nécessaire pour ce fichier.
- Synthétiques : type 10 RLE, type 3 gris + retournement vertical
  (bit 5 = 0), type 2 32 bpp alpha conservé : exacts. Tronqué :
  échec propre.
- Limites constatées par lecture (non corrigées, hors périmètre) :
  types 1/9 (palette) et 11 (gris RLE) refusés par la branche ;
  16 bpp refusé ; palette présente avec un type 2/3/10 non sautée
  (offset données = 18 + idlen seulement, les pixels seraient lus
  dans la palette) ; 8 bpp toujours traité en gris ; bit 4 du
  descripteur (origine droite) et origines x/y ignorés.

## Preuves — tests/test_sai2grp.py (TOUS OK)

Harnais `tests/harness_sai2grp.asm` (modes `c`/`d`, suffixes
`o`/`w` capacités, mode bibliothèque guard PROT_NONE), assemblage
elf64 et win64, unité de traduction avec `sai1.inc` + `xcf.inc`
sans collision.

- Réel `NewCanvas1_0_vdb0.sai2` : canvas 2480×3508, vignette
  jssf 310×439 3 canaux (chunk thum 25476 o à l'offset 232,
  55 rangées MCU, 1 o de bourrage), rc 1, SHA-256 BGRA
  `e369b6be6044ec34adba42e3971d1c1b4b3257edd916c5e33f8564395e7b377b`
  (IDCT maison ; vs Pillow/libjpeg sur le JPEG assemblé :
  MAE 0,28, max 4). `thumbSize=128` : 155×220, échelle 2,
  SHA `eb9536a2…`. Rendu visuel cohérent (dessin lisible).
- Réels GRP, SHA-256 BGRA identiques à Pillow sur le BMP interne :
  `CARD04.GRP` 400×40 `2eb7806e…`, `S_YAN.GRP` 1728×400
  `f242cf8c…`, `YAN1.GRP` 64×176 `2f78b427…` (BMP 8 bpp).
- Synthétiques SAI2 couleur et gris 37×23 (JPEG Pillow 4:4:4 RST
  par rangée → jssf, canvas ≠ vignette, chunks hist/intg en plus) :
  MAE 0,64 / 0,15 vs Pillow. Refus : dpcm et sans-thum retour 4,
  canaux 2 retour 4, signature et rangées tronquées retour 0.
- Synthétiques GRP : encodeur SZDD littéral (BMP 24 bpp) et
  glouton à matchs (BMP 8 bpp 9270 → 2181 o) pixel-exacts ;
  non-BMP retour 4, tronqué/signature retour 0.
- Capacités : outCap/workCap retours 2/3 (detail bas 16/17),
  bornes exactes guard (pix/work exacts rc 1, −1 rc 2/3),
  budget = 1 → retour 0 detail bas 33, pour les deux décodeurs.
- Fuzz guard 120 troncatures/mutations (synthétiques, CARD04 réel,
  en-tête+thum du SAI2 réel) : aucun crash, aucune lecture hors
  bornes, rc ∈ {0,1,2,3,4}.

## Intégration restant à faire (parent, main.asm/version)

1. `%include "sai2grp.inc"` après `bmpfix.inc`.
2. Dispatch par signature : `SAI-CANVAS-TYPE0` → `DecodeSai2Native`,
   `SZDD\x88\xF0'3` → `DecodeGrpNative` (extension `.sai2` déjà
   reconnue dans formats.inc ; `.grp` absente de la table — la
   signature suffit, sinon ajouter l'extension change les compteurs
   formats/extensions).
3. Voies : ajouter les voies choisies à la liste retour 4 →
   raison 7 de `DecodeViaDecoder` (sinon dpcm/non-BMP comptés
   raison 3) ; libellés bilan detail 78/79 dans
   `szFmtBilanDetail9`.
4. Cache rendu à incrémenter (nouveaux pixels SAI2/GRP), version et
   log selon la convention en cours. Exe non exécuté sous Windows
   ici : à tester par Jerome sur ses fichiers.
