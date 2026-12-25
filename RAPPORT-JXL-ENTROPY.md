# Rapport chantier JXL A — headers + entropie (v55, non intégré)

Date : 2026-12-25. Périmètre strict : `jxl_entropy.inc` (nouveau),
`tests/jxl/test_entropy.py`, `tests/jxl/harness_jxl_entropy.asm/.c`,
`tests/jxl/corpus_entropy/` (10 fichiers, 52 Kio), ce rapport.
**`main.asm` et les autres `.inc` n'ont pas été touchés** : rien n'est
intégré au dispatch. 100 % NASM x86-64 Haswell (scalaire), aucune
librairie dans le code livré, aucun code tiers copié ; syntaxe
réimplémentée depuis la spécification JPEG XL / connaissance du
format. ffmpeg/libjxl uniquement comme encodeur de corpus et oracle
de test (`ffprobe`).

## Livré

### `jxl_entropy.inc` (5165 lignes, 118 Kio)

API Win64 documentée en tête du fichier (structures `JxlEState`
256 o, `JxlEInfo` 1024 o, `JxlEEntropyCode` 512 o, `JxlECluster`
64 o, offsets définis, labels préfixés `JxlE`, état passé en mémoire,
work buffer et fenêtre LZ77 fournis par l'appelant, aucune allocation
système, lectures bornées par la longueur d'entrée, codes de retour
0 OK / 1 EOF / 2 INVALID / 3 UNSUPPORTED / 4 WORK / 5 RANGE /
6 STATE / 7 FINAL_STATE) :

- **Bit reader LSB-first** borné (fast path qword sans lecture hors
  buffer, slow path bit à bit en fin de buffer), `U32` (distributions),
  `U64`, `Enum`, `F16` (infini/NaN refusés), alignement avec padding
  zéro vérifié, extensions (masque + saut borné), noms bornés.
- **Localisation codestream** : nu `FF 0A` ou conteneur ISOBMFF avec
  une box `jxlc` contiguë (signature, `ftyp` major `jxl `, tailles
  32/64 bits validées). Les suites `jxlp` sont refusées proprement
  (code 3) : le conteneur complet relève de `jxl_container.inc`
  (chantier D), qui reste la référence pour l'intégration.
- **SizeHeader** (small, distributions, ratios 1:1 à 2:1, largeur
  dérivée en floor), **ImageMetadata** complète : extra_fields,
  orientation, taille intrinsèque, preview (dimensions lues, frame
  preview **refusée** UNSUPPORTED), animation (tps, loops, timecodes),
  bit depth entier/flottant, extra channels (≤ 16 stockés, alpha,
  spot 4×F16, CFA, dim_shift, noms), `xyb_encoded`, colour encoding
  (sRGB par défaut, grey, XYB, white point/primaires custom parsés et
  signalés `colour_custom`, gamma, transfer functions, intent),
  **tone mapping non défaut refusé** (UNSUPPORTED après parsing,
  champs stockés), **ICC refusé** (UNSUPPORTED, bitpos au début du
  flux ICC), extensions.
- **CustomTransformData** : défaut, opsin custom (16 F16 consommés),
  custom weights mask (15/55/210 F16 consommés), signalés dans info.
- **FrameHeader** : all_default, frame_type (regular/LF/
  reference-only/skip-progressive), encoding VarDCT/modular, flags
  U64 validés (bits inconnus refusés), do_YCbCr + chroma subsampling,
  upsampling + ec_upsampling, group_size_shift, x/b_qm_scale, passes
  (num_passes/num_ds/shift/downsample/last_pass bornés), lf_level,
  crop (x0/y0 signés unpack, taille), blending + ec_blending (mode,
  alpha_channel, clamp, source), duration/timecode animation,
  is_last, save_as_reference, save_before_ct (reference-only ou
  save_ref ≠ 0 — condition confirmée sur fichier animation réel),
  nom, restoration filter (gab/custom, epf iters/sharp/weight/sigma
  custom, sigma modular), extensions.
- **TOC** : groupes/LF groups calculés (group_dim 256 VarDCT,
  128<<shift modular, dims codées = ceil(frame/upsampling)), nombre
  d'entrées (1 si groupe+pass uniques, sinon 1+LF+1+passes×groupes),
  tailles U32 (zéro accepté), padding zéro vérifié, somme validée
  ≤ octets restants, **permutation Lehmer entropy-coded** décodée
  (contextes ceil_log2, `JxlE_ApplyPermutation` exposé).
