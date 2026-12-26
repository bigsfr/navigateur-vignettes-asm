# Navigateur de vignettes — v67 (candidat)

Navigateur de vignettes d'images pour Windows, écrit **100 % en
assembleur x64 NASM, optimisé Haswell**, **sans aucune librairie de
décodage** : tous les décodeurs sont maison.

Log : `navigateur-v67-alpha-grid.log`. Cache rendu **`RENDER_VERSION` 57** (alpha sémantique et interpolation, régénération du cache normal). Le cache JXL DC séparé utilise son propre format JXDC.

## Nouveautés v67 (candidat, non publié)

- Damier gris 8 px (176/224) uniquement sous alpha réel, noir opaque inchangé. Composition AVX2 à l'envoi GDI, tampon de 256 Kio par worker, brut BGRA inchangé pour le cache.
- Réduction bilinéaire des pixels mixtes en espace prémultiplié sans halo ; calcul opaque historique inchangé. PNG streaming conserve l'alpha, y compris palette/tRNS.
- Cache normal v57 distinct des v55/v56, qui sont ignorés (pas de suppression automatique par ce changement) et régénérés à la demande ; cache JXL DC inchangé, opaque.
- Routes validées : SVG, PNG, GIF, WebP lossless, ICO et BMP opaque. Autres routes à alpha droit connues (BMP bitfields, JXL Modular 8 bits, XCF, PSP, PSD, JP2, QOI RGBA et TGA 32 bits à 8 bits d'attribut) : damier conditionnel, limites des décodeurs d'origine inchangées. Les formats sans contrat alpha explicite n'utilisent pas le damier.

## Nouveautés v66 (candidat, non publié)

- SVG : dégradés radiaux natifs, centre/rayon/focus, espace objet ou utilisateur, transformations affines et href interne de même type. Rayon focal SVG2 non nul non supporté.
- Motifs SVG rectangulaires répétés : userSpaceOnUse, origine 0, dimensions numériques, transformation et href de même type, un rectangle plein sans bord ; couverture 4×4 combinée au masque de forme. Autres motifs refusés avec détail 5, sans faux aperçu.
- Fix du cadre Win64 de DecodeViaDecoder : le cinquième argument extension ne peut plus écraser les dimensions diagnostiques.
- 3 SVG fournis décodés par DecodeThumb à froid, 3/3 relectures depuis cache identiques. La précision des plans complexes dépend du filtrage/anti-aliasing (voir [rapport V66](../RAPPORT-SVG-PAINT-V66.md)).
- Rendu normal 56 : cache 55 non utilisé, recomputation initiale ; cache JXDC inchangé.

## Nouveautés v65 (candidat précédent)

- File d’écriture asynchrone agrandie de 8 à 128 snapshots (33,05 Mio maximum réservés), écrivain à priorité normale. Les producteurs n’attendent jamais le disque ; saturation = seule écriture différée abandonnée, vignette affichée intacte.
- Cache `.v18` publié par remplacement atomique après contrôle de la source et de la génération. Un bail exclusif commun aux deux espaces de cache évite les écritures concurrentes entre instances V65 ; seconde instance en lecture seule du cache normal. JXDC reste séparé.
- Format, clé, CRC32C et version de rendu 55 inchangés ; quota normal 512 Mio et JXDC 128 Mio. Un temporaire réservé est nettoyé au démarrage sous bail. Pas de modification des pixels. Voir [rapport V65](../RAPPORT-CACHE-V65.md).

## Nouveautés v64 (fusionnée)

- BMP 24/32 bits BI_RGB 8–64 Mio : lecture partielle des seules paires de lignes nécessaires aux vignettes, sans changement des pixels. Fichier non admissible, lecture lente/incomplète ou stratégie ambiguë : retour au décodeur précédent. Une lecture lente peut entraîner une tentative partielle puis une lecture complète.
- Sur le i5-4590 et le SSD SATA Samsung 870 EVO (C:), à 160 px : BMP 4K 24 bits 13,946 → 3,165 ms ; portrait 32 bits 19,670 → 4,518 ms. Cinq répétitions alternées, charge système 69,8 %, cache OS non vidé. 91,7 % d’octets en moins demandés à ReadFile. Pas de mesure HDD.
- Le lecteur de cache précédent est conservé : la modification expérimentale n'a pas montré un gain suffisamment robuste. CRC et séparation JXDC conservés.
- Voir [rapport V64](../RAPPORT-BMP-PARTIEL-V64.md) pour protocole, limites et résultats.

## Évolutions depuis v56

- JXL : VarDCT SDR natif limité ; miniatures DC rapides avec indication JXLD (hautes fréquences AC non validées), cache dédié. [Rapport](../RAPPORT-JXL-THUMB-RAPIDE.md).
- Inventaire pointer-stable jusqu'à 1 048 576 images ; sous-dossiers en option, désactivés par défaut. Pas de suivi des jonctions. Priorité aux images visibles, écritures de cache asynchrones. [V58](../RAPPORT-PERFORMANCE-V58.md).
- Zoom sans rescan lorsque l'inventaire est complet ; F5 rescan. Molette routée selon le panneau sous le pointeur. Éviction des seules vignettes résidentes, réveil des workers par événements. [V60](../RAPPORT-DEFILEMENT-V60.md).
- PNG : chemin miniature sélectif et streaming sans gros buffer brut sur les cas compatibles ; Adam7 reste sur le chemin complet. Profilage optionnel `NAV_PROFILE=1`. [V61](../RAPPORT-PNG-STREAM-PROFIL-V61.md).
- V62 : conversion WebP optimisée AVX2, libération des gros buffers au repos ; V63 : échantillonnage BMP depuis fichier chargé et conversion JXL DC AVX2.

Les sections ci-dessous constituent l'historique des versions, et non les limites actuelles exhaustives.

## Nouveautés v56

- **Décodeur JPEG XL maison, sous-ensemble Modular** (`jxl.inc`
  wrapper `DecodeJxlNative`, voie `L`, detail 71 ; seuls
  `jxl_container.inc` + `jxl_modular.inc` + wrapper sont liés dans
  l'exe). Conteneur ISOBMFF (`jxlc` contigu zéro copie, `jxlp`
  réassemblé dans le work, métadonnées/`brob` ignorées, `jxll`
  5/10) et codestream nu `FF 0A`, puis Modular 8 bits gris/RGB +
  alpha non prémultiplié : arbre MA, prédicteurs gradient/weighted,
  RCT, palette explicite, groupes 256, entropie ANS + prefix.
  **21/21 cas du corpus Modular pixel-exacts (MAE = 0)** via le
  wrapper intégré, conteneurs `jxlc`/`jxlp` (dont en-tête découpé
  à 1 octet) pixel-exacts, `tests/jxl/test_v56.py` (suite par
  défaut de `tests/run_tests.py`).
- **Dispatch** : extension `.jxl`, signature conteneur complète
  (12 o) hors extension, conteneur déguisé en `.jpg`. Le
  codestream nu déguisé hors `.jxl` n'est **pas** routé (`FF 0A`,
  2 octets, faux positifs) — décision documentée.
- **Refus honnêtes, jamais de faux pixel** : VarDCT/XYB/YCbCr/ICC,
  animation, preview, profondeur ≠ 8 bits (16 bits inclus),
  orientation ≠ 1, LZ77 entropique, upsampling/crop/blending,
  restauration gab/EPF active = retour 4, placeholder raison 7,
  detail `71 | contexte<<8` (contexte 1–7 conteneur, 8
  wrapper/budget, 16+detail Modular). `sample.jxl` réel (VarDCT
  XYB 320×200) : refus propre retour 4, detail 4935 (contexte 19).
  Limites Modular connues préservées en retour 0 raison 3 :
  efforts 2/3 RGB/RGBA (detail Modular 13) et certains flux
  multi-groupes (detail 1) — voir `RAPPORT-JXL-V56.md`.
- `jxl_entropy.inc` (headers/entropie) et `jxl_vardct.inc`
  (reconstruction depuis coefficients) restent des **sources
  prouvées non liées** : aucun de leurs symboles n'est dans l'exe,
  le VarDCT n'est pas décodé bout-en-bout.
