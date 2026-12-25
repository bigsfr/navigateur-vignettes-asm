# RAPPORT JXL VarDCT (chantier C) — reconstruction XYB → BGRA

Date : 2026-12-25. Fichiers écrits par ce chantier, et eux seuls :
`jxl_vardct.inc` (nouveau, 2 171 lignes), `tests/jxl/test_vardct.py`,
`tests/jxl/corpus_vardct/` (4 images), ce rapport. `main.asm` et les
autres `.inc` n'ont pas été touchés. 100 % NASM Haswell (SSE2 + FMA
scalaire, x87 pour le pow sRGB), aucune librairie, aucun code tiers
copié : formules d'après la spécification JPEG XL (ISO/IEC 18181) et la
documentation publique du format ; ffmpeg/libjxl uniquement comme
oracle de test.

## Ce qui est implémenté

API documentée en tête de `jxl_vardct.inc` (préfixe local `JxlV`,
aucune collision avec les chantiers parallèles vérifiée par grep) :

- `JxlVarDctDecode(params)` → 1 ok / 0 invalide / 2 outStride /
  3 work trop petit (`workNeeded` posé) / 4 non supporté.
- `JxlVWorkNeeded`, `JxlVBlockDims` (27 types AcStrategy),
  `JxlVDequantBlock`, `JxlVXybToBgraPixel`.

Pipeline, à partir de coefficients quantifiés + métadonnées déjà
décodées par les chantiers entropie/modular :

1. **Déquantification** : `q * weight[pos] * scale[canal]` par bloc,
   poids fournis par l'appelant (matrice inverse déjà évaluée).
2. **CfL** : facteurs par tuile 64×64 en int8 spec (`base + v/84`,
   base X = 0, base B = 1), appliqué aux AC hors DC/LLF ; CfL DC
   séparé (`dcCflX/dcCflB`).
3. **DC/LLF** : pour les DCT pleins, le coin LLF `(H/8)×(W/8)` est
   reconstruit par DCT directe de la grille pseudo-DC fournie.
4. **IDCT adaptatives** : DCT 8×8, 16×16, 32×32, rectangles
   16×8/8×16/32×8/8×32/32×16/16×32 (convention « DC = moyenne »,
   tables cos générées), sous-blocs DCT2×2, DCT4×4, DCT4×8, DCT8×4
   dans l'empreinte 8×8, IDENTITY.
5. **Gaborish** : noyau 3×3 normalisé, poids par canal, défauts spec
   0,115169525 / 0,061248592, bords répliqués.
6. **EPF** : passes 0/1/2 selon `epf_iters` (défaut spec 2 = passes
   1+2), SAD plus-sign (passes 0/1) ou pixel (passe 2), poids
   `max(0, 1 + SAD·invSigma)²` avec zero-flush 0,45/0,6,
   `invSigma = −1,1715728752538099 · échellePasse / sigma`
   (échelles 0,9 / 1 / 6,5), échelles canal 40/5/3,5,
   multiplicateur SAD de bord 2/3, sigma < 0,3 = bloc non filtré.
   Sigma par bloc 8×8 fourni par l'appelant.
7. **XYB → sRGB** : `l=Y+X+bias_cbrt`, `m=Y−X+bias_cbrt`,
   `s=B+Y−X+bias_cbrt`, cube − bias, matrice opsin inverse,
   `intensityScale`, OETF sRGB exacte (pow x87), clamp.
8. **Alpha** : plan f32 [0,1] ou u8, ou opaque si absent.

Bornes/refus propre : w,h ≤ 16384, ≤ 64 Mpx, couverture exacte de la
grille 8×8 sans recouvrement, alignement sur l'empreinte,
`|q| ≤ 2^21`, poids/échelles/DC/sigma finis bornés, offsets de
coefficients vérifiés contre `coeffCount`. AFV0-3 et DCT64/128/256 :
retour 4, `detail = 100+type`, jamais de rendu approximatif.

## Preuves (tests/jxl/test_vardct.py, tout passe)

- **Assemblage win64** du `.inc` seul, aucun symbole externe dans
  l'objet (aucune librairie). Exécution via harnais elf64 + shim C
  ABI Win64 générés dans /tmp par le test.
- **Vs référence Python indépendante** (mêmes formules de spec,
  float64) : **MAE = 0, max = 0** sur les 14 types supportés
  (0,1,2,3,4,5,6,7,8,9,10,11,12,13), CfL tuiles+DC 128×64,
  taille non multiple de 8 (37×21), Gaborish défaut et custom,
  EPF iters 1/2/3, Gaborish+EPF custom, alpha f32 et u8.
