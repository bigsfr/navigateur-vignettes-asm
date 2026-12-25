# Rapport AVIF v55 — matrice identité GBR (chantier isolé, à intégrer)

Date : 2026-12-25. Base : v54 (`~/workspace/.v54-work`, corpus réel
24/27, refus SCT/grain/GBR). Copie isolée de travail :
`~/workspace/.v55-gbr-work/` — le projet principal et `.v54-work`
n'ont pas été modifiés. 100 % assembleur NASM x64 Haswell, aucune
librairie de décodage (ffmpeg/libaom/libdav1d côté tests uniquement).

**Résultat mesuré : corpus réel 25/27 décodés exacts** (+1,
`real_64x48_gbr`), 2/27 refusés proprement (SCT
`real_128x96_avis`, grain `real_333x257_denoise` — autres
chantiers). Aucun changement d'état tuile, de CDF ni de workspace :
le GBR est du 4:4:4 déjà majoré par la fusion v51/v54.

## Sous-ensemble accepté / refusé

Accepté, en plus du sous-ensemble v54 : matrice identité
(`matrix_coefficients = 0`) **seulement dans sa forme conforme
spec AV1 5.5.2** : `color_primaries = 1` (BT.709),
`transfer_characteristics = 13` (sRGB), plein range,
`subsampling_x = subsampling_y = 0` (4:4:4), non mono. Les portes
profil/profondeur existantes bornent donc à **profil 1 en 8/10
bits et profil 2 en 12 bits** (profil 0 = 4:2:0, profil 2
8/10 bits = 4:2:2 : incompatibles, déjà refusés). Le parseur
`avif.inc` forçait déjà plein range + 4:4:4 pour ce triplet et
lisait `separate_uv_delta_q` : aucun changement parseur.

Plans décodés tels quels dans l'ordre AV1 **G (plan 0), B (plan 1),
R (plan 2)** ; tout le chemin tuile (prédiction, CfL tel qu'émis
par l'encodeur, transformées, deblocking 7.14 niveaux plans 1/2,
CDEF 7.15 forces UV, loop restoration 7.17 types plans 1/2,
delta_q/delta_lf, lossless WHT, multi-tuiles, SB128) est celui du
4:4:4 existant, prouvé ci-dessous en GBR.

Conversion BGRA (`Av1YuvToBgra16`, avif2.inc) : aucune matrice.
`BGRA = clip(red(B)), clip(red(G)), clip(red(R)), 255` avec la
réduction profondeur déjà documentée
`red(v) = (v + (1<<(shift-1))) >> shift`, `shift = depth-8`
(identité en 8 bits), clip 0..255 (nécessaire : 1023 en 10 bits
réduit à 256). L'alpha mono éventuel est composé ensuite dans le
canal A par le wrapper, comme en YUV.

Refusé proprement, jamais de faux pixel : tout autre `mc = 0`
(cp ≠ 1 ou tc ≠ 13 — chirurgie d'en-tête prouvée ci-dessous —
mono, subsampling ≠ 0, range limite), 4:4:0, et tout le
hors-périmètre v54 (SCT/palette/intrabc, grain, segmentation,
qmatrix, superres, tuiles > 32, combinaisons profil invalides,
matrices 2020/… au wrapper). Codes inchangés : tuile 1, wrapper 4
(detail 72, diag1 bit chroma = 2 pour mc=0 non conforme ;
matrixfail detail 72+(4<<8) en défense wrapper/conversion).

Note colr : le fichier réel porte un `colr nclx` cp=2/tc=2/mc=0
plein (ffmpeg) alors que la séquence dit cp=1/tc=13/mc=0. Comme
avant pour toutes les matrices, le code ignore les valeurs colr
(seul le type est lu) et suit l'en-tête de séquence ; ne pas
croiser colr cp/tc, cela refuserait le fichier réel.

## Changements (copie uniquement)