- **Entropie** : HybridUint (config lue/validée, décodage borné),
  context map / clustering (simple bits_per_entry, entropy-coded
  récursif borné profondeur 4 avec LZ77 imbriqué interdit si
  contextes ≤ 2, inverse MTF, vérification chaque cluster utilisé,
  ≤ 8192 contextes, ≤ 256 clusters), distributions ANS (simple
  1/2 symboles, flat, générale shift + log-counts prefix fixe + RLE
  13 + omit + pop_precision), **tables alias** (`JxlE_BuildAlias`
  exposé, propriété vérifiée), **rANS** (état initial 32 bits sauf
  clusters tous dégénérés, renormalisation 16 bits, état final
  0x130000 vérifié par `JxlE_EntropyFinish`), **Huffman/prefix code**
  (alphabet VarLenUint16+1 ≤ 32768, code simple 1–4 symboles dont
  variantes 4 symboles, code complexe hskip + code des longueurs +
  repeats 16/17 à sémantique cumulative, Kraft validé, décodage
  canonique bit à bit), **LZ77 hybride** (min_symbol/min_length/
  length config, copie valeur par valeur, fenêtre circulaire
  fournie, distance plain `code+1` si multiplicateur 0, distances
  spéciales 120 entrées si multiplicateur ≠ 0, distance bornée par
  valeurs produites et capacité fenêtre, longueur copie ≤ 2^24).

## Preuves

`python3 tests/jxl/test_entropy.py` : **65 PASS, 0 FAIL, ~3,6 s**
(machine de test du 2026-12-25). Référence Python indépendante dans
le fichier de test : bit writer, encodeurs U32/U64/Enum, HybridUint,
distributions ANS (simple/flat/générale shift 13), alias + reverse
map, encodeur rANS inverse (état final 0x130000), encodeurs Huffman
simple/complexe, context map simple/entropy/MTF, LZ77 plain/spécial,
permutation Lehmer, headers synthétiques complets.

- **Alias** : log_alpha 5–8, entrées ASM == référence Python, et
  propriété (chaque symbole exactement freq fois, offsets 0..freq-1).
- **Permutation** : n = 1, 2, 5, 15, 64, ASM == Lehmer Python.
- **ANS/HybridUint** : distributions générale/simple/dégénérée/flat,
  configs (0,0,0) à (7,3,2), grandes valeurs, valeurs décodées ==
  référence et état final exact dans tous les cas.
- **Context map** : simple 4 contextes/2 clusters, entropy-coded et
  MTF 16 contextes/3 clusters.
- **Huffman** : simple 2/3/4a/4b symboles, alphabet 1, complexe avec
  repeats 16/17, complexe hskip=2.
- **LZ77** : plain (copies distance 1..27, chevauchantes), distances
  spéciales multiplicateur 8 ((0,1),(1,0),(1,1),(-1,1),(0,2)),
  LZ77+Huffman.
- **Headers synthétiques** : VarDCT, modular, grey, alpha, animation
  (duration), crop signé, nom de frame, frame all_default, passes=2
  (TOC 5 entrées), spot colour + restauration custom, refus tone
  mapping / ICC / preview / conteneur `jxlp`, TOC permuté
  entropy-coded (permutation et tailles exactes), conteneur ISOBMFF
  `jxlc` synthétique.