- **XYB pixel** : aller-retour sRGB→XYB (Python spec) → BGRA (ASM)
  exact à ±1 sur grille de couleurs, écart max vs référence 0.
- **Refus** : AFV/DCT64/128/256 → 4 ; magic/version, recouvrement,
  non-couvert, désalignement, hors grille, coeff hors bornes,
  q énorme, poids NaN, échelle 0, DC inf, sigma négatif/absent → 0 ;
  stride → 2 ; work → 3.
- **Fuzz** : 300 mutations bornées (types, offsets, échelles NaN/1e30,
  DC NaN, sigma inf, flags filtres) en sous-processus : retours
  toujours dans {0,1,2,3,4}, aucun crash.
- **Corpus ffmpeg distance 1** (`tests/jxl/corpus_vardct/`, sources
  synthétiques + `.jxl` libjxl + `.ref.png` décodées ffmpeg) :
  l'image de référence ffmpeg est re-transformée en coefficients
  DCT8 quantifiés par un encodeur de test Python (CfL soustrait,
  pas par canal adaptés à la sensibilité XYB), puis reconstruite
  par l'ASM. MAE vs référence ffmpeg, sans filtres :
  alpha64×48 **0,88**, bars128×64 **1,96**, grad96×80 **1,95**,
  waves64 **2,06** (max 23–58, arêtes franches). Avec Gaborish+EPF :
  0,78 / 8,60 / 2,08 / 1,63 — le Gaborish sans pré-compensation
  encodeur floute les arêtes franches (bars), c'est attendu et ce
  n'est pas la preuve des filtres (celle-ci est le MAE 0 ci-dessus).
- **Échantillon réel** `~/workspace/user/files/sample.jxl` : 3 635 o,
  codestream nu `FF 0A`, 320×200 RGB selon ffmpeg/libjxl
  (moyennes R/G/B ≈ 208/204/226). Pipeline ASM sur ses pixels
  décodés ffmpeg : **MAE 0,44**, max 40.

## Ce qui n'est PAS prouvé / limites exactes

- **Aucun décodage de codestream** : en-têtes, ANS/Huffman, Modular
  (DC, métadonnées AC, alpha), groupes AC/DC, génération des
  matrices de quantification par défaut et custom, calcul de sigma
  depuis quant/sharpness, ordre des coefficients dans le flux :
  chantiers parallèles / intégration. Le MAE corpus prouve le
  pipeline de reconstruction sur pixels réels, **pas** que les
  `.jxl` du corpus ou `sample.jxl` sont décodés par notre code.
- **Conventions d'interface à vérifier contre le codestream** lors
  de l'intégration : échelle DCT (« DC = moyenne »), reconstruction
  LLF par DCT de la grille pseudo-DC, disposition des coefficients
  des sous-blocs 2×2/4×4/4×8/8×4 (ici : DC de sous-bloc portés par
  `coeffs`, disposition row-major propre à l'API, pas le shuffle du
  flux), IDENTITY (pixels directs), bases CfL et échelles de
  déquantification combinées côté appelant. Si le flux impose
  d'autres échelles, l'adaptation se fait dans les poids/échelles
  fournis, pas dans les noyaux.
- **AFV0-3 et DCT64/128/256 refusés** (retour 4). libjxl effort 7
  distance 1 peut émettre de l'AFV et, sur grandes zones lisses, du
  DCT64 : ces fichiers seront refusés proprement tant que ces types
  ne sont pas implémentés.
- Pas de chroma subsampling, pas d'upsampling, pas de splines/
  patches/bruit, pas de HDR/PQ/HLG/ICC (sRGB SDR + intensityScale
  seulement), pas d'extra channels hors alpha, pas d'animation.
- Performance non mesurée : IDCT directe séparable scalaire
  (O(W²H + WH²) par bloc), EPF/Gaborish scalaires par pixel avec
  fetch clampé. Correct pour vignettes, à optimiser (AVX2) si
  l'intégration le demande.
- Fuzz borné aux paramètres (pointeurs valides) ; pas de test
  guard-page sur ce chantier.

## Intégration (à faire par le propriétaire de main.asm)

Inclure `jxl_vardct.inc`, construire `JxlVarDctParams` depuis les
chantiers entropie/modular (coefficients i32 canal-major, poids de
déquantification évalués, DC déquantifiés, CfL int8 par tuile, sigma
par bloc, alpha), appeler `JxlVarDctDecode`, mapper 4 → placeholder
raison 7 / detail 71 existant, 0/2/3 → échec journalisé.