- Cache rendu 51 → **52**, fenêtre de lecture 52 seule : les
  vignettes JXL (placeholder jusqu'ici) sont redécodées une fois.
  Validation sur le PC Windows de Jerome encore à faire
  (titre/log v56, cache 52, dossier JXL mixte nu/conteneur/
  déguisé).

## Nouveautés v55

- **AVIF : fusion des trois chantiers v55 prouvés** (rapports
  `RAPPORT-AVIF-V55-SCT.md`, `RAPPORT-AVIF-V55-GRAIN.md`,
  `RAPPORT-AVIF-V55-GBR.md`, bilan `RAPPORT-AVIF-V55.md`) :
  - **SCT** : palette intra (cache voisins, couleurs Y/U/V,
    tokens diagonales, contexte couleur exact) et intra block
    copy (pile DV 7.10.2, assign_mv/read_mv, prédiction
    bilinéaire 7.11.3, var-tx/transform_tree, tx types inter) ;
    CDF palette/intrabc/MV/var-tx ajoutées (`A3_CDF_TOTAL_BYTES`
    11394 → 13048), état tuile 1152 → 1408, workspace SCT
    43 o/MI + cartes palette 8192 o + intermédiaire IBC
    66048 o comptés dans le `workneed` du wrapper.
  - **Film grain synthesis 7.18** : paramètres séquence/frame
    stockés (info AVIF 4096 → **8192 o**), LUT gaussienne
    normative 2048, templates + filtre autorégressif lag 0..3,
    ScalingLut piecewise-linear, stripes de 32 lignes avec
    overlap 27/17 (23/22 sous-échantillonné), chroma avant
    luma, clip restreint/plein, après deblock/CDEF/restoration
    et crop. Grain non conforme ou `update_grain=0` : refus
    propre raison=7, jamais de faux pixel.
  - **Matrice identité GBR** dans sa forme conforme spec 5.5.2
    seulement (cp=1 BT.709, tc=13 sRGB, mc=0, plein range,
    4:4:4, non mono ; profil 1 en 8/10 bits, profil 2 en
    12 bits) : plans G/B/R convertis sans matrice. Tout autre
    mc=0 refusé proprement.
  - Traces harnais : 18 palette, 19 intrabc, **20 grain**
    (renumérotée à la fusion, 18 pris par la palette).
- **Corpus réel : 27/27 décodés exacts MAE = 0** (v54 : 24/27) :
  les trois derniers refus tombent — SCT
  (`real_128x96_avis`), grain (`real_333x257_denoise`) et GBR
  (`real_64x48_gbr`) — tuile et wrapper, vérifiés par
  `tests/avif/test_avif_v55_fusion.py` avec croisements
  GBR×palette/intrabc (8/10 bits), GBR×grain, palette×grain et
  alpha×primaire SCT, tous MAE = 0 contre ffmpeg/libdav1d
  `-filmgrain 1` au pix_fmt natif. GBR×SCT×grain simultanés non
  constructible avec libaom (le denoise désactive SCT sur GBR) ;
  chemins prouvés deux à deux. Suites des chantiers rejouées sur
  sources fusionnées : SCT généré 32/32, grain 47 cas, GBR
  généré 27 + alpha 8/10/12, fuzz SCT 4410 + grain 600+200 +
  GBR 800 + fusion 900, aucun crash ; régressions AVIF
  (v49/v50/v51, CDEF, deblock, filter-intra, edge, restoration,
  chroma/profondeur, tuiles/alpha) rejouées, voir rapport.
- Cache rendu 50 → **51**, fenêtre de lecture 51 seule : les
  vignettes AVIF sont redécodées une fois.
- Limites restantes (refus propre raison=7) : segmentation,
  qmatrix, superres, 4:4:0, mc=0 non conforme, grain non
  conforme/`update_grain=0`, tuiles > 32, matrices 2020/… au
  wrapper. Mono+grain et grain d'item alpha non constructibles
  avec les encodeurs disponibles (chemins partagés prouvés).
  Validation sur le PC Windows de Jerome encore à faire
  (titre/log v55, cache 51, dossier AVIF mixte).

## Nouveautés v54

- **AVIF : fusion des trois chantiers prouvés** (chantier « v51 »
  intégré en v54, v51 étant les décodeurs rétro, v52 le XCF et v53 PSP/SVG ;
  `RAPPORT-AVIF-V51.md` + rapports des trois copies) :
  chroma 4:2:2/4:4:4 et profondeurs 10/12 bits (profils 0/1/2,
  plans internes et sorties uint16 natifs), loop restoration
  7.17 complète (Wiener/SGRPROJ/switchable, unités 64/128/256)
  et `delta_q`/`delta_lf`, multi-tuiles ≤ 32, superbloc 128,
  alpha mono 8 bits composé dans le canal A (jamais ignoré),
  lossless (WHT, CfL spec 8.3.2). Ordre spec : deblock 7.14,
  CDEF 7.15, restoration 7.17. 4:4:0 et matrice identité GBR
  refusés proprement, comme SCT, grain, segmentation, qmatrix,
  superres, palette/intrabc : placeholder honnête raison=7,
  detail 72, jamais de faux pixel.
- **Preuves MAE = 0 contre ffmpeg/libdav1d au pix_fmt natif** :
  les trois suites des copies rejouées sur sources fusionnées
  (`test_avif_v51_chroma_depth.py`, `test_avif_restoration.py`,
  `test_avif_v51_tiles_alpha.py`) et combinaisons croisées
  (`tests/avif/test_avif_v51.py`) : restoration × 422/444 ×
  8/10/12 bits, restoration/delta × SB128 et × tuiles,
  tuiles/SB128 × chroma/profondeur, lossless × 422/444 ×
  10/12 bits et × tuiles/SB128, alpha corpus BGRA exact,
  fuzz sans crash.
- **Corpus réel : 24/27 décodés exacts, 3/27 refusés
  proprement** (v50 : 7/27) : restent refusés SCT
  (`real_128x96_avis`), grain (`real_333x257_denoise`) et GBR
  (`real_64x48_gbr`). Le 24e, `real_64x48_lossless444`, vient du
  croisement chroma 444 + lossless.
- Cache rendu 49 → **50**, fenêtre de lecture 50 seule : les
  vignettes AVIF sont redécodées une fois.

## Nouveautés v53

- **PSP réel version 4 corrigé** (`psp.inc`, detail 43,
  `RAPPORT-PSP-V50.md`) : les fichiers réels de Jerome
  (2000×1454 et 1680×1050, 24 bits RLE) échouaient en
  raison 3, detail 2347. Trois causes : `planeCount = 1`
  refusé pour du 24 bits, type de canal lu en DWORD alors
  que c'est deux WORD (bitmap bas, canal haut 1=R/2=V/3=B),
  et échec miniature JPEG masquant la vraie cause. Corrigés,
  plus un bug latent d'adressage des descripteurs de canaux
  et la forme RLE réelle à compte exact. Miniature JPEG
  composite en dernier recours si toutes les routes
  échouent. Preuves : BGRA octet à octet identique à la
  référence Python indépendante sur les 2 fichiers réels,
  `tests/test_psp_v41.py` 62 contrôles 0 échec (fuzz guard
  707 cas), `tests/test_psp_reel.py` 0 échec (fuzz guard
  128 cas par fichier réel), planches `preuves-psp/`.
- **SVG `<image>` data: PNG/JPEG/GIF** (`svg.inc`,
  `RAPPORT-SVG-IMAGE.md`) : `appart_t.svg` (SweetHome3D,
  747×885, 84 images PNG embarquées) passait en placeholder
  raison 7, il rend maintenant en réel (MAE 3,552/255 vs
  librsvg à 256, géométrie/couleurs identiques, planches
  `tests/svg/preuves-appart/`). x/y/width/height unités et
  %, `preserveAspectRatio` meet/slice/none, transforms,
  clip/filter/opacity, mip box prémultiplié,
  `image-rendering: pixelated`. Externe, WebP embarqué,
  corrompu ou > 4 Mpx : raison 7 propre comme avant.
  `script`/`animation`/`foreignObject` ignorés et `switch`
  = premier enfant (rendu statique comme librsvg, detail 10
  n'est plus émis) ; budget dur chargé proportionnellement.
  Corpus 125 cas, fuzz guard 3 889 cas 0 crash.
- **Extension `.nc` retirée** de `formats.inc` : en pratique
  `.nc` est du G-code CNC, pas une image ; NetCDF reste
  reconnu via `.cdf` (342 formats, 429 extensions avant `.grp`).
- Cache rendu 48 → **49** (pixels PSP/SVG nouveaux),
  fenêtre `CacheLoad` 49 seule. `build.bat` cible
  `navigateur-vignettes-v53.exe` (il visait encore v51).

## Nouveautés v52

- **Décodeur GIMP XCF maison** (`xcf.inc`, voie `G`, detail 76,
  dispatch par signature) : versions v0 à v012+, pointeurs
  32/64 bits, calques RGB/RGBA/gris/indexé, offsets, visibilité,
  opacité, masque, tuiles 64×64 RLE ou brutes, précisions
  u8/u16/u32/half/float/double, composite alpha-over des calques
  visibles. Compression zlib refusée proprement (raison 7).
  Détail et limites : `RAPPORT-XCF-V52.md`.
- **Preuve fichier réel** : `Sans_titre.xcf` de Jerome (v012,
  856×1374, u32 gamma, RLE) décodé avec BGRA SHA-256 identique à
  la référence Python indépendante ; tests synthétiques
  multi-calques/masque/indexé/float/v0 pixel-exact et fuzz 120
  (`tests/test_xcf.py`, suite par défaut).
- Cache rendu 48, fenêtre `CacheLoad` corrigée (v51 écrivait 47
  mais n'acceptait que 46).

## Nouveautés v51

- **Décodeurs rétro réels** (voie `R`, nearest pixel-art) :
  Amiga IFF ILBM/LBM (ByteRun1, HAM/EHB, masque), PBM, ACBM,
  RGB8/RGBN, ANIM 1re frame, CDXL 1re frame (`retro_amiga.inc`,
  detail 73) ; Atari DEGAS PI/PC 1-3, NEOchrome, Spectrum 512
  SPC/SPS/SPU, C64 Koala/Doodle/Art Studio, FLI/FLC 1re frame,
  MacPaint, GEM IMG (`retro_atari_c64.inc`, detail 74) ; MSX
  SC2/SC5/SC7/SC8/GE5, Amstrad CPC, Apple II HGR/SHR, PC-98 MAG,
  NES CHR, Game Boy tuiles, Falcon XGA (`retro_misc.inc`,
  detail 75). ZX Spectrum écran par contenu seulement, extension
  `.scr` jamais réintroduite (exécutable Windows).
- **Preuves pixel-exact** : 113 + 120 + 132 contrôles, fuzz guard
  994 + 280 + 819 cas sans crash. Fichier réel de Jerome
  `loadscreen.ilbm` 320×200 décodé pixel-exact (SHA BGRA en
  régression dans `tests/test_retro_amiga.py`).
- Échantillons valides : `echantillons-retro-v51.zip`.
- Limites : SHAM/CTBL, ILBM deep, ANIM op J, CDXL YUV/DCTV,
  MAKI01, CPC sans palette = repli documenté.

## Nouveautés v50

- **Deblocking (loop filter 7.14) ET CDEF (7.15) AV1 intégrés
  ensemble** (`avif3.inc` 8 977 lignes, fusion sans perte des
  copies prouvées `avif-v50-deblock` et `avif-v50-cdef`, voie
  `A`, detail 72, `RAPPORT-AVIF-V50.md`) : ordre spec deblock
  puis CDEF, restoration toujours refusée. Deblock : niveaux[4]/
  sharpness/delta_enabled/ref+mode deltas du frame header
  (`avif.inc` 4 237 lignes), bords tx verticaux puis horizontaux
  luma/chroma, filterSize 4/8/16, force adaptive ref intra
  (mode deltas parsés/stockés, sans effet en intra spec 7.14.5).
  CDEF : `read_cdef` (spec 5.11.55) après `skip`, `cdef_idx` par
  cellule 64×64 en `L(cdef_bits)` (littéral entropique, pas de
  CDF dédiée), direction/variance 8×8, ajustement pri par var,
  damping luma/chroma, taps pri/sec, constrain, clip min/max,
  chroma 4:2:0 et mono. **`delta_lf` par bloc refusé**
  explicitement (masque diag1 bit 131072), comme loop
  restoration et le reste hors sous-ensemble v49 : placeholder
  honnête raison=7, detail 72, jamais de faux pixel.
- **Preuves MAE = 0 contre ffmpeg/libdav1d**
  (`tests/avif/test_avif_v50.py`) : corpus combiné libaom CDEF on
  + `loopfilter-control=1` 12 fichiers (mono/impairs/crf
  15–55/512×384), 182 idx CDEF, 10 987 blocs 8×8 directions
  0–7, 28 133 bords deblock plans/passes/filterSize complets ;
  chirurgie LF (niveaux 1 vs 63, sharpness 7, asymétrique) sur
  fichier combiné MAE=0, différentiel 31 069 octets ; négatifs
  restoration et `delta_lf` refusés code 1 ; wrapper BGRA exact ;
  fuzz 500. Rejoués aussi : CDEF seul 21 générés + 8 stockés
  `corpus_cdef/`, deblock seul 16 naturels + chirurgies
  sharpness 0–7/deltas (dont −64) + 9 stockés `corpus_deblock/`,
  régressions v48/v49 (FI 319 blocs, edge 22 cas, combiné
  FI+edge 18), phase1/phase2, `tests/run_tests.py` 6/6.
- **Corpus réel : 7/27 décodés exacts, 20/27 refusés
  proprement** (mesuré via wrapper) : 1024×768, 640×480,
  333×257, 127×63, 64×48 (420 et gray), 8×800 — tous CDEF +
  deblock actifs, MAE=0 vs dav1d. Le 8e fichier bloqué par le
  seul deblock au masque (800×8) a `enable_restoration=1` en
  séquence : refusé, restoration refusée. Blocages restants des
  refusés (masques diag1) : chroma 8, profondeur 5, tuiles 2,
  SCT/grain/alpha 1 chacun, plus portes renforcées
  (restoration séquence, lossless).
- **Cache** : `RENDER_VERSION` 45 → **46** ; fenêtre de lecture
  46 seule.

## Nouveautés v49

- **Filter-intra + intra-edge-filter AV1 intégrés ensemble**
  (`avif3.inc` 6 807 lignes, fusion des deux copies prouvées
  `avif-v49-filterintra` et `avif-v49-edge`, voie `A`, detail 72,
  `RAPPORT-AVIF-V49.md`) : `enable_filter_intra` et
  `enable_intra_edge_filter` de séquence acceptés (0/1 chacun,
  ensemble inclus). Filter-intra : syntaxe tuile
  `use_filter_intra`/`filter_intra_mode` par bloc (CDF spec),
  prédiction récursive 7.11.2.3, `intraDir` transformée. Edge :
  aucun bit par bloc, filter corner / force / upsample dérivés
  (7.11.2.4–12, `filterType` depuis les modes smooth voisins).
  **CDEF, deblocking et loop restoration toujours refusés**,
  comme le reste hors sous-ensemble v48 (profil 0, 8 bits,
  mono/4:2:0, 1 tuile, superbloc 64, pas alpha/lossless/grain/
  SCT/palette/segmentation, tx largest/select, ≤ 4096×4096) :
  placeholder honnête raison=7, detail 72, jamais de faux pixel.
- **Preuves MAE = 0 contre ffmpeg/libdav1d** : corpus combiné
  FI+edge sans CDEF/deblock 18 fichiers générés (424 blocs
  filter-intra, 5/5 modes, 1 453 tx edge, mono/impairs/crf
  extrêmes/512×384) + corpus stocké `corpus_fi_edge/` 8/8
  (`tests/avif/test_avif_v49.py`) ; corpus filter-intra seul
  319 blocs et corpus edge seul 22 cas rejoués verts ;
  négatifs CDEF/deblock/restoration refusés ; fuzz 500 combiné
  (+ 300 FI, 500 edge, 300 v48) sans crash ; wrapper BGRA exact.
- **Corpus réel : toujours 0/27 décodé, 27/27 refusés
  proprement** — mesuré, pas supposé : les deux portes levées
  ne suffisent pas, il reste CDEF actif 23/27 et deblocking
  21/27 (plus chroma 8/27, profondeur 5/27, multi-tuiles 2/27,
  SCT/grain/alpha 1/27 chacun ; 2 fichiers à masque couverture 0
  restent refusés par les portes renforcées restoration
  séquence et lossless). Prochains chantiers par impact :
  CDEF, deblocking.
- **Cache** : `RENDER_VERSION` 44 → **45** ; fenêtre de lecture
  45 seule.

## Nouveautés v48

- **AVIF pixels, sous-ensemble prouvé** (`avif3.inc` 5 973 lignes
  + `av1_tables.inc` tables normatives générées, voie `A`,
  detail 72, `RAPPORT-AVIF-V48.md`) : décodeur de tuile AV1 intra
  100 % assembleur maison (partition, modes directionnels/smooth/
  PAETH/CfL, coefficients, DCT/ADST/identité, déquantisation),
  **MAE = 0 contre ffmpeg/libdav1d** sur le corpus contraint
  `tests/avif/corpus_phase2/` (4 fichiers) et des variantes
  générées (smooth/CfL/angle-delta réactivés, monochrome,
  jusqu'à 1024×768). Accepté uniquement : profil 0, 8 bits,
  mono/4:2:0, keyframe intra `primary_ref=7`, superbloc 64,
  **1 tuile**, CDEF/restoration/filter-intra/edge-filter
  désactivés en séquence, loop filter 0, pas de
  screen-content-tools/intrabc/palette/segmentation/delta-q/
  qmatrix/superres/film grain/**alpha**, pas lossless, tx
  largest/select, dimensions ≤ 4096×4096, matrice BT.601/709
  (non spécifiée → 601). Tout le reste : **placeholder honnête
  raison=7, detail 72, jamais de faux pixel** ; tuile corrompue
  dans le sous-ensemble : raison=3 detail 72 ; budget dépassé :
  detail 33.
- **Corpus réel : 0/27 décodé, 27/27 refusés proprement** (et
  0/47 sur le corpus phase 1 complet, synthétiques inclus) :
  les AVIF réels activent filter-intra en séquence (27/27),
  CDEF (23/27) et deblocking (21/27), entre autres blocages.
  La v48 décode donc les AVIF du sous-ensemble contraint, pas
  encore les AVIF « réels » courants ; les prochains chantiers
  par impact sont filter-intra + edge-filter, CDEF, deblocking,
  multi-tuiles (briques B/C prouvées en réserve, non intégrées :
  voir le rapport). Preuve : `tests/avif/test_avif3.py`
  (MAE, refus, fuzz, wrapper, assemblage win64).
- **Défauts avif2 corrigés** (signalés par le chantier A) :
  PAETH à égalité choisit Left (spec), bords indisponibles
  construits selon l'autre bord (AboveRow constant = left[0],
  coin 128 sans bord). Le chemin v48 n'utilisait pas ces
  primitives, mais elles sont désormais spec.
- **Cache** : `RENDER_VERSION` 43 → **44** (pixels AVIF
  nouveaux) ; fenêtre de lecture 44 seule.

## Nouveautés v47

- **Perf JPEG turbo, bit-identique** (`RAPPORT-JPEG-TURBO.md`,
  `decoders.inc` + `jpeg-perf-v42.inc` + `jpeg-perf-v43.inc`) :
  extend et raffinement progressif sans branche, IDCT int32
  `vpmulld` avec garde débordement (repli int64 historique) et
  choix adaptatif par densité, cache du builder multi-symbole à
  clé exacte (spinlock, workers ≤ 4). Ratios mesurés A/B :
  baseline denom1 ≈ 0,62, denom2 ≈ 0,67–0,70, progressif
  denom4/8 ≈ 0,85 ; seule régression connue : progressif uni
  denom1 ≈ 1,05. Aucun pixel ne change : `RENDER_VERSION`
  reste **43**. Preuve : `tests/test_jpeg_turbo.py --base-dir
  <inc v46>` (corpus + crafted + fuzz, hash BGRA identiques).
  À valider sur le PC de Jerome (log, vignettes/s).
- **Socle AVIF phase 2, aucun pixel décodé** (`avif2.inc`,
  1 278 lignes, `RAPPORT-AVIF-PHASE2.md`) : entropie CDF
  adaptative spec AV1 8.2 exacte (10 655 symboles prouvés),
  prédiction intra DC/V/H/PAETH, identité/WHT 4×4, résidu+clip,
  YUV 4:2:0/mono → BGRA BT.601/709, porte de couverture
  `Avif2Coverage` (17 blocages). **0/27 fichiers AVIF réels dans
  le sous-ensemble visé, 0/27 décodé** (filter-intra séquence
  27/27, CDEF 23/27, deblock 21/27) : le placeholder honnête
  raison=7 reste la seule sortie AVIF. Corpus contraint
  `tests/avif/corpus_phase2/` (4 fichiers, masque 0, cibles du
  futur décodeur de tuile, régénérable par
  `gen_corpus_phase2.py`). Reste ~7 000 lignes (syntaxe de
  tuile, CDF par défaut, directionnels/CfL/palette, DCT/ADST,
  deblock/CDEF/restoration). Aucun pixel ne change :
  `RENDER_VERSION` reste **43**. Preuve :
  `tests/avif/test_avif2.py`.

## Nouveautés v46

- **Décodeur JP2/J2K maison** (`jp2.inc`, voie `2`, detail 70) :
  conteneur JP2 et codestream brut, par extension
  (`jp2/jpx/j2k/jpf/j2c/jpc`) ou signature (y compris JP2/J2K
  déguisé en `.jpg`), 5/3 lossless bit-exact et 9/7 lossy,
  tuiles multiples, progressions LRCP/RLCP/RPCL/PCRL/CPRL,
  couches, précincts, SOP/EPH, PPM/PPT, MCT RCT/ICT,
  quantification styles 0/1/2, 1 à 4 composants, profondeur
  1 à 16 bits, sous-échantillonnage par réplication.
  Échec = placeholder raison 3, detail `70 | étape<<8`
  (1 boxes, 2 SIZ, 3 COD/QCD, 4 tuile/SOT, 5 tier-2,
  6 MQ/EBCOT, 7 DWT, 8 MCT/couleur, 9 non supporté) ;
  variante non supportée (palette, RGN, >4 composants…) =
  retour 4, placeholder raison 7. JXL reste placeholder
  raison 7 detail 71, AVIF reste parse sans pixels.
  Validation : `tests/jp2/` — corpus 94 fichiers (lossless
  exact, lossy MAE ≤ 0,007), `sample.jp2` exact,
  `sample1.jp2` (2717×3701) MAE 0,0020 max 1, fuzz pages de
  garde sans crash ; limites honnêtes (styles codeblock
  bypass/reset/termall/vertically-causal implémentés mais non
  couverts par un encodeur disponible, PLM sauté, POC
  multi-segments réordonnant non prouvé) dans
  `tests/jp2/README-tests.md`.
- **GIF entrelacé petite hauteur corrigé** (PR #3) : les passes
  démarrant à `y >= hauteur` sont sautées (h=2,3 inclus) ;
  avant, une rangée hors image décalait toutes les suivantes.
  `tests/test_gif_decode.py` pixel-exact.
- **Revue sécurité** (PR #4, `RAPPORT-REVUE-SECU.md`) : `.scr`
  retiré de la table des formats (343 → **342 formats**,
  431 → **430 extensions** ; aucun pixel perdu, le ZX Spectrum
  SCR n'avait pas de décodeur), double-clic bloqué pour
  **104 extensions** exécutables/scripts (`securite.inc`,
  dernier point, casse ignorée, points/espaces finaux et flux
  ADS normalisés comme Windows ; refus journalisé,
  `ShellExecute` non appelé), `build.bat` durci fail-loud,
  tests portables clone-neuf, `.gitignore`, `LICENSE` MIT
  (**choix à confirmer par Jerome**).
- **Cache** : `RENDER_VERSION` 42 → **43** car les pixels
  changent (JP2 nouveau, GIF corrigé) ; les entrées 41/42
  sont rejetées, les vignettes sont redécodées une fois.

## Usage

1. Lancer `navigateur-vignettes-v67.exe` (voir Compilation).
2. Choisir un dossier dans l'arbre à gauche : les vignettes du
   dossier s'affichent en grille, **non récursif**, sans tri.
3. Molette : défilement ; **Ctrl+molette : zoom** des vignettes.
4. Glisser une vignette vers l'Explorateur : **copie** du fichier
   (drag and drop OLE maison, `CF_HDROP`, copie uniquement).
5. Double-clic : ouvre le fichier dans l'application associée
   Windows — **sauf** extensions exécutables/scripts, refusées et
   journalisées (voir Sécurité).
6. Journal : `navigateur-v56.log` à côté de l'exe (rotation à
   8 Mio vers `.log.old`) ; cache disque borné dans
   `cache-vignettes\`.

## Formats : reconnus ≠ décodés

- **Reconnus** (listés dans la grille) : **343 formats, 430
  extensions** (`formats.inc` ; `.nc` retiré et `.grp` ajouté
  en v53, G-code CNC, NetCDF via `.cdf`).
- **Décodés en natif maison** (pixels réels) : JPEG, PNG, GIF,
  BMP, TGA, PPM/PNM et famille Netpbm, QOI, IAF, GRA/Pi, TI,
  WebP lossless (VP8L) et lossy (VP8 intra), SVG, ANI/ICO/CUR,
  EPS (aperçu TIFF DOS), TIFF, PCX, PSD/PDD/PSB, PSP, DXF,
  **JP2/J2K**, **AVIF (sous-ensemble contraint ci-dessus
  uniquement)**, **JXL Modular 8 bits (sous-ensemble v56
  ci-dessus uniquement)**, XBM/XPM, WBMP, RAS, SGI, XWD, HDR,
  DDS, PCD,
  PES, MNG, PICT…
- **Reconnus sans décodeur** (placeholder, raison 7 au journal) :
  notamment AVIF hors sous-ensemble, JXL hors sous-ensemble
  Modular v56 (VarDCT/XYB/animation/16 bits…),
  HEIC/HEIF, JPEG XR/LS et les formats rétro rares. Le bilan des
  placeholders par raison/détail est journalisé à chaque dossier.

## Sécurité

- `.scr` a été **retiré** de `formats.inc` : sous Windows, un
  `.scr` (écran de veille) est un exécutable PE ; le lister
  exposait à l'exécuter au double-clic. Le format ZX Spectrum
  du même nom n'avait pas de décodeur : aucun pixel perdu.
- Défense en profondeur (`securite.inc`) : avant tout
  `ShellExecute`, le double-clic refuse **104 extensions**
  exécutables/scripts (`.scr .exe .com .bat .cmd .ps1 .msi .dll
  .vbs .js .jse .wsf .wsh .hta .cpl .jar .lnk .reg .inf .scf
  .url`, liste complète commentée dans le fichier), sur le
  **dernier point** du nom, **insensible à la casse**, points/
  espaces finaux et flux ADS ignorés comme Windows. Le refus est
  journalisé, rien n'est lancé.
- `.svg` reste ouvrable au double-clic (format image central) :
  ouvrir un SVG non fiable dans un navigateur peut exécuter du
  script — risque assumé et documenté.
- Le programme est en **lecture seule** sur les images : le seul
  glisser-déposer est une copie sortante.

## Compilation (Windows, NASM + GoLink)

Prérequis : **NASM** et **GoLink** installés et présents dans le
`PATH`. Vérification dans un terminal Windows, depuis le dossier
du projet :

```bat
where nasm
where golink
```

Si l'une des deux commandes ne répond pas : installer l'outil
manquant, ajouter son dossier au `PATH`, rouvrir le terminal,
puis revérifier. Aucune librairie de décodage à installer :
décodage 100 % natif maison, seules les DLL système Windows
sont liées (voir la ligne `golink` ci-dessous).

Compilation :

```bat
build.bat
```

Produit **`navigateur-vignettes-v48.exe`** dans le dossier du
projet (version synchronisée avec `APP_VERSION "v48"` dans
`main.asm`, source unique du titre et du log
`navigateur-v48.log`). `build.bat` contrôle d'abord
`where nasm` / `where golink` et s'arrête avec un message clair
si l'un des deux est absent du `PATH` ; il supprime ensuite
`main.obj`, `main.exe` et `navigateur-vignettes-v48.exe` avant
de compiler, pour qu'un ancien exe ne soit jamais pris pour le
résultat d'un build en échec (si l'exe v48 est encore là après
suppression, par exemple parce qu'il est en cours d'exécution,
le script s'arrête : fermer le navigateur, puis relancer).
Chaque étape est vérifiée **y compris le renommage final**,
`OK` seulement après succès complet, **code de sortie non nul**
en cas d'échec. Commandes exécutées par `build.bat` :

```bat
nasm -f win64 main.asm -o main.obj
golink /entry WinMain main.obj kernel32.dll user32.dll gdi32.dll shell32.dll comctl32.dll ole32.dll
ren main.exe navigateur-vignettes-v48.exe
```

`ole32.dll` ne sert qu'au glisser-déposer source OLE
(`OleInitialize`/`DoDragDrop`), `shell32.dll` qu'à
`ShellExecute` (double-clic, garde `securite.inc`) : aucun des
deux ne décode, et il n'y a pas de `gdiplus.dll`.

### Harnais Linux (preuves, pas l'exe Windows)

Les tests sous `tests/` tournent sous Linux avec Python 3 et
NASM : selon le test, revue statique de `main.asm`, simulation,
assemblage NASM win64, ou harnais ELF exécutant les mêmes
sources assembleur que l'exe. Le harnais Linux ne remplace pas
l'exécution Windows réelle : le test sur le PC de Jerome reste
la preuve finale.

## Cache et `RENDER_VERSION`

Le cache disque est versionné par `RENDER_VERSION`
(actuellement **57**). **Règle** : bumper `RENDER_VERSION` dès
qu'un changement modifie les **pixels** produits pour un même
fichier (décodeur corrigé/ajouté, redimensionnement,
placeholder, orientation) ; ne pas bumper pour une perf
bit-identique, la sécurité, le journal ou la documentation.
En v46 les pixels changent (JP2, GIF) : bump 42 → 43, fenêtre
de lecture resserrée à 43 seule. En v47 (perf JPEG
bit-identique + socle AVIF sans pixel) : aucun bump, le cache
43 reste valide. En v48 (pixels AVIF nouveaux) : bump 43 → 44,
fenêtre de lecture resserrée à 44 seule.

## Tests (clone neuf)

Une commande, sans chemin absolu ni corpus externe :

```sh
python3 tests/run_tests.py          # suite par défaut + assemblage NASM win64
python3 tests/run_tests.py --all    # tous les tests (rapport OK/ECHEC)
NASM=/chemin/nasm python3 tests/run_tests.py
python3 tests/jp2/test_jp2.py --samples --fuzz 600   # JP2 corpus+échantillons+fuzz
python3 tests/jp2/test_extra.py                      # JP2 cas transformés
```

Les tests de décodeurs qui exigent le corpus de référence de
Jerome lisent `NAV_CORPUS=/dossier` (défaut relatif
`tests/corpus-local`, absent d'un clone : ils échouent alors
proprement et sont hors suite par défaut). Les assertions de
version lisent `APP_VERSION`/`RENDER_VERSION` dynamiquement
dans `main.asm`.

## Licence

MIT — voir `LICENSE`. **Choix à confirmer par Jerome** avant
publication : le fichier est prêt, le changer (ou ne pas
licencier) reste sa décision.

---

## Historique des versions

# Navigateur de vignettes — v45 (capture molette + perf PNG)

Log : `navigateur-v45.log` (titre, log et exe en v45).
Cache rendu **gelé à 42**, inchangé.

**Capture molette corrigée à la source** : le watchdog v44
libérait en boucle la capture système de la scrollbar/OLE
(21 libérations dans le log v44, grappes à 16 ms) et cassait
le tracking scrollbar. v45 : plus aucune API capture dans le
code, watchdog supprimé, `SetCapture` au clic retiré (seuil
drag 4 px intra-fenêtre, `TrackMouseEvent`/`WM_MOUSELEAVE`
désarme le candidat), butées molette silencieuses (92 lignes
« molette bloquee » du log v44 étaient des fins de scroll
normales), anomalie hors butée journalisée 1 fois par épisode.

**Perf PNG grandes images** : le log v44 montre du
4096×4096 à 585 ms/PNG/thread (comfyui10, 6 vignettes/s) ;
profilage type ComfyUI : inflate ~88 %. Inflate
multi-symbole 10 bits (≤3 littéraux + match par entrée,
activation brut ≥256 Kio, Kraft complet, longueur moyenne
≤6 bits), Paeth/Sub Jacobi adaptatif. Bit-identique
(134/134 + 16/16 corpus, fuzz 600/600, page de garde).
A/B VM : ComfyUI 4096² ratio **0,66**, 1024² 0,70,
photo 1920×1080 RGB 0,68, RGBA 0,73, 4032×3024 0,66.
Projection : 585 → ~390–430 ms/PNG/thread, ~8,5–9/s.
Détail : `RAPPORT-PNG-PERF-V45.md`.

---
# Navigateur de vignettes — v44 (perf JPEG/PNG + cache)

Log : `navigateur-v44.log` (titre, log et exe en v44).
Cache rendu **gelé à 42** : les entrées v41/v42/v44 sont
acceptées, une nouvelle version ne vide plus le cache.

**JPEG baseline** (`jpeg-perf-v44.inc`) : table
multi-symbole 12 bits dans la boucle tail, dénominateur
≥4 et ≥512 MCU, repli v42 exact. Bit-identique.
A/B VM thumb 160 : dénom 8 ratio **0,62–0,71**
(4032×3024 q95 : 37,1→24,7 ms ; 6000×4000 :
42,9→28,2 ms), dénom 4 **0,82–0,84**. EXIF et
scaling DCT déjà présents ; dénominateur agressif
mesuré (PSNR −8 dB) non activé. Détail :
`RAPPORT-JPEG-V43.md`.

**PNG** : copie de matchs large/motif, inflate
ensure-32 + batch littéraux, codes longs canoniques,
défiltrate spéculatif Sub/Paeth. Bit-identique.
A/B VM : RGB 1000×707 ratio 0,87, 1600×1063 0,86,
1920×1080 0,82, RGBA 1920×1080 **0,68**, écran
0,21–0,31. Détail : `RAPPORT-PNG-PERF-V43.md`.

**Système** : workers = clamp(processeurs logiques,
1, 4), priorité BELOW_NORMAL, priorité visible aussi
petits dossiers, cache RAM 2048 vignettes/256 Mio,
store `FILE_ATTRIBUTE_TEMPORARY`. Le log v41 de
Jerome était dominé par PNG (32–77/s), JPEG déjà à
154–213/s agrégé.

---

# Navigateur de vignettes — v42 (perf JPEG + formats sample)

Log : `navigateur-v42.log` (titre, log et exe en v42,
`APP_VERSION` source unique). Cache rendu 42.

**Perf JPEG** (`jpeg-perf-v42.inc`, patch intégré) :
entropie combinée 25 bits, baseline boucle tail hors coin
DCT, progressif coefficients compacts + masque 64 bits
(PDEP/popcnt, raffinement en vrac hors coin), scan en
registres, budget par MCU/ligne, skipscan AVX2.
**Bit-identique** (hash BGRA, corpus 100/100, fuzz
400/400). Mesures A/B entrelacées VM, thumb 160 :
baseline ratio 0,91–0,99 (−1 à −9 %), **progressif
0,59–0,70** (1024×768 q90 : 13,66→9,46 ms ; 2048×1536
q98 4:4:4 : 9,86→5,82 ms). Thumb 320 progressif
0,61–0,83. Dénominateur agressif mesuré, non activé
(qualité). Détail : `RAPPORT-JPEG-PERF-V42.md`,
`tests/test_jpeg_perf_v42.py`.

**Nouveaux formats maison** (corpus sample Jerome) :
`formats1.inc` Netpbm P1–P7 (PBM/PGM/PPM/PAM/PNM),
XBM, XPM/PICON, WBMP, RAS, SGI, XWD (detail 50) ;
`formats2.inc` HDR Radiance, DDS (masques, BC1–BC5,
DX10 sauf BC7/BC6H refusés proprement), PCD Base,
PES miniature PEC, MNG première image, PICT premier
bitmap (detail 60) ; TIFF LZW + predictor 2 +
JPEG compression 7 strip unique, EPS texte refus
propre (detail 37, contexte 2). TGA/PSD/JPS vérifiés.
**JP2/JXL : placeholder honnête** raison 7, detail
70/71, plan chiffré `PLAN-JP2-JXL.md` (JP2 5–7k lignes,
JXL 8–12k, non implémentés). Dispatch v41 réparé :
PSD/PSP/PCX étaient injoignables par signature.
Bilan detail étendu 0–79. Preuves :
`tests/test_formats1_v42.py` (125 contrôles, fuzz
1220), `test_formats2_v42.py` (96/96, fuzz 360),
`test_formats3_v42.py` (TIFF/EPS, fuzz guard 692).

---

# Navigateur de vignettes — v41 (formats : PCX, PSD/PDD, PSP, DXF, BMP RLE, SVG texte)

Log : `navigateur-v41.log` (titre, log et exe en v41,
`APP_VERSION` source unique).

Corpus Jerome du 24/12 : PCX (Image3/Image5/chien_vole/
Image52/tete5), alegrebac.pdd, chat.psp, BMP 1bpp et RLE8
(IMAGE9/11, MAGE8, NEW-10/11), IAF (bitmap3/hwaku/IT020S/
IT023S/Wallp0), TB_000.GRA, club_p.gif, AUTRET1.DXF,
menu.svg. Nouveaux décodeurs maison assembleur :
`bmpfix.inc` (BMP 1/4/8/16/24/32, RLE8/RLE4, bitfields,
DIB12/40+, detail 39), `pcxpsd.inc` (PCX detail 41,
PSD/PDD/PSB composite brut/RLE/ZIP detail 42), `psp.inc`
(PSP couches/composite/miniature/JPEG, detail 43),
`dxf.inc` (DXF ASCII/binaire LINE/CIRCLE/ARC/POLYLINE/
TEXT, detail 40), SVG texte Noto Sans + stroke-dasharray
(menu.svg rendu). IAF : dword1=1 accepté (IT020S/IT023S),
BMP internes 4bpp/RLE4 décodés via bmpfix. TB_000.GRA
(noir uni légitime) et club_p.gif (transparent) décodaient
déjà. Preuves : tests/test_bmpfix_v41.py,
test_pcxpsd_v41.py, test_psp_v41.py, test_dxf_v41.py,
test_menu_svg_v41.py (pixel-exact corpus, fuzz guard).
Perf JPEG : chantier v42 séparé.

---

# Navigateur de vignettes — v40 (nearest-neighbor pixelisé)

Log : `navigateur-v40.log` (titre, log et exe en v40,
`APP_VERSION` source unique).

Jerome : « ani est flou, faut le garder pixelisé ». Cause :
`MakeThumb` redimensionnait tout en bilinéaire (ANI 32×32 →
160×160 lissé) et la peinture zoomait en `HALFTONE`.

**Règle v40** : rendu **plus-proche-voisin** si
`max(largeur,hauteur) <= 128` (petites images, icônes,
curseurs, sprites) **ou** extension `ani/ico/cur/gra/pi/iaf`
quelle que soit la taille (pixel art rétro). Upscale en
**facteur entier** maximal tenant dans la vignette
(32×32 → 160×160, blocs 5×5 nets ; 74×96 → 148×192 à
vignette 256), downscale nearest centré sans mélange.
Peinture : `StretchBlt` en `COLORONCOLOR` pour les cellules
pixel (drapeau entrée+380, persisté dans le cache), `HALFTONE`
inchangé pour les grandes photos, bilinéaire `MakeThumb`
inchangé au-delà du seuil. Cache disque : version de rendu
40 dans l'en-tête, les anciennes vignettes floues sont
rejetées et redécodées. Preuve : `tests/test_pixel_v40.py`
(blocs exacts, aucune couleur nouvelle, seuil, statiques).

---

## 1. IAF RLE, ANI/ICO/CUR, EPS/TIFF (`anieps.inc`)

`anieps.inc` (1672 lignes, pur) + dispatch par signature dans
`DecodeNativeAll`/`DecodeJpegEntry` (voies `I`/`X`), routes
`formats.inc` inchangées.

- **IT023.iaf 74×96, MDEV0204.iaf 400×240, tb0000.iaf 640×480**
  (« The Maid's Story », raison=2 en v38) : **IAF variante RLE** —
  même en-tête 12 octets que le LZSS Okumura (hiv007), mais
  **bit 31 du dword posé** = taille décompressée
  `dword & 0x7FFFFFFF`, charge utile en paires **(valeur,
  compteur)**, somme exacte, contenu BMP 8bpp palette 256.
  Bit 31 absent = LZSS historique inchangé. Refus detail=38.
- **Coca-Cola_wait.ani 32×32** (RIFF/ACON, 12 frames CUR 32×32
  4bpp) : **première frame** de `LIST fram`. **ICO/CUR** : plus
  grande entrée, DIB hauteur doublée XOR+AND, 1/4/8/24/32bpp,
  entrée PNG déléguée au décodeur PNG maison. Refus detail=36.
- **mclogo.eps 607×240** (PS 726567 o, aperçu TIFF à 726599,
  palette SPP=2 index+alpha) et **TIFF nu** : II/MM, strips,
  compression 1/PackBits, planar 1, photometric 0/1/2/3, bps
  1/4/8/16, alpha en dernier sample. LZW/JPEG/tuiles/planar 2/
  orientation≠1 refusés detail=37 (raison=3, plus raison=2 pour
  .tif). EPS sans aperçu TIFF : refus detail=37|1<<8.
- Preuves relancées en v39 : `tests/test_iaf_ani_eps.py` TOUT OK —
  référence Python indépendante pixel-exacte BGRA sur les
  5 fichiers + synthétiques (ICO 1/4/8/24/32bpp+AND, PNG,
  multi-entrées, CUR, ANI LIST INFO, TIFF MM RGB/gris1/palette4/
  RGBA16/PackBits/multi-strips, EPS), retours 2/3 capacités,
  **fuzz guard 965 cas** (mutations ciblées en-têtes + troncatures,
  pages PROT_NONE) 0 crash/timeout.

## 2. GRA Pi/JAST — fix débordement, 256 couleurs, .pi natif

- **MARU1.GRA 32×25, SB_001.GRA 480×296, MS_CUR.GRA 128×32,
  M_DAT.GRA 160×56, ST08.GRA 480×296** (+ SB_009.GRA 480×296
  référence, identique à la preuve PNG historique) : signature
  JAST à **offset variable** (commentaire terminé par 0x1A, en-tête
  au premier 0x00 : hdr@19/27/29 selon fichier), palette
  16 couleurs, flux Pi delta + move-to-front.
- **Fix allocation 1 page (régression v32)** : l'appelant `.gra`
  reprenait `rax` après `BudgetChargeEntry` (retour 1) et
  n'allouait qu'une page ; débordement dès indices+table > 4096 o
  (SB_001/ST08/SB_009 : 480×296). Allocation corrigée :
  **total + couleurs² octets** (indices + table delta), commenté
  dans `main.asm` (« NE PAS reprendre rax ici »).
- **256 couleurs** : profondeur 8 (palette 768 o, delta 8 bits,
  table 256×256), profondeurs 4/0xFF = 16 couleurs inchangées.
  **`.pi` natif** : route `N` dans `formats.inc`, même `PiDecode`.
- Preuves relancées en v39 : `tests/gra/test_gra_v39.py` TOUT OK —
  asm == référence Python sur les 6 fichiers réels, synthétiques
  delta-seul 21 cas (16/256 couleurs, 1×1..8192×1), en-têtes
  profondeur 8/0xFF/4 + spécifique 0/3/5 o, 9 paramètres invalides
  rejetés, fuzz flux 3000 cas + mutations/troncatures 402 cas
  (canaris intacts), pages de garde PROT_NONE 306 cas.

## 3. SVG linearGradient + clipPath + feGaussianBlur (`svg.inc`)

- **TrixieForRil.svg** (Inkscape, 3500×3500 : 20 linearGradient
  dont 3 référencés `userSpaceOnUse` avec héritage `href` des
  stops et du `gradientTransform`, 23 clipPath dont 6 référencés,
  1 filter `feGaussianBlur` stdDeviation 420,885 + clip sur la
  même forme ; rc=4 detail=6 en v38) : **rc=1** à tous les thumbs
  testés, moyenne vs librsvg 0,931/255 au thumb 256
  (0,05 % de pixels diff>32, max 55), 1,080 au thumb 160,
  1,815 au thumb 64.
- Implémenté : linearGradient fill/stroke (objectBoundingBox et
  userSpaceOnUse, gradientTransform, spread pad/reflect/repeat,
  stops, héritage href, repli couleur, sans stops = none) ;
  clipPath forme/groupe/use/svg/symbol/racine (union des enfants,
  intersection imbriquée à l'échantillon 4×4, clip-rule,
  transform, objectBoundingBox) ; feGaussianBlur chaîné (région,
  filterUnits/primitiveUnits, héritage href, isolation +
  composition, clip après filtre, transparent hors canvas).
  Références clip/filter invalides ignorées.
- Limites : pas de radialGradient/pattern/mask/markers/texte/
  image/style/animation/dasharray ; autres primitives de filtre,
  filtre imbriqué, clip/filter dans clipPath → detail 6 ; flou =
  3 boîtes séparables axe-alignées ; gradient dégénéré = dernier
  stop (spec SVG 1.1, librsvg diffère).
- `workNeeded` = **39 o/px + ~9,1 Mio fixes** (100×50 =
  9 259 520 o ; Trixie thumb 256 = 11 620 224 o). Vérifié côté
  appelant : thumb clampé 64..256, donc sortie ≤ 256×256 et
  workNeeded ≤ 11 620 224 o < buffer work initial 16 Mio
  (pix initial 4 Mio > 256×256×4) — aucun grow en pratique ;
  `GrowBuffer` suit de toute façon (arrondi 1 Mio, plafond
  512 Mio, retour 3 → grow → réessai, voie V bornée à 2 essais
  ce qui suffit : au plus un des deux buffers peut manquer).
- Preuves relancées en v39 : corpus **96 cas** (15 nouveaux
  gradient/clip/filter), `tests/svg/test_svg.py` TOUT PASSE
  (59 comparés à la référence, pire diff moyenne 0,647/255,
  fuzz intégré 600 cas 0 crash), `tests/svg/test_fx_librsvg.py`
  TOUT PASSE (gradient/clip ≤ 0,59/255, flou ≤ 2,28, groupe
  3,61). Fuzz agressif gradient/clip/filter de la campagne
  d'origine : 2 928 + 3 228 cas, 0 échec (voir
  `tests/svg/README-tests.md`).

## v38 — Glisser-déposer vers une autre application

Glisser une vignette sélectionnée vers l'Explorateur, un navigateur,
un éditeur d'images, etc. : drag source OLE écrit à la main en
assembleur (`dragdrop.inc`), format **CF_HDROP** (chemin UTF-16),
effet **copie uniquement** (jamais de déplacement, lecture seule).
Seuil de 4 px avant démarrage : clic simple, sélection et
double-clic intacts. Échap annule pendant le glisser, curseurs OLE
par défaut. Sélection simple existante => un fichier par drag.
`ole32.dll` importé uniquement pour `OleInitialize`/`DoDragDrop`,
jamais pour décoder. Log : `navigateur-v38.log`, lignes `drag :`.
Scroll molette proportionnel au delta, au pixel (un cran = 3 lignes,
molettes haute résolution fluides, reste conservé), Ctrl+molette
zoom accumulé par cran, focus grille dès le survol sans clic.
Preuves : `tests/test_drag_v38.py` (harnais ELF : seuil,
QueryContinueDrag Échap/drop, format HDROP, duplication GetData,
énumération de format, QueryInterface).


## v37 — Log versionné

Le journal s'appelle désormais `navigateur-v37.log` à côté de l'exe
(numéro de version dans le nom, un fichier par version, aucun écrasement
entre versions). Au-delà de 8 Mio au démarrage, il est renommé en
`navigateur-v37.log.old` et un nouveau log commence.

## v36 — Fix corruption VP8 violet

**Cause prouvée** : au macrobloc skippé (`mb_no_skip_coeff=1`,
encodeurs méthode 0/1/2), le reset des contextes d'entropie
oubliait le contexte Y2 (index 8) ; le contexte périmé
désynchronisait les tokens, chroma violette. Correctif une
ligne dans `vp8.inc` (reset 0..8). Corpus élargi 275 fichiers
libwebp (partitions 1/2/4/8, segments, qualités 0–100, méthodes
0–6, dimensions non multiples de 16, alpha) : 49 corrompus
MAE 11–82 avant, **max MAE 0,067 après**, fuzz 600 mutations
0 crash/timeout.

# Navigateur de vignettes — v35 (WebP lossy VP8 maison)

**Décodeur VP8 keyframe intra complet, 100 % assembleur Haswell,
aucune librairie** (`vp8.inc`, ~3 800 lignes + 3 tables de
probabilités RFC 6386) : boolean decoder, en-têtes frame,
segmentation (quantificateurs et loop filter par segment, absolus
ou delta), quantificateurs DC/AC/Y2/UV, modes intra 16×16
(DC/V/H/TM) et 4×4 B_PRED (10 modes), chroma 8×8, coefficients
DCT/WHT avec probabilités contextuelles et mises à jour,
partitions token 1/2/4/8, loop filter normal + simple,
YUV420→BGRA (chroma bilinéaire 9/3/3/1, BT.601 limité fixe),
**alpha ALPH** brut ou VP8L (en-tête VP8L synthétisé, canal vert,
filtres aucun/horizontal/vertical/gradient), VP8X. Animation
toujours placeholder raison=7 ; AVIF toujours phase 1 sans pixels.
Budget dur v32 respecté (charge par rangée de macroblocs, modes
et reconstruction ; dépassement = raison=3 detail 33). Alpha
illisible = image livrée opaque, detail 35 ; en-tête VP8
invalide = detail 34.

**Preuves** (harnais ELF, mêmes sources que l'exe) : corpus
libwebp/Pillow 45 fichiers (qualités 0–100, 1×1 à 640×480,
photo/gradient/bruit/gris/alpha) — MAE RGB ≤ 0,10 partout,
max ≤ 10 sur synthétique saturé (écart = upsampling chroma
bilinéaire vs fancy libwebp, pas la reconstruction VP8 : gris
MAE 0,004 max 1) ; **alpha exacte** (MAE 0) sur ALPH VP8L et
sur ALPH brut synthétique filtres 0/1/2/3. Classification WebP
19/19 (lossy et lossy+alpha décodent désormais, animation et
tronqués toujours raison=7, VP8L inchangé). Fuzz guard pages
(PROT_NONE) 1 200 mutations/tronctions : 0 crash, 0 timeout.
Budget forcé petit : refus propre detail 33. Perf indicative
CPU partagé : 160×120 ≈ 2,2 ms, 640×480 ≈ 24–54 ms selon qualité.

# Navigateur de vignettes — v34 (perf PNG/JPEG, qualité inchangée)

**Profilage mesuré d'abord** (corpus photo synthétique 640×480 /
1920×1080 / 4000×3000, harnais ELF, CPU partagé : ratios indicatifs,
absolus non transposables au i5-4590). PNG : le goulot n'était pas
l'inflate (Huffman 10 bits déjà) mais **Paeth scalaire par octet
(~70 % du temps)**, filtres Sub/Average/Paeth scalaires, conversion
scalaire. JPEG : entropie 70–95 %, IDCT déjà scalé 1/1–1/8 AVX2,
couleur AVX2 déjà optimale ; mais l'entropie décodait tous les AC
même hors coin DCT utile, et le progressif payait un appel par
coefficient de raffinement.

**v34 PNG** : filtres Sub/Average/Paeth par pixel en 4 lanes int32
VEX128 (bpp 3/4, queue scalaire), conversion BGRA AVX2 (RGB 4 px/itér,
RGBA 8 px/itér), HuffBuild par comptage 1 passe, refill inline,
copie match 32/16 o. Budget symboles v30 inchangé (hunk amorti écarté,
gain mesuré neutre). **Pixel-exact** : corpus synthétique + 134 fichiers
corpus existant × vignettes 160/256 identiques octet à octet.

**v34 JPEG** : skip AC baseline hors coin n×n (consommation des bits
sans receive/extend/déquant/store), raffinement DC+AC progressif en
registres inline, skip des scans progressifs en dénominateur 8 (seul
DC utile), bitstream aligné à gauche, zéroïsations réduites.
**Bug existant corrigé** : le raffinement AC progressif produisait des
pixels faux ; MAE vs Pillow améliorée sur 20/20 fichiers progressifs
du corpus (ex. samp_411 3,65→0,73), aucun pire. Baseline pixel-exact.
Dénominateur agressif (qualité réduite) prototypé puis **écarté** :
qualité inchangée.

**Mesures avant→après, même corpus, vignette 256, médianes ms** :
PNG 640×480 26,4→11,3 (2,3×), 1920×1080 159→72 (2,2×),
4000×3000 978→422 (2,3×). JPEG baseline 640 4,0→4,0, 1920×1080
18,3→12,9 (1,4×), 4000×3000 123→59 (2,1×) ; progressif 1920×1080
72,8→44,5 (1,6×), 4000×3000 340→49 (6,9×, skip denom 8).
Fuzz mutations PNG/JPEG 600 cas : 0 crash, 0 timeout.
Test Jerome sur Tmp/photos = preuve finale des ratios sur Haswell.

# Navigateur de vignettes — v33 (DWORD octets lus/écrits, crash v32 corrigé)

**v33, d'après le log v32 : EXCEPTION C0000005 lecture, offset
0x5682, fichier `Sanstitre-1_....webp`, rax=base du buffer fichier,
rcx=0x3E00000.** Désassemblage : l'offset n'est pas dans le décodeur
WebP mais dans `DecodeNativeAll.svgscan`, le scan de signature SVG
(`cmp byte [rax+rcx],'<'`) avant tout routage WebP. Cause exacte :
`OpenHeadReuse` relisait en **qword** le compteur d'octets lus que
`ReadFile` écrit en **DWORD**, sans zéroter le slot de pile. Le haut
de pile sale laissait une longueur de tête astronomique ; le scan
cherchait `<` bien au-delà des 32 octets lus, jusqu'au bout de
l'allocation du buffer (62 Mio), faute en lecture. Intermittent
selon le contenu résiduel de la pile, d'où des plantages sur des
fichiers sains de formats variés.

Correctif : les 6 sites `ReadFile`/`WriteFile` dont le compteur est
relu (cache load/store, lecture complète, `ReadHead`,
`OpenHeadReuse`, `ReadRestReuse`) zéroent le slot avant l'appel et
relisent en 32 bits ; bornes défensives (tête clampée à la demande,
scan SVG borné dur à 32) ; retours BOOL stockés/testés en 32 bits ;
lecture courte en lecture complète = échec. Preuves :
`tests/test_dword_outparam_v33.py` (statique + simulation garde :
ancienne logique SIGSEGV, nouvelle propre + fuzz WebP garde
1 450 cas tronctions/bit-flips, 0 crash), classification WebP
19/19, budget v32 0 échec.


**v32, d'après le log v31 génération 24, dossier `profiles` : 72
reconnus, 68 décodées, 1 échec PNG, 3 workers actifs indices 45/64/69
depuis ~4,9 s, log coupé sans watchdog BLOQUE, perf, bilan ni
EXCEPTION.** Honnêteté d'abord : la cause exacte de ces 3 fichiers
n'est **pas prouvée** (ni noms ni phases dans le log v31 ; départs
quasi simultanés expliqués par la réclamation des 3 derniers fichiers
dans les ~100 premières ms, pas forcément un verrou commun). Pistes
restantes : décodage long, lecture lente/bloquée depuis le stockage
cloud `O:\!!_cloud2022`, MakeThumb/GDI, CacheStore, processus tué ou
fastfail. Diff v30→v31 revu : aucune régression JPEG directe (PNG +
voyant/watchdog seulement).

Cause de crash **prouvée au harnais guard** (pages PROT_NONE) :
`JpegHuffBuild` ne validait pas Kraft. Un DHT sur-souscrit (ex. 255
codes de longueur 1) faisait écrire le lookahead à
`code << (10-len)` hors de la table Huffman de 4 Kio : corruption du
work buffer, SIGSEGV avec work borné. Corrigé : validation Kraft,
échec propre detail 22. Non prouvé comme cause des 3 fichiers
`profiles` (probablement des JPEG réels).

v32 :
1. **Budget dur par fichier pour TOUS les décodeurs** (JPEG, PNG,
   GIF, BMP, TGA, PPM, QOI, IAF, GRA, TI, WebP VP8L, SVG, parse
   AVIF) : 300 M d'unités + deadline rdtsc ~3 s, partagé par worker
   entre cache/lecture/EXIF/complet/retries/routes. Dépassement =
   placeholder raison=3, **detail 33** journalisé + bilan (PNG garde
   son detail 32 spécifique). Charges par bloc/segment/ligne/groupe/
   élément/boîte selon le décodeur.
2. **`en cours` nom + phase par worker** (`cache-load`, `lecture`,
   `decodage`, `vignette-GDI`, `cache-store`, `termine`), idem lignes
   watchdog BLOQUE. Au prochain blocage, le log dit fichier + phase.
3. **LogLine borné** : spin court puis Sleep(1) ~200 ms puis abandon
   de la ligne (avant : spin infini, un thread mort en tenant le
   verrou gelait workers et watchdog).
4. **Handler durci** : écriture minimale immédiate (chaîne constante,
   longueur fixe, avant garde/formatage), Vectored Exception Handler
   codes fatals seulement, ExitProcess après rapport (plus de
   CONTINUE_SEARCH/WER suspendu), réserve pile 64 Kio conservée,
   second fautif attend borné puis sort. Limite honnête : un fastfail
   (0xC0000409, corruption de tas) peut contourner tout handler par
   construction Windows ; la couverture est alors budget + watchdog
   nom/phase.
5. **Cache store diagnostic** : `stores=0` partout en v31, échec
   silencieux. Premier échec journalisé (étape + GetLastError),
   compteur `storeFails` au perf, désactivation session après 8
   échecs. Explique les cache hits nuls générations 15-21 (dossiers
   jamais mis en cache).
6. **Noms non-ANSI `????`** (erreurs ouverture 123 génération 11) :
   chemin construit avec le nom court 8.3 `cAlternateFileName` si le
   nom ANSI contient `?`. Limite : affichage en nom court, dossiers
   non-ANSI non entièrement corrigés (refonte Unicode hors périmètre).
7. **Diagnostic décodeur `diag=`** dans la ligne échec (PNG : pos +
   type de chunk ; JPEG : pos + marqueur), pour trancher les échecs
   PNG massifs (inflate/pré-IDAT/huffman) sans les fichiers de Jerome.
8. **Bornes source natif** : BMP palette/données, PPM ParseInt et
   données, QOI/TGA curseurs, GRA en-tête, dispatch signatures —
   lectures hors fichier supprimées.

Preuves harnais Linux (même code assembleur, aucune exécution
Windows réelle côté développement, test chez Jerome = preuve
finale) : fuzz JPEG guard+timeout 1840 cas 0 échec
(`tests/jpeg/fuzz_jpeg.py`), budget tous décodeurs
(`tests/test_budget_v32.py`, budget minuscule et deadline dépassée
→ detail 33 partout, AVIF code 33), non-régressions JPEG 35/35,
PNG budget 15/15, captures 11/11, WebP 19/19, SVG tout passe,
AVIF 47/47 + 30/30.


**v31, d'après le log v30 dossier `Tmp` : 2 workers bloqués 46 s+ sur
des captures PNG 1920x1050, voyant clignotant indéfiniment.** Budget dur
par fichier dans inflate et récupération PNG (dépassement = raison 3,
detail 32), longueur IDAT bornée au fichier, CRC32 par table. Voyant :
clignote seulement avec progression, jaune fixe en attente, rouge fixe
si blocage déclaré, vert fixe terminé. Watchdog : déclaration unique,
rappels 60 s, fermeture bornée ExitProcess. Fuzz PNG 2000 cas timeout
par cas : 0 blocage. Aucune exécution Windows réelle côté
développement : le test sur le PC de Jerome reste la preuve finale.


**v27, d'après le log v26 dossier `Tmp` (145 reconnus, 45 décodées,
100 placeholders, 8 échecs journalisés seulement, peinture moy 18 ms
max 169 ms). Aucune exécution Windows réelle côté développement :
preuves par harnais Linux (même code assembleur), le test chez Jerome
fera foi.**

1. **Bilan placeholders par génération** dans le log perf : total,
   raisons 0-7, sous-codes raison 3, top 12 extensions + autres.
   Agrégation par scan des entrées état=2 au moment du perf (aucun
   coût chemin chaud). Exemple de lignes attendues sur Tmp :
   `bilan placeholders : total=100 raisons 0=0 1=0 2=… 3=… 7=…` puis
   `bilan placeholders par extension : .png=… .webp=… .avif=… …`.
2. **PNG captures raison=3** : corpus `tests/png` 96 variants
   (palette 1/2/4/8, gris 1/2/4/8/16, gris+alpha, RGB/RGBA 8/16,
   Adam7, APNG, tRNS, filtres 0-4, IDAT multiples/vides, iCCP et
   ancillary, zlib stored/fixed/RLE/fenêtres réduites/sync-flush,
   captures 1366×768 à 3840×2160) : **95/96 pixel-exacts diff=0
   contre Pillow + 1 sémantique** (tRNS gris ignoré, alpha=255).
   Bug réel trouvé et corrigé : **IDAT vide intercalé rejeté**
   (`PngNextByte` relisait le CRC comme en-tête de chunk). Sans les
   fichiers de Jerome, la cause des 5 captures n'est **pas prouvée** :
   le log v27 journalise `detail=` PNG (sous-code | profondeur<<8 |
   type<<16 | entrelacé<<24 ; 1=chunks 2=IHDR/IDAT absent 3=zlib
   4=inflate 5=filtre 6=EOF-IDAT 7=huffman) sur chaque échec et dans
   le bilan raison 3.
3. **WebP lossy `ajimg-141922.webp` raison=3 → 7** : le dispatch ne
   testait que le premier chunk ; un VP8X+ALPH+VP8 partait au décodeur
   VP8L qui refusait (raison 3). Retour décodeur 4 = sans décodeur →
   raison=7 (VP8, VP8X+VP8, animé ; flag animation VP8X immédiat).
   Prouvé `tests/webp/test_classif.py` 9/9. Décodeur VP8 lossy maison :
   plan chiffré dans `PLAN-AVIF-WEBP.md`, pas de faux décodeur.
4. **AVIF `erreur=3`** = bornes de boîtes. Padding final <8 octets
   toléré (fin de fichier et de boîte parente) ; diagnostic journalisé
   `boite=… pos=… taille=… fin=…`. 30 cas limites
   `tests/avif/test_v27.py` (padding, boîtes inconnues, brands
   mif1/miaf/msf1/avis, pitm/iref v1, extent_length=0, alpha),
   accord complet avec la référence Python.
5. **Peinture** : invalidations complètes redondantes supprimées par
   signature visible (cellules visibles terminales + plage) ; les
   cellules visibles restent repeintes en partiel (dirtyRect 16 ms),
   coalescence 96 ms et filet 500 ms conservés, peinture finale
   complète unique garantie. Compteurs dans le log :
   `perf peinture : N peintures (pleines=… partielles=…
   supprimees=…), moy … us, max … us`. Modèle événementiel
   `tests/paint_sim.py` : invalidations complètes 16 → 2 sur le
   scénario Tmp (Windows fusionne avant WM_PAINT ; compte réel à
   confirmer chez Jerome). rcPaint +12 (v25) inchangé.

# Navigateur de vignettes — v26 (AVIF maison phase 1)

**v26 : parseur AVIF 100 % assembleur maison (`avif.inc`), aucun pixel
décodé à ce stade.** Jerome a refusé libdav1d (« AVIF maison, on prend
le temps »). Phase 1 : conteneur ISOBMFF complet (ftyp/meta/pitm/iinf/
iloc v0-v2/iprp/ipco/ispe/av1C/ipma/iref alpha, extents contigus,
construction idat) + parseur OBU AV1 (sequence header, frame header
intra complet jusqu'au film grain, localisation des tuiles). Les deux
dispatchs reconnaissent le brand avif/avis, lisent le fichier entier
borné, journalisent une ligne `avif : WxH depth=… chroma=… item=…
obu=… tuiles=…` puis placeholder raison=7 honnête. HEIC/autres ftyp :
comportement v25 inchangé. Preuve : harnais Linux `tests/avif`
(corpus 47 fichiers réels libaom + synthétiques, 36 corruptions,
300 fuzz, accord complet avec un parseur Python de référence,
extraction d'item byte-exacte). Phases restantes (entropie CDF, intra,
transforms, loop filters, couleur/alpha) : voir `PLAN-AVIF-WEBP.md`.
Aucune vignette AVIF ne sera affichée avant preuve pixel-exacte.

# Navigateur de vignettes — v23 (faux blocage watchdog corrigé)

**v23 : le « watchdog BLOQUE » v22 sur `InstantUpload\downloads`
était un faux positif.** Preuve : 527 vignettes décodées en 1484 ms
dans la même génération, aucun worker réellement gelé 10 s. Cause :
`lastProgressVal/lastProgressTick` n'étaient jamais réinitialisés au
changement de dossier alors que les compteurs de progression le sont ;
le tick de l'ancien dossier survivait et déclenchait l'alerte.
Correctif : réinitialisation du watchdog à chaque génération.

En plus, durcissement anti-amplification issu de l'audit des boucles :
signature RIFF/WEBP et ftyp AVIF/HEIC reconnue explicitement dans les
deux dispatchs, placeholder immédiat raison=7 (7=webp/avif sans
décodeur), jamais envoyée à un décodeur ; plafond de scans SOS JPEG
(baseline 1, progressif 64) ; plafond 64 Mpx JPEG/PNG/GIF et taille
d'image GIF re-testée ≤16384. Aucune boucle infinie trouvée dans les
décodeurs : partout le pointeur avance ou un compteur borne.

# Navigateur de vignettes — v22 (peinture réparée)

**v22 : correctif du bug peinture v21 (0 peinture réussie, images
décodées jamais affichées).** `PaintGrid` appelait `BeginPaint` sans
recharger `rcx` après `SendMessageA(hwndNames)` : registre volatil relu
après un appel, hwnd quelconque, hdc invalide,
`CreateCompatibleBitmap` en échec à chaque peinture. Défaut latent dès
la v20, masqué par la valeur résiduelle de `rcx`. Correctifs : `rcx`
rechargé, gardes hdc/dimensions, état double buffer nettoyé après
échec, retry par le timer 500 ms, log d'échec avec code erreur et
dimensions. Échecs vignettes instrumentés (raison 1=ouverture
2=signature 3=décodeur 4=buffer 5=vignette 6=lecture, erreur système,
dimensions source, signature) et repli signature pour les `.jpg` qui
sont en fait PNG/GIF. Bornes gros dossiers v21 conservées.

# Navigateur de vignettes — v21 (gros dossiers bornés, watchdog)

**v21 : correctif du plantage sur `O:\!!_cloud2022\InstantUpload\Camera`
(9315 images reconnues, log arrêté sans ligne EXCEPTION ni perf).**

Cause prouvée dans le code v20 : la phase 2 des workers décodait les
9315 vignettes et conservait 9315 HBITMAP sans aucune borne
(~680 Mio de pixels à 160×120, quota GDI par processus ~10 000 objets
approché), et le cache disque était écrit sans borne pendant la session
(~650 Mio, borne 512 Mio seulement vérifiée au démarrage). Le handler
d'exception v20 (wsprintf sur pile, toujours le fichier du thread 0,
aucun module/offset) pouvait lui-même échouer sans laisser de ligne,
et aucun watchdog ne distinguait gel, crash et fermeture.

Corrections v21, toujours 100 % assembleur, aucun tri, ratio préservé,
aucune librairie de décodage, imports des mêmes DLL (ajouts :
`GetCurrentThreadId`, `VirtualQuery`, `ExitProcess` côté kernel32,
`GetScrollInfo` côté user32 ; shell32 = `ShellExecute` seul) :

- **Fenêtre de décodage bornée** : dossier ≤ 1024 images = décodage
  intégral comme v20 (perf inchangée) ; au-delà, visible +
  préchargement, fenêtre ≤ 1536 entrées, visibles décodées d'abord.
  Workers persistants réarmés au scroll/redimensionnement.
- **Cache RAM vignettes borné** : 1024 HBITMAP / 160 Mio maximum,
  éviction hors fenêtre (thread UI, jamais concurrent de la peinture),
  re-décodage via cache disque au retour sur la zone.
- **Cache disque borné en session** : stores suspendus à 512 Mio
  (journalisé une fois), décodage continue.
- **Handler d'exception durci** : buffer statique préalloué, formatage
  manuel borné, aucun verrou/allocation/wsprintf, cadre pile minimal,
  garde de réentrance, une seule `WriteFile` non bufferisée. Ligne
  `EXCEPTION code=… adresse=… moduleBase=… offset=… acces=R/W/X@…
  thread=… slot=… rip/rsp/rax/rcx/rdx=… fichier=…` + les 4 fichiers
  en cours par thread. Limite honnête : un fastfail Windows
  (corruption de tas) contourne ce handler par construction ; le
  watchdog couvre alors la localisation.
- **Watchdog** : heartbeat log toutes les 5 s pendant le décodage
  (compteurs, visibles), alerte `watchdog BLOQUE` après 10 s sans
  progrès avec les fichiers en cours par thread ; démarrage/arrêt des
  workers et fermeture propre journalisés.
- **Log sérialisé** par spinlock (les `WriteFile` concurrents sur le
  même handle écrasaient des lignes), abandonné dès qu'une exception
  est en cours pour ne pas écraser la ligne EXCEPTION.
- **Scroll** : position du thumb en 32 bits via `GetScrollInfo`
  (`SIF_TRACKPOS`) ; v20 lisait le HIWORD 16 bits, plafond 65 535 px
  pour un scroll max de 371 919 px sur Camera.
- **Bornes partout** : chemins ≥ 260 caractères ignorés et comptés
  (v20 : `lstrcatA` sans borne écrasait le `WIN32_FIND_DATA` sur la
  pile au-delà de ~275 caractères), capacité 16 384 entrées dépassée
  comptée et journalisée, index cache anti-livelock borné, échecs
  GDI (double buffer, `GetDC`, `SetDIBits`) en placeholder/sortie
  propre avec réessai, fichiers taille 0 (`.pending-*`) en placeholder
  comme avant.

Test chez Jerome : lancer `navigateur-vignettes-v21.exe`, ouvrir
`O:\!!_cloud2022\InstantUpload\Camera`, attendre le voyant vert
(fenêtre initiale seulement, ~271 vignettes à 5 colonnes), maximiser,
restaurer, tirer l'ascenseur jusqu'en bas, remonter, changer de
dossier pendant un décodage, fermer. Log attendu : workers démarrés,
`watchdog` toutes les 5 s pendant le décodage, une ligne `perf`,
aucune éviction avant ~1024 vignettes prêtes, fermeture journalisée.
En cas de plantage : renvoyer `navigateur-v37.log` complet, la ligne
`EXCEPTION` (ou le dernier `watchdog BLOQUE`) désigne le fichier.

Limite honnête : v21 assemblée et liée sous Linux (NASM + ld mingw),
imports PE et désassemblage vérifiés, décodeurs inchangés au pixel
(harnais) ; non exécutée sous Windows réel avant le test de Jerome.

---
# Navigateur de vignettes — v19 (débit maximal, décodage 100 % natif)

**v19 : optimisation du nombre de vignettes/seconde, aucun tri.**
Objectif 200/s. Optimisations : Huffman JPEG/PNG lookahead 10 bits packé,
refill bitstream 32 bits (JPEG/PNG/GIF), décodeur de bloc JPEG baseline et
AC progressif en registres, conversion YCbCr->BGRA spécialisée sans appel
par pixel, IDCT réduite n=2 directe, déquantification progressive limitée
au coin utile, défilter PNG spécialisé (Up AVX2), copie LZ77 `rep movsb`,
palette GIF BGRA préconvertie, redimensionnement sans division par pixel
(table X + bilinéaire SWAR, identité = copie AVX2), une seule ouverture
source (tête EXIF puis reste dans le même handle), buffers fichier
réutilisés par thread, cache lu en une `ReadFile` et écrit en une
`WriteFile` directe depuis le BGRA (aucun `GetDIBits`), chemin cache en
hex manuel, peinture partielle pendant le chargement (cellules sales
seulement), EXIF 160 px acceptée jusqu'à 256 px de vignette.
Instrumentation : µs/vignette et vignettes/s par voie
(cache/exif/jpeg/png/gif/natif) dans `navigateur-v37.log`.

Verdict 200/s honnête : cache disque et EXIF sur SSD largement au-dessus ;
JPEG 12 Mpx sans EXIF en première ouverture proche mais non garanti selon
texture/qualité ; gros PNG photographique et progressif lourd en dessous.
Aucune librairie annexe de décodage, ordre de base du dossier, ratio
préservé, 340 formats reconnus, correction bandes GRA/IAF conservée.

---
# Navigateur de vignettes — v18 (décodage 100 % natif maison)

**v18 : plus aucun décodage par librairie annexe.** GDI+ et le fournisseur
shell de vignettes sont supprimés du chemin de décodage (imports PE vérifiés :
aucun `gdiplus.dll`, aucun `ole32.dll`). Windows ne sert plus qu'à la
fenêtre, aux fichiers, aux threads et au dessin final du bitmap
(`shell32.dll` uniquement pour `ShellExecute`, le double-clic).

## Compte honnête des formats
- **340 formats reconnus** (extensions filtrées, images uniquement,
  non récursif, aucun tri : ordre d'énumération du dossier).
- **11 formats distincts décodés nativement en assembleur maison** :
  JPEG (baseline + progressif, DCT scaling 1/2, 1/4, 1/8, IDCT entière),
  PNG (inflate maison + filtres + Adam7), GIF (LZW, entrelacé),
  BMP/DIB, PPM, PGM, TGA, QOI, IAF, GRA (Pi), TI PIC.
  Décodage aussi par signature si l'extension est trompeuse (JPEG/PNG/GIF).
  APNG : première image via le décodeur PNG.
- **Reconnus mais placeholder discret** tant qu'aucun décodeur maison
  n'existe : WebP, AVIF, HEIC, JPEG XL, TIFF, ICO, EMF, RAW, PSD, etc.
  340 reconnus ne veut plus dire 340 décodés.

## Vitesse (objectif 200 vignettes/s)
- **Cache disque persistant** `cache-vignettes\` à côté de l'exe
  (clé chemin+taille+date+taille vignette, BGRA brut validé, borne
  512 Mio avec purge au démarrage) : réouverture quasi instantanée.
- **Vignette EXIF embarquée** décodée par le décodeur JPEG maison quand
  elle suffit en taille, sinon JPEG complet avec DCT scaling.
- Buffers réutilisés par thread, zéro allocation par vignette dans les
  chemins chauds (cache/EXIF/JPEG), hash d'extensions pour le scan,
  peinture sans appel par cellule superflu.
- **Instrumentation log** : temps par phase (cache, décodage,
  redimensionnement, store) en µs/vignette, compteurs par voie
  (cache/exif/jpeg/png/gif/natif), histogramme de décodage, peinture
  moyenne/max, et ligne « objectif 200/s » avec le budget de
  20 000 µs/vignette/thread.
- Correction v18 : bandes arc-en-ciel GRA/IAF (pondération bilinéaire de
  la ligne du bas corrigée ; décodeurs GRA/IAF vérifiés exacts au pixel
  contre les PNG de preuve).

Limites connues v18 : pas de rotation EXIF, chroma JPEG au plus proche
(léger écart possible sur textures fines), IDCT scalaire (pas encore
AVX2), WebP/AVIF/HEIC/JXL en placeholder.

---
# Navigateur de vignettes — assembleur x64, Haswell uniquement

Mini-Explorateur ultra rapide : **arbre de dossiers à gauche** (TreeView natif,
expansion paresseuse), **grille de vignettes uniquement** à droite, rien d'autre.
Lecture seule, les fichiers ne sont jamais modifiés.

## Usage
Lancez `navigateur-vignettes-v6.exe`. Il scanne `E:\pnperso` au démarrage.
**Affichage non récursif, point** : seuls les fichiers du dossier sélectionné
sont affichés, jamais ceux des sous-dossiers. Cliquez un dossier dans l'arbre
pour charger sa grille. Molette = défilement, Ctrl+molette = taille des
vignettes (64 à 256 px), clic = sélection, double-clic = ouvrir dans la
visionneuse par défaut. Case « Noms » (nom sous chaque vignette). Voyant en
bas à droite : orange clignotant pendant le travail, vert quand terminé.
Journal `navigateur-v37.log` à côté de l'exe, avec les mesures de performance ;
en cas de plantage, renvoyez-le complet.

## Formats : 337 formats image distincts, 423 extensions (v6)
**Images uniquement.** Tout ce qui n'est pas un format image est ignoré et
n'apparaît pas dans la grille, même pas sous forme d'icône : vidéo, audio,
Office/documents, PDF, archives, polices, 3D/CAO, exécutables/DLL, liens,
paquets et images disque ne sont pas dans la table. **Aucun repli icône** :
si une image ne peut pas être décodée en vignette, un placeholder discret
(rectangle gris, nom si affiché) prend sa place, jamais une icône système.
La voie S est strictement `SIIGBF_THUMBNAILONLY` : échec = placeholder.

Compte honnête : **337 formats distincts** (variantes et versions d'un même
format comptées une fois, comme demandé) pour **423 extensions** reconnues.
Trois voies de décodage :
- **N — décodeur natif assembleur** (11 formats) : BMP/DIB, PPM/PGM,
  TGA (brut et RLE), QOI réellement décodés ici ; les autres extensions N
  retombent sur la voie S.
- **G — GDI+** (8 formats) : JPEG, PNG, GIF, TIFF, EMF/WMF, ICO/CUR,
  miniature directe.
- **S — fournisseur de vignettes de l'Explorateur** (318 formats,
  `IShellItemImageFactory`, `SIIGBF_THUMBNAILONLY`) : RAW photo, PSD et
  formats graphiques, HEIC/AVIF/WebP/JPEG XL, SVG et vectoriel image selon
  codecs et providers installés sur le PC, avec le cache de vignettes
  Windows. Sans provider pour un format : placeholder, pas d'icône.
  C'est la limite honnête : reconnaître 337 formats ne signifie pas que
  Windows sait tous les décoder sans codec installé.

Notes de comptage : GeoTIFF/COG/OME-TIFF sont des TIFF (comptés dans TIFF),
Apple ProRAW et Samsung Expert RAW sont des DNG (comptés dans DNG),
les brosses/motifs (ABR/GBR/GIH/PAT/VBR) et les archives de comics
(CBZ/CBR/CB7/CBT/CBA, archives d'images) sont inclus comme formats image.


### Photo / web / general (92 formats, 137 extensions)

- JPEG (G) : jpg, jpeg, jpe, jfif, pjpeg
- PNG (G) : png
- APNG (S) : apng
- GIF (G) : gif
- WebP (S) : webp
- AVIF (S) : avif, avifs
- HEIF/HEIC (S) : heic, heif, heics, heifs
- JPEG XL (S) : jxl
- JPEG 2000 (S) : jp2, j2k, jpf, jpx, jpm, mjp2, j2c, jpc
- HTJ2K (S) : jph, jhc
- JPEG XR (S) : jxr, hdp, wdp
- JPEG LS (S) : jls
- JPEG XS (S) : jxs
- FLIF (S) : flif
- BPG (S) : bpg
- PGF (S) : pgf
- QOI (N) : qoi
- farbfeld (N) : ff, farbfeld
- WBMP (S) : wbmp
- JNG (S) : jng
- MNG (S) : mng
- SPIFF (S) : spiff, spf
- TIFF (G) : tif, tiff
- BigTIFF (S) : btf
- Pyramid TIFF (S) : ptif
- BMP (N) : bmp, dib
- TGA (N) : tga, icb, vda, vst
- PCX (N) : pcx
- DCX (S) : dcx
- PPM (N) : ppm
- PGM (N) : pgm
- PBM (N) : pbm
- PAM (N) : pam
- XBM (N) : xbm
- XPM (N) : xpm
- XWD (S) : xwd
- Sun Raster (S) : ras, sun
- SGI RGB (S) : sgi, rgb, rgba, bw, inta
- Alias PIX (S) : pix
- Alias RLA (S) : rla
- Utah RLE (S) : rle
- Khoros VIFF (S) : viff, xv
- PhotoCD (S) : pcd
- FlashPix (S) : fpx
- PICT (S) : pict, pct, pntg, mac
- QuickTime Image (S) : qif, qti, qtif
- Scitex CT (S) : sct, ct
- Seattle FilmWorks (S) : sfw
- AOL ART (S) : art
- Dr Halo CUT (S) : cut
- Picon (S) : picon
- THM vignette JPEG (S) : thm
- YUV brut (S) : yuv
- YCbCr brut (S) : ycbcr
- UYVY brut (S) : uyvy
- GRAY brut (S) : gray, grey
- MONO brut (S) : mono
- DjVu (S) : djvu, djv
- JBIG (S) : jbig, jbg
- JBIG2 (S) : jb2, jbig2
- CCITT Groupe 3 (S) : g3
- CCITT Groupe 4 (S) : g4
- CALS (S) : cals, cal
- LuraWave (S) : lwf
- MrSID (S) : sid
- ECW (S) : ecw
- AVS X image (S) : avs
- EPT EPS+TIFF (S) : ept
- FAX Groupe 3 (S) : fax
- HALD CLUT (S) : hald
- HRZ slow-scan TV (S) : hrz
- MATLAB MAT image (S) : mat
- MIFF Magick (S) : miff, mif
- MPC Magick cache (S) : mpc
- MTV raytracer (S) : mtv
- OTB Nokia bitmap (S) : otb
- Palm Pixmap (S) : palm
- Palm PDB image (S) : pdb
- Sixel (S) : sixel, six
- Motif UIL (S) : uil
- VICAR NASA (S) : vicar, vic
- PDS NASA (S) : pds
- ISIS cube (S) : cub
- IRAF IMH (S) : imh
- MIDAS BDF (S) : bdf
- Starlink SDF (S) : sdf
- UVFITS (S) : uvfits
- Casio QV CAM (S) : cam
- Windows Clipboard CLP (S) : clp
- Nokia Logo NLM (S) : nlm
- Structured Fax SFF (S) : sff
- LuraDocument LDF (S) : ldf

### RAW photo (50 formats, 50 extensions)

- Canon CRW (S) : crw
- Canon CR2 (S) : cr2
- Canon CR3 (S) : cr3
- Nikon NEF (S) : nef
- Nikon NRW (S) : nrw
- Sony ARW (S) : arw
- Sony SRF (S) : srf
- Sony SR2 (S) : sr2
- Adobe DNG (S) : dng
- Fujifilm RAF (S) : raf
- Olympus ORF (S) : orf
- Olympus ORI (S) : ori
- Panasonic RW2 (S) : rw2
- Panasonic RW1 (S) : rw1
- Pentax PEF (S) : pef
- Pentax PTX (S) : ptx
- Epson ERF (S) : erf
- Kodak KDC (S) : kdc
- Kodak DCR (S) : dcr
- Kodak K25 (S) : k25
- Kodak DCS (S) : dcs
- Kodak DRF (S) : drf
- Leaf MOS (S) : mos
- Leaf IA (S) : ia
- Minolta MRW (S) : mrw
- Minolta MDC (S) : mdc
- Sigma X3F (S) : x3f
- Phase One IIQ (S) : iiq
- Phase One CAP (S) : cap
- Phase One EIP (S) : eip
- Hasselblad 3FR (S) : 3fr
- Hasselblad FFF (S) : fff
- Mamiya MEF (S) : mef
- Mamiya MFW (S) : mfw
- Leica RWL (S) : rwl
- Samsung SRW (S) : srw
- Casio BAY (S) : bay
- GoPro GPR (S) : gpr
- Logitech PXN (S) : pxn
- Apple QuickTake QTK (S) : qtk
- Ricoh RDC (S) : rdc
- Ricoh J6I (S) : j6i
- Rawzor RWZ (S) : rwz
- Sinar CS1 (S) : cs1
- Sinar STI (S) : sti
- NuCore BMQ (S) : bmq
- Lytro LFP (S) : lfp
- Lytro LFR (S) : lfr
- Olympus OBM (S) : obm
- RAW generique (S) : raw

### Graphique pro / peinture (23 formats, 27 extensions)

- PSD/PSB Photoshop (S) : psd, psb
- PDD PhotoDeluxe (S) : pdd
- XCF GIMP (S) : xcf
- KRA Krita (S) : kra
- ORA OpenRaster (S) : ora
- SAI PaintTool (S) : sai
- SAI2 (S) : sai2
- CLIP Studio (S) : clip, csp
- MDP FireAlpaca/MediBang (S) : mdp
- CPT Corel PhotoPaint (S) : cpt
- PSP Paint Shop Pro (S) : psp, pspimage, tub
- PDN Paint.NET (S) : pdn
- AFPHOTO Affinity Photo (S) : afphoto
- UFO PhotoImpact (S) : ufo
- SK1 (S) : sk1
- AZP AzPainter (S) : azp
- IPG iPhotoDraw (S) : ipg
- PNT MacPaint (S) : pnt
- GBR brosse GIMP (S) : gbr
- GIH brosse animee GIMP (S) : gih
- PAT motif GIMP (S) : pat
- VBR brosse vectorielle GIMP (S) : vbr
- ABR brosses Photoshop (S) : abr

### Vectoriel / dessin (25 formats, 31 extensions)

- SVG (S) : svg, svgz
- EMF (G) : emf
- WMF (G) : wmf
- AI Illustrator (S) : ai
- EPS (S) : eps, epsf, epsi
- PostScript (S) : ps
- CDR CorelDRAW (S) : cdr
- CMX Corel (S) : cmx
- CGM (S) : cgm
- DXF dessin (S) : dxf
- HPGL (S) : plt, hpgl, hgl
- Xfig FIG (S) : fig
- GEM Metafile (S) : gem
- ODG OpenDocument Drawing (S) : odg
- SXD StarDraw (S) : sxd
- WPG WordPerfect Graphics (S) : wpg
- DRW Micrografx (S) : drw
- MET OS/2 Metafile (S) : met
- PIC Lotus (S) : pic
- DWF Autodesk (S) : dwf
- DWFX (S) : dwfx
- VSD Visio dessin (S) : vsd, vsdx
- SKETCH Sketch app (S) : sketch
- XD Adobe XD (S) : xd
- AFDESIGN Affinity Designer (S) : afdesign

### Retro / ordinateurs anciens (32 formats, 40 extensions)

- IFF/ILBM Amiga (S) : iff, ilbm, lbm
- Amiga HAM (S) : ham
- Amiga SHAM (S) : sham
- Amiga ACBM (S) : acbm
- Amiga RGB8 (S) : rgb8
- Amiga RGBN (S) : rgbn
- CDXL Amiga (S) : cdxl
- IFF ANIM (S) : anim
- DEGAS Atari ST (S) : pi1, pi2, pi3
- NEOchrome Atari (S) : neo
- Atari Spectrum (S) : spc, sps
- ZX Spectrum SCR (S) : scr
- C64 Koala (S) : koa, kla
- C64 Doodle (S) : dd, ddl
- C64 Art Studio (S) : aas
- MSX SC2 (S) : sc2
- MSX SC5 (S) : sc5
- MSX SC7 (S) : sc7
- MSX SC8 (S) : sc8
- MSX GE5 (S) : ge5
- Amstrad CPC ecran (S) : cpc
- Apple II HGR (S) : hgr
- Apple II SHR (S) : shr
- MacPaint (S) : macp, mpnt
- GEM IMG (S) : img
- PC-98 MAG (S) : mag
- PC-98 Pi (S) : pi
- FLI animation Autodesk (S) : fli
- FLC animation Autodesk (S) : flc
- NES CHR tuiles (S) : chr
- Game Boy tuiles (S) : gbt
- Atari Falcon XGA (S) : xga

### Jeux / textures (42 formats, 42 extensions)

- DDS DirectDraw (S) : dds
- VTF Valve (S) : vtf
- BLP Blizzard (S) : blp
- KTX (S) : ktx
- KTX2 (S) : ktx2
- ASTC (S) : astc
- PVR PowerVR (S) : pvr
- PKM ETC1 (S) : pkm
- Basis Universal (S) : basis
- TIM PlayStation (S) : tim
- TIM2 PlayStation 2 (S) : tm2
- GIM PSP (S) : gim
- BTI GameCube (S) : bti
- TPL Wii (S) : tpl
- GTX Wii U (S) : gtx
- NUT Namco (S) : nut
- TXD GTA RenderWare (S) : txd
- WTD GTA IV (S) : wtd
- YTD GTA V (S) : ytd
- WAL Quake II (S) : wal
- M8 Heretic II (S) : m8
- LMP Doom (S) : lmp
- IWI Call of Duty (S) : iwi
- FSH EA (S) : fsh
- QFS EA (S) : qfs
- PAA Arma (S) : paa
- PAC Arma (S) : pac
- TEX texture generique (S) : tex
- MIP Grand Prix (S) : mip
- SPR sprite GoldSrc (S) : spr
- WAD texture Doom (S) : wad
- FTX texture (S) : ftx
- BC7 brut (S) : bc7
- BC1 brut (S) : bc1
- ETC2 brut (S) : etc2
- PVRTC brut (S) : pvrtc
- XPR Xbox (S) : xpr
- XTF Xbox (S) : xtf
- GNF PS4 (S) : gnf
- GXT PS Vita (S) : gxt
- MTEX (S) : mtex
- ATF Adobe Texture (S) : atf

### Scientifique / medical (35 formats, 45 extensions)

- DICOM (S) : dcm, dicom, dic
- NIfTI (S) : nii
- FITS (S) : fits, fit, fts
- HDF5 image (S) : h5, hdf5, he5
- HDF4 (S) : hdf, h4
- MRC cryo-EM (S) : mrc
- CCP4 map (S) : map, ccp4
- EM image (S) : em
- Gatan DM3 (S) : dm3
- Gatan DM4 (S) : dm4
- SER TIA (S) : ser
- Zeiss CZI (S) : czi
- Leica LIF (S) : lif
- Nikon ND2 (S) : nd2
- Olympus OIB (S) : oib
- Olympus OIF (S) : oif
- Zeiss LSM (S) : lsm
- Zeiss ZVI (S) : zvi
- ICS/IDS (S) : ics, ids
- Aperio SVS (S) : svs
- Hamamatsu NDPI (S) : ndpi
- Leica SCN (S) : scn
- Ventana BIF (S) : bif
- QPTIFF (S) : qptiff, qpi
- Mirax MRXS (S) : mrxs
- Olympus VSI (S) : vsi
- SIS Olympus (S) : sis
- Imaris IMS (S) : ims
- Andor SIF (S) : sif
- Hamamatsu HIS (S) : his
- DeltaVision DV (S) : dv
- IPLab IPL (S) : ipl
- Metamorph STK (S) : stk
- Openlab LIFF (S) : liff
- Zarr image (S) : zarr

### SIG / cartographie (19 formats, 29 extensions)

- NITF (S) : ntf, nitf
- GRIB (S) : grib, grb, grib2
- NetCDF (S) : nc, cdf
- BIL raster (S) : bil
- BIP raster (S) : bip
- BSQ raster (S) : bsq
- Erdas LAN (S) : lan
- DEM elevation (S) : dem
- DTED (S) : dted, dt0, dt1, dt2
- SRTM HGT (S) : hgt
- XYZ grille (S) : xyz
- ASCII Grid (S) : asc
- GMT Grid (S) : grd
- IDRISI raster (S) : rst
- SAGA Grid (S) : sdat
- MBTiles tuiles (S) : mbtiles
- GeoPackage raster (S) : gpkg
- HDF-EOS (S) : he2
- OziExplorer map (S) : ozf, ozf2, ozf3, ozf4

### HDR / cinema (5 formats, 8 extensions)

- OpenEXR (S) : exr
- Radiance HDR (S) : hdr, rgbe, xyze
- PFM (S) : pfm
- DPX (S) : dpx
- Cineon (S) : cin, cineon

### Icones / curseurs (5 formats, 5 extensions)

- ICO (G) : ico
- CUR (G) : cur
- ANI curseur anime (S) : ani
- ICNS macOS (S) : icns
- ICL bibliotheque icones (S) : icl

### Fax / archivage image (9 formats, 9 extensions)

- AWD fax Microsoft (S) : awd
- QFX QuickLink fax (S) : qfx
- FXM fax (S) : fxm
- TIFF-FX (S) : tfx
- CBZ comic image (S) : cbz
- CBR comic image (S) : cbr
- CB7 comic image (S) : cb7
- CBT comic image (S) : cbt
- CBA comic image (S) : cba

## Performance : extrêmement rapide et fluide (v6)
Configuration réelle de Jerome : **Gigabyte GA-Z97P-D3** (Z97, LGA1150,
BIOS F8), **i5-4590** 4 cœurs/4 threads sans Hyper-Threading 3,3–3,7 GHz,
L1 32K+32K, L2 256K/cœur, L3 6 Mo, AVX2/FMA3/BMI1/BMI2/CRC32C ;
**32 Go DDR3-1333 actuellement** (4×8 Go G.Skill Ripjaws X DDR3-1600 CL10,
profil XMP à activer dans le BIOS : 21,3 → 25,6 Go/s théoriques) ;
**RTX 4070 Ti** 12 Go GDDR6X sur **PCIe 3.0 x16** (~16 Go/s, goulot
transferts) ; pas de M.2 natif, SATA III.

- **Défilement fluide** : grille virtualisée stricte (seules les vignettes
  visibles + marge sont dessinées), double buffer GDI + BitBlt, aucun
  décodage sur le thread UI, **zones sales seulement** : chaque vignette
  terminée dans la zone visible invalide uniquement sa cellule, pas la
  grille entière ; placeholders instantanés pour le reste.
- **Décodage prioritaire** : 4 threads (1 par cœur physique), phase 1 =
  zone visible + marge d'un écran dans le sens du défilement, phase 2 = le
  reste ; réclamation atomique des entrées (`lock cmpxchg`), **annulation
  immédiate** par génération dès qu'un nouveau dossier est choisi ;
  décodage direct à taille vignette, aucune copie superflue vu la
  DDR3-1333, buffers alignés 64, accès séquentiels, zéro des entrées en
  stores AVX2.
- **Cache RAM borné** : vignettes du dossier courant gardées en RAM,
  libérées au changement de dossier ; borne = 16 384 entrées max, soit
  ~1,6 Gio à 160 px et ~4 Gio au pire à 256 px, très en dessous des
  32 Go. Taille réelle du cache journalisée à chaque dossier.
- **Scan progressif** : grille affichée dès les premiers fichiers
  (rafraîchissement tous les 512 fichiers reconnus), compteurs
  progressifs, sans attendre la fin du scan sur un dossier énorme.
- **Mesures** : journal `navigateur-v37.log` = temps de scan, temps de premier
  affichage, vignettes décodées par seconde, taille du cache RAM ;
  barre de statut = compteurs + temps de scan + vignettes/s.
- **GPU** : choix assumé GDI double buffer plutôt que Direct2D COM en
  assembleur pur ; sur PCIe 3.0, aucun re-upload par frame, les vignettes
  vivent en RAM système et BitBlt les présente. Atlas VRAM = piste v7.
- **Aucun chemin autre architecture** : vérification CPUID unique
  (AVX2/BMI1/BMI2/LZCNT/POPCNT/SSE4.2), refus propre sinon. Pas
  d'AVX-512 ni SHA-NI sur ce CPU : non utilisés. HD 4600 / Quick Sync :
  non utilisé (images uniquement), documenté plutôt que simulé.

## Leçons des plantages précédents, appliquées
Alignement de pile audité (convention unique push rbp / sub multiple de 16,
rsp%16==0 avant tout call, buffers hors shadow space), aucun registre
volatil relu après call, arguments WriteFile corrects, formatages sans
écrasement de valeur, log non bufferisé au démarrage, handler d'exception
sans verrou avec fichier en cours par thread, voyant clignotant, version
dans le log, constante d'expansion d'arbre TVN_ITEMEXPANDINGA = -405.

## Limites honnêtes
- Non exécuté sous Windows réel ici : assemblé NASM sans erreur, PE32+ GUI
  vérifié, premier lancement = test. Renvoyez `navigateur-v37.log` si ça plante.
- Chemins ANSI 260 caractères, 16 384 fichiers max par dossier scanné.
- Voie S dépendante des providers/codecs installés ; sinon placeholder
  discret, jamais d'icône. Reconnaître 337 formats ≠ tous décodables
  sans codec.
- Décodeurs natifs : BMP 24/32, PPM/PGM binaires maxval 255, TGA 8/24/32
  types 2/3/10, QOI. PCX/XBM/XPM/farbfeld routés mais repli shell.
- Pas de cache disque persistant : re-décodage à chaque dossier, mais
  prioritaire visible d'abord.

## Compilation
`build.bat` (NASM + GoLink), ou lien mingw/MSVC documenté en tête de main.asm.


## v7 — défilement et anti-clignotement

Retours v6 : impossible de scroller la grille, clignotement des images.

Causes trouvées dans le code v6 :
- `WM_MOUSEWHEEL` va à la fenêtre qui a le focus ; l'arbre le gardait et la
  grille ne le prenait jamais (ni au clic, ni au survol) : la molette sur la
  grille ne scrollait pas.
- `WS_VSCROLL` sans aucun `SetScrollInfo` : barre de défilement morte,
  plage 0..0, pouce inopérant ; `WM_VSCROLL` ne gérait que ligne haut/bas.
- Aucun clavier sur la grille.
- Clignotement : timer voyant 500 ms invalidant toute la fenêtre parente
  sans `WS_CLIPCHILDREN` (repeinture par-dessus la grille), `InvalidateRect`
  avec erase=TRUE sur molette/clic/scan, double buffer recréé à chaque
  paint, BitBlt plein écran même pour une cellule, une invalidation par
  vignette terminée.

Corrections v7 :
- Focus grille au survol et au clic ; molette 3 lignes/cran, reste accumulé,
  bornée au scroll max ; Ctrl+molette zoom inchangé.
- Scrollbar verticale réelle : `SetScrollInfo` (plage/page/position),
  ligne/page/pouce (track+position)/début/fin, `SetScrollPos`.
- Clavier : flèches (sélection + visibilité), PageUp/PageDown, Home/End.
- `WM_ERASEBKGND` neutralisé (retour 1) grille et fenêtre principale,
  fond de classe NULL, `WS_CLIPCHILDREN`, timer voyant limité à sa zone,
  statut réécrit seulement si les compteurs changent.
- Double buffer persistant (recréé seulement au redimensionnement),
  BitBlt limité à `rcPaint`, invalidations de vignettes coalescées
  (union de zones sales, timer 16 ms ≈ 60/s max), erase=FALSE partout.
- Log : lignes total/visibles, scroll max, colonnes après chaque scan.

## v8 — grille propre (capture réelle v7)

Défauts visibles sur la capture de Jerome : noms de fichiers qui se
chevauchaient entre cellules voisines, dernière colonne coupée à droite,
alignement vertical incohérent selon portrait/paysage.

Causes v7 : `TextOutA` sans borne (24 caractères affichés en débordant de
la cellule), `StretchBlt` en carré `thumbSize x thumbSize` quelle que soit
la taille réelle du bitmap (ratio déformé/rogne), colonnes calculées sur la
largeur totale sans marges.

Corrections v8 :
- Cellule de taille fixe : largeur `thumbSize+16`, hauteur `thumbSize+40`.
  Zone image fixe `thumbSize x thumbSize` en haut de cellule, nom toujours
  à la même hauteur sous la zone image, quelle que soit l'orientation.
- Vignette centrée dans la zone image à son ratio réel (`GetObjectA` pour
  les dimensions du bitmap, réduction proportionnelle si nécessaire).
- Nom sur une seule ligne centrée, borné à la largeur de cellule,
  tronqué avec ellipse (`DrawTextA`, `DT_CENTER|DT_SINGLELINE|DT_NOPREFIX|
  DT_END_ELLIPSIS` = 0x8821, constantes vérifiées dans `winuser.h` mingw).
- Colonnes calculées sur la largeur utile moins les marges (8+8 px,
  scrollbar déjà exclue par `GetClientRect`), grille centrée
  (`gridStartX`) : aucune cellule hors zone, marges symétriques.
- Sélection : cadre autour de la cellule entière, bordure seulement,
  nom toujours lisible.
- Clic et invalidation de cellule alignés sur la même géométrie
  (marges et centrage pris en compte, clics hors grille ignorés).
- Le reste inchangé : 337 formats image, images uniquement, aucun repli
  icône, arbre, non récursif, scroll v7, anti-clignotement, performance,
  log, voyant.

## v9 — .iaf + .gra natifs, géométrie et dessin corrigés

Capture v8 de Jerome : grande zone noire à droite et en bas, toutes les
vignettes grises alors que le statut annonçait 142 vignettes prêtes.

Causes prouvées dans le code v8 :
- Vignettes grises : `GetObjectA` appelé avec un buffer de 24 octets
  alors que `BITMAP` en fait 32 en x86-64 (pointeur `bmBits`) : échec,
  placeholder pour toutes les vignettes décodées. Corrigé à 32.
- Zones noires : `GetSysColorBrush` appelé avec les arguments de
  `FillRect` (DC en guise d'index de couleur) : brosse NULL, fond de
  grille jamais peint, double buffer noir visible. Corrigé :
  `GetSysColorBrush(COLOR_WINDOW)`. En plus : `Layout` avec repaint,
  invalidation complète de la grille après redimensionnement, fonds de
  classe non NULL (fenêtre `COLOR_BTNFACE`, grille `COLOR_WINDOW`),
  `Layout` appelé après création des enfants, log de géométrie à
  chaque redimensionnement.

Nouveaux formats natifs (339 formats distincts, 425 extensions) :
- `.iaf` : BMP 8 bpp compressé LZSS type Okumura (en-tête 12 octets :
  8 zéros + taille décompressée LE ; anneau 4096 initialisé à zéro,
  r=4078, flags LSB→MSB, match pos absolue 12 bits, longueur 3–18).
  Rétro-ingénierie sur `hiv007.iaf` (632×360, 223 couleurs) ; si la
  sortie fait taille−1, le dernier octet réplique le précédent.
  Le décodeur BMP natif accepte désormais aussi le 8 bpp palette.
- `.gra` : format Pi (JAST, 16 couleurs) — commentaire terminé par
  `1a`, en-tête au premier `00`, dimensions big-endian, palette
  16 triplets RGB nibble haut (expansion n×17), flux bit à bit
  MSB d'abord, codes delta + move-to-front, répétitions loc0–loc4.
  Algorithme décrit par SuperSakura (Kirinn, GPLv3,
  doc/gfx/jast-gra-brge-img.md), réimplémenté en assembleur.
  Vérifié sur `SB_009.GRA` (480×296). Profondeur 256 couleurs non
  prise en charge (placeholder).

## v10 — grille pleine largeur, géométrie auto-corrigée

Capture v9 de Jerome : vignettes visibles, noms propres, 84 vignettes/s,
mais la grille n'occupait qu'environ 60 % de la largeur (mesuré sur la
capture : grille 304→1384 px, soit 1080 px, dans une fenêtre de 1920 ;
5 colonnes, grande bande grise à droite). La hauteur, elle, était pleine.

Diagnostic honnête : le `Layout` v9 demandait déjà `client-304` en
largeur et le binaire livré correspondait aux sources (vérifié au
désassemblage) ; aucune largeur max codée en dur n'a été trouvée. La
cause exacte du non-remplissage n'est donc pas prouvée. La v10 rend la
géométrie auto-correctrice et vérifiable plutôt que de parier sur une
cause :

- Contrôle toutes les 500 ms (timer existant) : la fenêtre grille doit
  mesurer `client-304 × client-64` (`GetWindowRect` comparé au client
  parent) ; sinon `Layout` est relancé et le parent invalidé. Même si
  un `WM_SIZE` est manqué ou écrasé, la grille remplit l'espace à
  droite de l'arbre jusqu'au bord droit, scrollbar au bord, en hauteur
  jusqu'à la barre de statut.
- `WM_SIZE` parent : `Layout` + invalidation complète du parent sans
  erase, pour effacer toute bande grise résiduelle.
- `WM_SIZE` grille : recalcul colonnes/scrollbar sur la vraie largeur
  (`UpdateScroll`) + repaint complet sans erase ; anti-clignotement
  préservé (double buffer, `WM_ERASEBKGND` neutralisé, invalidations
  de vignettes coalescées inchangées hors resize).
- Log de géométrie véridique : taille client réelle de la grille
  mesurée après `MoveWindow` (pas la taille demandée) et nombre de
  colonnes calculées sur cette largeur :
  `geometrie : fenetre %ux%u, grille client reelle %ux%u, colonnes %u`.
  En 1920 de large, attendre grille client ~1599 et 8 colonnes à
  vignettes de 160 px.
- Le reste inchangé : 339 formats image dont .iaf/.gra natifs, images
  uniquement, aucun repli icône, arbre, non récursif, scroll, fluidité.

## v11 — Picture TI-89/92+/V200 natif (.9xi/.89i/.v2i)

Nouveau format natif (340 formats distincts, 428 extensions) :
- `.9xi` (TI-92 Plus), `.89i` (TI-89), `.v2i` (Voyage 200) : même
  variable PIC 68k, un seul format distinct compté, trois extensions.
  Signature `**TI92P*` ou `**TI89**`, type 0x10 à +72, `A5 5A` à +80,
  taille variable big-endian à +86, hauteur BE à +88, largeur BE à +90,
  bitmap 1 bit MSB d'abord, ceil(largeur/8) octets par ligne, tag 0xDF,
  checksum en fin de fichier. Pas de plan de gris dans une variable PIC
  standard. Dispatch par signature, validation type/tag/bornes.
  Vérifié sur `IMAGE.9XI` de Jerome : 234×113, 30 octets/ligne,
  taille variable 3395 = 4 + 3390 + tag, checksum concordant,
  PNG de preuve `IMAGE-9xi-preuve.png` (échelle ×3).
- Non ajoutés : `.8xi`/`.73i` (TI-83/73, format Z80 différent, non
  prouvé ici) et `.92i` (TI-92 d'origine, non vérifié sur fichier).
- Le reste inchangé : images uniquement, aucun repli icône, arbre,
  non récursif, scroll, fluidité, .iaf/.gra natifs.

## v12 — Colonnes recalculées au redimensionnement

Log réel de Jerome (v9) : fenêtre maximisée 1920x1027, grille
1616x963, mais « grille : 29 lignes, colonnes 5 » calculé avant à
1264x761 — 5 colonnes dans 1616 px, zone vide à droite.
Cause dans le code v9 : `Layout` déplaçait la grille (`MoveWindow` +
invalidation) sans recalculer colonnes/lignes/scroll max, aucun
handler `WM_SIZE` côté grille, et le log « grille » n'était émis
qu'à la fin du scan ; `gridCols` restait donc figé à la valeur du
scan. La v10 avait ajouté le handler et l'auto-correction géométrie,
sans log de recalcul pour le prouver.
Corrections v12 :
- `RecalcGrid` = `UpdateScroll` (colonnes = largeur client utile /
  largeur cellule, lignes totales, scroll max, scrollbar) + log
  « grille : … colonnes N » dès que colonnes/lignes/scroll max
  changent (pas de spam).
- Appelé par `Layout` (chaque `WM_SIZE` parent), par le `WM_SIZE`
  de la grille, à la fin du scan, et par le contrôle timer 500 ms
  qui vérifie en plus les colonnes attendues sur la largeur client
  réelle vs `gridCols` et relance recalcul + repaint si incohérent.
- `PaintGrid` peint avec `gridCols` recalculé sur la largeur réelle,
  invalidation complète sans erase au redimensionnement,
  anti-clignotement préservé hors resize.
- Second `Layout` après affichage : premier affichage déjà au bon
  nombre de colonnes, y compris démarrage maximisé.
- Log attendu chez Jerome en 1920, vignettes 160 px : après
  maximisation, « geometrie : fenetre 1920x1027, grille client
  reelle ~1599x963, colonnes 8 » puis « grille : 19 lignes total,
  … colonnes 8 » pour 145 fichiers.
- Le reste inchangé : 340 formats image dont .iaf/.gra/.9xi natifs,
  images uniquement, aucun repli icône, arbre, non récursif, scroll,
  fluidité.

## v13 — Version dans le titre de la fenêtre

Demande de Jerome : titre de fenêtre
« Navigateur de vignettes v13 (assembleur x64 Haswell) - lecture seule ».
Numéro de version en source unique dans `main.asm`
(`%define APP_VERSION "v13"`), utilisé à la fois dans le titre de la
fenêtre et dans la ligne de démarrage du log
(`[navigateur-vignettes v13 build 2026-12-23] demarrage ...`), et
synchronisé avec le nom de l'exécutable livré
(`navigateur-vignettes-v13.exe`). Pour une future version, changer la
constante et le nom d'exe suffit.
Le reste inchangé : 340 formats image dont .iaf/.gra/.9xi natifs,
images uniquement, aucun repli icône, arbre, non récursif, scroll,
fluidité, colonnes recalculées au redimensionnement (v12).

## v14 — peinture pleine largeur après redimensionnement

Capture v13 mesurée au pixel : calcul « colonnes 8, grille client 1599x963 »
dans le log, mais dessin resté à 5 colonnes, fond blanc peint jusqu'à
x=1267 seulement (largeur initiale 960 px + arbre 304), scrollbar au bord
droit x=1904, grande bande grise à droite. La fenêtre grille avait bien
grandi, le contenu peint non.

Causes : la classe fenêtre grille n'avait ni CS_HREDRAW ni CS_VREDRAW
(style 0x0008, CS_DBLCLKS seul) et PaintGrid ne blittait que rcPaint ;
au redimensionnement, seule la bande nouvellement exposée était invalidée
et l'ancien dessin restait affiché.

Corrections :
- classe grille CS_VREDRAW|CS_HREDRAW|CS_DBLCLKS (0x000B) ;
- PaintGrid blitte toute la zone client depuis le double buffer
  (déjà redessiné en entier), jamais rcPaint seul ;
- Layout force un repaint synchrone après MoveWindow
  (RedrawWindow RDW_INVALIDATE|RDW_UPDATENOW) ;
- contrôle timer 500 ms étendu à ce qui est réellement peint
  (taille client et colonnes du dernier PaintGrid) : écart = redraw
  synchrone ;
- log de peinture à chaque changement :
  `peinture : client %ux%u, colonnes dessinees %u, double buffer %ux%u`
  — le log prouve désormais dessin = calcul.

Titre « Navigateur de vignettes v14 (assembleur x64 Haswell) - lecture
seule ». Le reste inchangé : 340 formats image dont .iaf/.gra/.9xi natifs,
images uniquement, aucun repli icône, arbre, non récursif, scroll, fluidité.

## v15 — JPEG Photos en échec, diagnostics et replis

Constat v14 : dossiers Photos (JPG appareil) 0 vignette décodée,
Tmp 142/145. Chemins courts ASCII, route GDI+ déjà suivie du repli
shell : ni longueur de chemin ni casse .JPG en cause dans le code.
Hypothèses restantes : fichiers cloud non hydratés (O:\!!_cloud2022),
échec GdipLoadImageFromFile ou GdipGetImageThumbnail sur JPEG
appareil/EXIF, fournisseur shell sans cache.

Corrections :
- journalisation des 8 premiers échecs par dossier : chemin, route,
  taille, statuts GDI+ load/thumbnail, HRESULT shell create/get,
  erreur Win32 de lecture, statut GDI+ stream ;
- si GdipLoadImageFromFile échoue : lecture complète du fichier
  (force l'hydratation cloud) + GdipLoadImageFromStream ;
- si GdipGetImageThumbnail échoue : dessin de l'image pleine réduite
  au ratio dans un bitmap thumbSize (GdipDrawImageRectI) ;
- shell : SIIGBF_THUMBNAILONLY|BIGGERSIZEOK, toujours aucune icône ;
- taille de fichier capturée au scan (WIN32_FIND_DATA).

## v16 — cause prouvée : arguments inversés dans la conversion HBITMAP

Log v15 : JPG route G, gdiLoad=0, gdiThumb=0, puis échec et repli
shell 8004B207. Cause dans le code depuis l'origine :
GdipCreateHBITMAPFromBitmap(bitmap, HBITMAP*, ARGB) était appelé
avec edx=0 (pointeur de sortie NULL) et r8=&locale (adresse prise
pour la couleur de fond) — arguments 2 et 3 inversés. La conversion
échouait donc toujours ; la route GDI+ n'a jamais produit de
vignette, seuls les replis shell (cache Explorateur) décodaient,
d'où Tmp OK et Photos en échec.

Corrections :
- lea rdx,[hbitmap], fond ARGB 0xFFFFFFFF, HBITMAP initialisé à 0
  et vérifié non nul, pointeur thumbnail vérifié ;
- diagnostics initialisés à 999 (non appelé ≠ Ok 0) ;
- log d'échec : gdiHbitmap ajouté.

## v17 — ratio préservé, qualité d'interpolation

Constat v16 : vignettes JPG affichées 83/83 à 160/s, mais paysage
étiré en carré, visages allongés. Cause : la voie GDI+ demandait
GdipGetImageThumbnail(thumbSize, thumbSize) ; GDI+ livrait un bitmap
carré déformé, que PaintGrid dessinait tel quel (son calcul de ratio
était correct, mais sur un bitmap déjà carré).

Corrections, les trois voies :
- GDI+ : dimensions source lues (GdipGetImageWidth/Height), vignette
  inscrite proportionnelle dans la boîte thumbSize×thumbSize demandée
  à GdipGetImageThumbnail, dimensions réelles du bitmap reçu vérifiées
  (tolérance 1 px) ; écart ou échec = repli dessin dans un bitmap aux
  dimensions exactes, InterpolationModeHighQualityBicubic (7) +
  PixelOffsetModeHighQuality (2).
- Natif assembleur : ratio déjà strict, redimensionnement passé du
  plus-proche-voisin au bilinéaire point fixe 8.8, centres alignés.
- Shell : taille carrée = boîte max, bitmap rendu au ratio source,
  dimensions réelles journalisées ; PaintGrid centre sans déformer.
- PaintGrid : BitBlt 1:1 quand la taille affichée égale celle du
  bitmap (zéro rééchantillonnage), sinon StretchBlt proportionnel en
  mode HALFTONE (SetStretchBltMode + SetBrushOrgEx), plus aucun
  nearest neighbor.
- Log : « ratio premier fichier : <chemin> source LxH vignette LxH
  route=X » pour le premier fichier du dossier décodé avec succès.