- **Corpus réel ffmpeg/libjxl** (`tests/jxl/corpus_entropy/`,
  régénération fraîche aussi testée si ffmpeg présent) :
  modular lossless, VarDCT lossy, modular lossy XYB, grey 37×23,
  alpha, 320×240 multi-groupes (TOC 5 entrées), modular effort 5
  multi-frames (frame reference-only 9×8 puis frame régulière,
  TOC exact jusqu'à EOF), conteneur ISOBMFF réel 16-bit
  (`rgb16mod.jxl`, boxes signature/ftyp/jxll/jxlc), 8×8.
  Dimensions et mode (encoding, xyb, extra channels) comparés à
  `ffprobe` et aux valeurs attendues ; fin des sections de la
  dernière frame == fin du codestream dans tous les cas.
- **Section réelle** : l'entropy header d'une vraie section modular
  (`rgbmod.jxl`, après le bit initial de section, 4 contextes
  supposés) se parse en LZ77 min_symbol 4096, 2 clusters,
  log_alpha 7, context map [0,1,0,0,0]. C'est un parsing plausible,
  **pas** une preuve de décodage de tokens réels (voir limites).
- **Fuzz guard-page** : harness C avec entrée et work collés à des
  pages `PROT_NONE` ; 300 mutations headers + 300 mutations entropie
  (graines déterministes) + 160 truncations systématiques : aucun
  crash, aucun timeout, retours bornés.
- **Win64** : `nasm -f win64` du harness incluant uniquement
  `jxl_entropy.inc` réussit.
- **Mesures** : décodage synthétique 200 000 valeurs via harness
  (processus + impression des valeurs inclus, donc borne inférieure) :
  ANS ~51 ms (~3,9 M valeurs/s), Huffman ~28 ms (~7,1 M valeurs/s).
  Scalaire, non optimisé SIMD ; suffisant pour headers/entropie,
  à re-mesurer si intégré à un décodeur pixel.

## Limites honnêtes (non prouvé / non fait)

- **Pas de décodage pixel**, pas de modular (MA tree, prédicteurs,
  squeeze) ni de VarDCT (quantification, DCT, chroma-from-luma) :
  ce chantier s'arrête aux headers, au TOC et au flux de symboles.
- **Tokens réels non prouvés bout en bout** : aucun flux ANS/Huffman
  d'un fichier libjxl réel n'a été décodé jusqu'à l'état final
  0x130000 avec un nombre de tokens connu indépendamment. La preuve
  entropie est synthétique ASM contre référence Python indépendante,
  plus le parsing d'entropy header réel ci-dessus. L'affectation des
  contextes modular/VarDCT relève des chantiers pixel.
- **Permutation TOC réelle non prouvée** : aucun fichier du corpus
  ffmpeg ne l'émet ; prouvée en synthétique seulement. Le nombre de
  valeurs Lehmer codées (entries-1, dernière implicite 0) et
  l'affectation des contextes ceil_log2 sont l'hypothèse retenue.
- **Distances spéciales LZ77** : table de 120 paires réimplémentée ;
  seules les 10 premières entrées sont exercées par les tests
  synthétiques, la fin de table (entrées ~110-119) n'est pas
  confirmée sur fichier réel. Distance plain prouvée.
- **Huffman réel non prouvé** : libjxl émet de l'ANS dans le corpus ;
  Huffman prouvé en synthétique (simple + complexe + repeats).
- **Refus assumés** : ICC entropy-coded, preview frame, tone mapping
  non défaut, suites `jxlp` (chantier D), extra channels > 16,
  contextes > 8192, entrées TOC > 65536, dimensions > 2^30.
  Colour encoding custom (white point/primaires/gamma) parsé et
  signalé mais non appliqué ; opsin/weights custom parsés/sautés,
  non appliqués ; flags patches/splines/noise/use_lf parsés, le
  contenu correspondant n'est pas décodé ici.
- **Animation réelle complète non couverte** : ffmpeg n'a produit
  qu'une première frame animée (duration/tps parsés) ; la boucle
  multi-frames est prouvée sur modular effort 5 et en synthétique.
- Restauration custom, spot colour, passes multiples : prouvés en
  synthétique, non exercés par le corpus réel.
- Le work buffer doit être dimensionné par l'appelant (recommandé
  ≥ 1 Mio ; alphabet prefix 32768 et tables alias 256×16 o par
  cluster consomment le plus). `JXLE_WORK` si insuffisant, jamais
  de débordement.

## Intégration (à décider, non faite)

Brancher `JxlE_FindCodestream` ou, mieux, le conteneur du chantier D,
puis `ParseCodestreamHeader` → boucle `ParseFrameHeader`/`ParseTOC`
en sautant les sections, et `ReadEntropyHeader`/`EntropyInitDecoder`/
`DecodeValue` par section avec les contextes des chantiers modular /
VarDCT. Vérifier avant intégration : permutation TOC et distances
spéciales sur un fichier réel qui les exerce, et un flux de tokens
réel complet jusqu'à l'état final.
