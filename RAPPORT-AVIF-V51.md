# Rapport AVIF v51 — fusion des trois chantiers prouvés (intégrée en v54)

Date : 2026-12-25. Base : v50 (deblock 7.14 + CDEF 7.15, corpus
réel 7/27). Trois copies isolées prouvées fusionnées sans perte
dans le projet principal :

- `avif-v51-chroma-depth` (15/27) — chroma 4:2:2/4:4:4,
  profondeurs 10/12 bits, profils 0/1/2, plans uint16 natifs.
  `RAPPORT-AVIF-V51-CHROMA-DEPTH.md`.
- `avif-v51-restoration` (11/27) — loop restoration 7.17
  (Wiener/SGRPROJ/switchable), `delta_q`/`delta_lf`.
  `RAPPORT-AVIF-V51-RESTORATION.md`.
- `avif-v51-tiles-alpha` (11/27) — multi-tuiles ≤ 32, SB128,
  alpha composé, lossless. `RAPPORT-AVIF-V51-TILES-ALPHA.md`.

**Numérotation** : pendant la fusion, le principal est passé en
v51 (décodeurs rétro), v52 (XCF) puis v53 (PSP/SVG).
L'intégration AVIF est donc livrée en **v54**
(`APP_VERSION "v54"`, log `navigateur-v54.log`,
`RENDER_VERSION` 50, fenêtre cache 50 seule, exe
`navigateur-vignettes-v54.exe`), sans écraser le travail
parallèle (merges 3-way sur bases v50 puis v52 pour
`main.asm`/`README.md`/`build.bat`). 100 % assembleur NASM x64 Haswell, aucune librairie
de décodage (ffmpeg/libaom/libdav1d côté tests uniquement).

## Sous-ensemble final

Profils 0/1/2, 8/10/12 bits, mono/4:2:0/4:2:2/4:4:4 selon
combinaisons de profil valides (4:4:0 et matrice identité GBR
refusés), superbloc 64/128, multi-tuiles ≤ 32, keyframe intra
`primary_ref=7`, deblocking 7.14 + CDEF 7.15 + loop restoration
7.17 (ordre spec), `delta_q_present`/`delta_lf_present` (multi ou
non), filter-intra/edge v49, lossless (tx 4×4, WHT), alpha mono
8 bits composé dans le canal A (jamais ignoré ; hors
sous-ensemble alpha = refus), dimensions ≤ 4096×4096.
Refusés proprement (placeholder raison=7, detail 72, jamais de
faux pixel) : SCT, grain, segmentation, qmatrix, superres,
palette/intrabc, 4:4:0, GBR, tuiles > 32, combinaisons
profil/chroma/profondeur invalides.

## Conflits de fusion résolus

- **CDF** : collision à l'offset 11242 (restoration/delta contre
  PART128). CDF restoration/delta conservées à 11242..11321,
  `A3_CDFOFF_PART128` déplacé à 11322,
  `A3_CDF_TOTAL_BYTES = 11394`. `A3CopyCdfs` (appelée à chaque
  tuile) complétée avec DELTAQ/DELTALF/DELTALFM/USEWIENER/
  USESGR/RESTYPE en plus de PART128.
- **Offsets d'état `r12`** (les trois copies utilisaient 628+) :
  chroma/profondeur 632..691 (inchangé), tuiles/SB128/lossless
  692..735 (+64), restoration/delta 736..1039 (+104),
  `ST_STATE_SIZE` 1024 → 1152. Aucun accès codé en dur hors
  `%define` (vérifié).
- **Workspace** : copies LR `CdefFrame` en uint16 à hauteur
  chroma réelle ; workneed majoré au cas 4:4:4 uint16 (état
  1152 + CDF 11394, BlockDecoded SB128, copies CDEF+LR, unités
  LR, DeltaLFs, scratch LR 128 Kio). Plan alpha compté `w*h*2`
  et dispersé en `word` (alpha gardé à 8 bits).
- **Portes** : union des trois sous-ensembles ; dans le wrapper
  alpha, les refus delta/restoration retirés (même décodeur
  tuile) ; bits couverture CDEF/deblock/restoration/alpha/
  delta_lf jamais posés dans `Avif2Coverage`. Le contrôle GBR
  (`mc=0`) ne s'applique pas au mono (l'item alpha mono a
  `mc=0` : sans l'exemption, l'alpha réel était refusé).

## Généralisations croisées (au-delà des conflits textuels)

- Restoration × chroma/profondeur/SB128/tuiles : unités LR en
  `Round2(W,subX)`/`Round2(H,subY)`, `read_lr` en fin de
  superbloc `ST_SB_MI`, références LR et `DeltaLF[4]`/
  `CurrentQIndex` réinitialisés à chaque tuile, contextes
  tuile en `>>subX`/`>>subY`, segments/stripes en `subY`.
- Filtre LR uint16/profondeur (spec 7.17.2/3/4, 7.11.3.2) :
  Wiener `InterRound0/1` = 3/11 (5/9 en 12 bits),
  `offset = 1<<(BitDepth+7-InterRound0-1)`,
  `limit = (1<<(BitDepth+1+7-InterRound0))-1`, clip
  `[-offset, limit-offset]`, sortie `Clip1` à `ST_CLIPMAX` ;
  SGR `a = Round2(a,2*(BitDepth-8))`, `d = Round2(b,BitDepth-8)`,
  calcul B en 64 bits ; scratch LR redécoupé pour fenêtre
  uint16 70×70 (fin 114688 < 131072).