Produit (3 fichiers, aucun offset d'état/CDF/workspace touché) :

- `avif2.inc` — `Avif2Coverage` : mc=0 non mono accepté si
  cp=1/tc=13/plein/subsampling 0/0/chroma 444, sinon bit chroma.
  `Av1YuvToBgra16` : matrix=0 acceptée si non mono, subx=suby=0,
  plein range (sinon retour 1 ; 4:4:0 retour 2, contrôlé avant),
  boucle `.gbrgo` G/B/R ci-dessus. La fonction historique
  `Av1Yuv420ToBgra` refuse toujours GBR (c'est du 4:2:0 8 bits).
- `avif3.inc` — porte tuile : même contrôle conforme en défense
  après `Avif2Coverage` (remplace le refus systématique mc=0).
- `main.asm` — `DecodeAvifNative` : matrice 0 acceptée avec le
  même contrôle (mono mc=0 = matrixfail, ce n'est pas un GBR) ;
  commentaires de sous-ensemble. **Version/cache non bumpés dans
  la copie** (voir intégration).

Tests :

- Ajouté `tests/avif/test_avif_v55_gbr.py` (preuve ci-dessous) et
  op8 dans `tests/avif/harness_avif2.asm` (appel direct
  `Av1YuvToBgra16` : w,h,matrix,full,mono,depth,subx,suby +
  3 plans uint16 → code + BGRA).
- Helpers de référence rendus GBR-conscients (sinon ils comparaient
  les plans G/B/R à une conversion ffmpeg yuv444) :
  `pix_of`/`ref_bgra16` (test_avif_v51_chroma_depth.py),
  `ffmpeg_native_reduced` (test_filter_intra.py, test_avif3.py,
  test_avif_edge.py), dicts pix inline (test_avif_cdef.py,
  test_avif_deblock.py, test_avif_v50.py).
- Attentes corpus 24 → 25 et négatifs GBR retirés :
  test_avif2.py (masque attendu), test_avif3.py,
  test_avif_v51.py, test_avif_v51_chroma_depth.py (GBR généré +
  réel désormais exacts), test_avif_restoration.py,
  test_avif_v51_tiles_alpha.py, test_avif_v50.py
  (`V51_REAL_DECODED = 25`).

## Preuves (`python3 tests/avif/test_avif_v55_gbr.py`, complet)

MAE = 0 et écart max = 0, échantillon par échantillon, contre
ffmpeg/**libdav1d** au pix_fmt natif `gbrp`/`gbrp10le`/`gbrp12le` ;
BGRA wrapper exact contre la formule documentée recalculée depuis
les plans dav1d et, en 8 bits sans alpha, exact aussi contre
ffmpeg `-pix_fmt bgra`. Chaque feature croisée est vérifiée
présente dans le flux par `ref_avif.py`, pas seulement demandée à
l'encodeur.

- **Généré libaom : 27 fichiers MAE = 0** — 8/10/12 bits
  (profils 1/1/2), motifs quad/sinus/bands/walk, 16×16 à 256×256,
  impaires 63×65/127×63/33×17, crf 15–63 (q 60–255) ;
  deblocking chroma actif (niveaux LF plans 1/2 non nuls, ex.
  sinus45 lf=[0,20,38,38]) et CDEF UV non nul sur les cas
  marqués ; lossless 8/10/12 (dont impair et × tuiles) ;
  loop restoration types plans B/R non nuls en 8/10/12 bits
  (lr=[3,1,1], [0,2,2], [3,2,2]) et × tuiles 2×2 ;
  delta_q + delta_lf ; multi-tuiles 2×2 en 8/10 bits ; SB128 en
  10/12 bits.
- **Alpha composé sur primaire GBR : 8/10/12 bits BGRA+alpha
  exacts** (item alpha mono, construction split/alphaextract
  comme le corpus ; référence primaire lue avec `-map 0:v:0`,
  sans quoi ffmpeg compose l'alpha dans la référence).
- **Corpus réel 27 : 25/27 décodés exacts** (tuile + wrapper),
  refus SCT/grain inchangés.
- **Conversion directe** (harnais op8) : vecteurs aléatoires +
  extrêmes (0, max, max+3, 65535 → clip) exacts aux 3
  profondeurs ; négatifs mono/subx/range limite/matrice 9 →
  code 1, 4:4:0/depth 9 → code 2.
- **Négatifs bitstream** : en-tête de séquence du GBR réel réécrit
  à longueur constante (cp=9/tc=13/mc=0 et cp=1/tc=4/mc=0, bit
  full_range inséré dans le padding) → tuile code 1, wrapper
  code 4, diag1 = 2. Couverture du GBR réel et généré : masque 0.
- **Fuzz : 800 cas** (mutations/troncatures déterministes, sources
  GBR 8/10/12 + tuiles + delta + réel, tuile + wrapper), aucun
  crash.
- Assemblage win64 complet : OK (3 warnings number-overflow
  préexistants hors AVIF, lignes 12486/12655/12656).

Régressions rejouées sur la copie (mode `--quick` sauf
`test_avif2.py` complet) : `test_avif2.py`, `test_avif3.py`,
`test_avif_v51.py` (25/27, fuzz 300),
`test_avif_v51_chroma_depth.py` (25/27, masques refus
{32: grain, 1024: SCT}, fuzz 300), `test_avif_restoration.py`
(25/27), `test_avif_v51_tiles_alpha.py`, `test_avif_v50.py`
(25/27), `test_avif_cdef.py` (25/27), `test_avif_deblock.py`,
`test_filter_intra.py` (25 décodés), `test_avif_edge.py`,
`test_avif_v49.py` (25/27) : tous OK.

## Limites / non prouvé

- `separate_uv_delta_q = 1` en GBR : libaom émet toujours 0 dans
  nos générations (réel inclus) ; le chemin quant deltas séparés
  est celui du 4:4:4 YUV déjà prouvé, mais pas prouvé en GBR.
- CfL : prouvé seulement tel qu'émis par libaom dans ces flux
  (aucune trace uv_mode) ; pas de preuve d'exercice ciblé.
- GBR × SCT/palette, grain, segmentation, qmatrix, superres :
  toujours refusés (portes orthogonales, conversion inchangée
  quand ces chantiers aboutiront).
- colr nclx non croisé avec la séquence (préexistant, voir note).
- Performance non mesurée (boucle conversion scalaire, plus simple
  que YUV) ; pas de test sur le PC Windows de Jerome.

## Intégration v55 (à faire dans le principal, hors chantier)

1. Reprendre les 3 fichiers produit + tests listés ci-dessus
   (diff borné, aucun offset partagé : conflits attendus seulement
   sur les comptes corpus des tests si SCT/grain fusionnent en
   même temps — recomputer : 25 + SCT + grain, jusqu'à 27/27 — et
   sur les commentaires de sous-ensemble avif2/avif3/main).
2. Bumper version produit : `APP_VERSION "v55"` (titre/log
   `navigateur-v55.log` suivent), `build.bat` TARGET
   `navigateur-vignettes-v55.exe` + en-tête, chaîne `szVersion`
   (préfixe v55 GBR, corpus 25/27 ou compte fusionné), README
   « Nouveautés v55 » (retirer « GBR refusé » du bilan v54 ou le
   dater).
3. Bumper cache rendu : `RENDER_VERSION` 50 → 51, fenêtre
   CacheLoad 50 → 51 (les deux `cmp dword [rax+16],50`), commentaire
   règle cache : les GBR produisent des pixels au lieu du
   placeholder raison 7.
4. Rejouer `test_avif_v55_gbr.py` complet + régressions sur
   l'arbre intégré, assemblage win64, puis validation Jerome :
   log v55, un AVIF GBR réel dans un dossier, cache 51 redécodé
   une fois. Les preuves Linux/mingw ne valent pas cette validation.