- Lossless × chroma/profondeur : index CfL `subX*2+subY` ;
  WHT clamp entre passes `Max(BitDepth+6,16)` (`Av1InvWht4`
  reçoit `r8d` = 32767 en 8/10 bits, 131071 en 12 bits).
- Residual SB128 × chroma : taille de plan du chunk +
  `subX*2+subY`, offsets chunk `>>subX`/`>>subY`.
- Delta × SB128 : comparaison skip contre sbSize réel
  (BLOCK_64X64/128X128).

Trois bugs de fusion trouvés par les tests et corrigés :
`ecx` (txSz) écrasé par les shifts chroma du residual ;
déséquilibre de pile WHT (clamp empilé non dépilé) ;
clip Wiener (comparaisons 32/64 bits et exposant `limit`).

## Preuves (sources fusionnées, MAE = 0 vs ffmpeg/libdav1d)

- **Combinaisons croisées** (`tests/avif/test_avif_v51.py`) :
  restoration active × 422/444 × 8/10/12 bits et 420 10 bits
  (types LR vérifiés dans le flux), restoration × SB128,
  restoration × tuiles 2×2, delta_q/delta_lf × 444/10, 422/12,
  SB128, tuiles, tuiles × 444/12 et 422/10, SB128 × 444/12 et
  422/10, lossless × 444 8/10/12, 422 10/12, × tuiles, × SB128 ;
  alpha corpus (réel + 2 synthétiques) BGRA+alpha exact — la
  génération alpha 444/10 bits et alpha+tuiles n'est pas émise
  par ce ffmpeg (cas sautés documentés, jamais alpha ignoré) ;
  négatifs GBR/SCT/grain refusés code 1 (440 : l'encodeur
  convertit en 444, sauté documenté) ; fuzz 300 (rapide) sans
  crash. OK.
- **Corpus réel 27 : 24/27 décodés exacts, 3/27 refusés
  proprement** (wrapper + tuile, pix natif). Refus :
  `real_128x96_avis` (SCT), `real_333x257_denoise` (grain),
  `real_64x48_gbr` (GBR). Union des gains des trois copies
  (7 + 8 + 4 + 4 = 23) plus `real_64x48_lossless444` par
  croisement 444 + lossless.
- Suites des trois copies et régressions : voir section
  « Résultats de test » ci-dessous (mise à jour après rejeu
  complet sur le principal intégré).

## Résultats de test

Rejeux sur sources fusionnées (mode `--quick` sauf mention) :

- `test_avif_v51.py` complet : OK — 32 combinaisons croisées
  MAE=0, alpha corpus exact, corpus réel 24/27, fuzz 600.
  Rejoué aussi en rapide sur l'arbre intégré v54 : OK.
- `test_avif_v51_chroma_depth.py` : OK — 26 combinaisons
  chroma×profondeur MAE=0, balayage qindex 10/12 bits,
  lossless/restoration croisés exacts, corpus réel 24/27
  (masques refus {2: GBR, 32: grain, 1024: SCT}), fuzz 300.
- `test_avif_restoration.py` : OK — corpus réel 24/27, fuzz 200.
- `test_avif_v51_tiles_alpha.py` : OK — corpus réel wrapper
  24/27, assemblage win64.
- Régressions : `test_avif_v50.py`, `test_avif_cdef.py`,
  `test_avif_deblock.py`, `test_avif_v49.py`,
  `test_filter_intra.py`, `test_avif_edge.py`, `test_avif3.py`,
  `test_avif2.py` (couverture : 24/27 dans le sous-ensemble,
  blocages SCT/grain/chroma), `test_avif.py`, `test_v27.py` :
  tous OK. Harnais adaptés aux API uint16 (`Av1InvWht4` clamp,
  edge filter/upsample uint16, référence native réduite).
- Assemblage win64 complet : OK (warnings préexistants hors
  AVIF seulement). Exe mingw de contrôle : PE32+ GUI x86-64,
  imports exactement COMCTL32/GDI32/KERNEL32/ole32/SHELL32/
  USER32 — aucune librairie de décodage.

## Limites restantes

- SCT, grain, GBR/4:4:0, segmentation, qmatrix, superres,
  palette/intrabc : refusés (placeholder raison=7, detail 72).
- Alpha : mono 8 bits, mêmes dimensions que le primaire ;
  alpha 444/10 bits et alpha+tuiles non constructibles avec ce
  ffmpeg, donc non prouvés en généré (le chemin wrapper est le
  même décodeur tuile, prouvé par ailleurs).
- `delta_lf_multi=1` et `lr_uv_shift=1` : prouvés par chirurgie
  d'en-tête dans la copie restoration, pas en corpus naturel.
- Validation sur le PC Windows de Jerome à faire : log
  `navigateur-v54.log`, AVIF réels des nouvelles catégories,
  cache 50 redécodé une fois. Les builds Linux/mingw et preuves
  MAE=0 ne valent pas cette validation.
