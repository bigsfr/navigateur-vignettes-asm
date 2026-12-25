# Rapport d'intégration v55 — AVIF SCT + grain + GBR (fusion)

Date : 2026-12-25. Base : v54 (corpus réel 24/27, refus SCT,
grain, GBR). Fusion des trois chantiers isolés prouvés chacun à
25/27 (`RAPPORT-AVIF-V55-SCT.md`, `RAPPORT-AVIF-V55-GRAIN.md`,
`RAPPORT-AVIF-V55-GBR.md`) dans les sources principales.
100 % assembleur NASM x64 Haswell, aucune librairie de décodage
(ffmpeg/libaom/libdav1d côté tests uniquement).

**Résultat mesuré : corpus réel 27/27 décodés exacts MAE = 0**
contre ffmpeg/libdav1d au pix_fmt natif (`-filmgrain 1`
explicite), tuile et wrapper `DecodeAvifNative` code 1, les
trois anciens refus inclus : SCT `real_128x96_avis.avif`
(31 blocs palette Y, 17 palette UV), grain
`real_333x257_denoise.avif`, GBR `real_64x48_gbr.avif`.
Preuve de fusion : `tests/avif/test_avif_v55_fusion.py`.

## Fusion (points de jonction)

- Base commune v54 identique pour les trois copies : fusion
  3 voies fichier par fichier (`main.asm`, `avif.inc`,
  `avif2.inc`, `avif3.inc`, `av1_tables.inc`, `build.bat`,
  `README.md`, tests/harnais). Conflits résolus à la main :
  commentaires de sous-ensemble, état tuile, workspace, code
  appendu en fin d'`avif3.inc` (grain puis SCT).
- **État tuile** : SCT occupe 1040..1387, pointeur workspace
  grain déplacé de 1040 à **1392**, `ST_STATE_SIZE` **1408**
  inchangé par rapport au chantier SCT.
- **Workspace** : allocations SCT (43 o/MI + cartes palette
  8192 o + intermédiaire IBC 66048 o, toujours) et grain
  (templates/LUT/stripes, si `apply_grain`) enchaînées dans
  `Av1TileDecode` ; `workneed` du wrapper majoré en
  conséquence : `1408 + A3_CDF_TOTAL_BYTES (13048)` +
  `43·mi_cols·mi_rows + 8192 + 66048 + 16` + terme grain
  `36752 + 408·(w+96)` si primaire ou alpha grainé. Minimum
  81920 toujours valable (1408+13048+65536 = 79992).
  Grow vérifié sur les 3 fichiers débloqués (workcap 1024 →
  code 3, puis BGRA identique au workneed annoncé).
- **Trace harnais** : grain renumérotée **18 → 20** (18 palette,
  19 intrabc du chantier SCT) ; `test_avif_grain.py` aligné.
- **Info AVIF 8192 o** partout (wrapper pile 18944, harnais) :
  aucun buffer 4096 restant dans les chemins fusionnés.
- Couverture `Avif2Coverage` : bits SCT (1024), intrabc
  (65536) jamais posés ; grain (32) seulement si `apply_grain`
  sans paramètres conformes ; GBR conforme masque 0, mc=0 non
  conforme bit chroma (2). Attentes de tests alignées
  (`test_avif2.py` masque recalculé, comptes corpus 27/27
  partout, négatif SCT du test edge devenu MAE=0).
- Références ffmpeg des helpers partagés rendues explicites
  `-filmgrain 1` (défaut dav1d mesuré identique sur le fichier
  denoise, mais la preuve ne doit pas dépendre du défaut).
- Version : `APP_VERSION "v55"` (titre, log
  `navigateur-v55.log`), `RENDER_VERSION` 50 → **51**, fenêtre
  `CacheLoad` 51 seule, `build.bat` cible
  `navigateur-vignettes-v55.exe`, chaîne `szVersion` préfixée
  v55 fusion, README « Nouveautés v55 ».

## Preuves rejouées sur sources fusionnées

- `test_avif_v55_fusion.py` (complet) : croisements MAE=0
  GBR×palette (8 bits, 52 palY/52 palUV, 43 IBC), GBR×IBC
  (55 IBC), GBR 10 bits×palette (61/61, 43 IBC), GBR×grain,
  palette×grain (186 palY, trace grain 20 unique),
  alpha composé×primaire SCT (109 palY, 40 IBC, canal A
  exact) ; corpus réel **27/27** tuile + wrapper ; fuzz fusion
  900 cas, codes propres seulement, aucun crash.
- `gen_sct_corpus.py` : **32/32 MAE0** ; `fuzz_sct.py` :
  **4410 cas**, aucun crash/timeout.
- `test_avif_grain.py` (complet) : **47 cas MAE=0**, corpus
  27/27, 6 négatifs propres, wrapper BGRA/grow/budget/
  alpha+grain, fuzz 600+200.
- `test_avif_v55_gbr.py` (complet) : généré 27 MAE=0, alpha
  GBR 8/10/12, conversion directe, négatifs mc=0 chirurgie,
  corpus 27/27, fuzz 800.
- Régressions : `test_avif.py`, `test_avif2.py` complets ;
  `--quick` : `test_avif3.py`, `test_avif_v51.py`,
  `test_avif_v51_chroma_depth.py`, `test_avif_restoration.py`,
  `test_avif_v51_tiles_alpha.py`, `test_avif_v49.py`,
  `test_avif_v50.py`, `test_filter_intra.py`,
  `test_avif_edge.py`, `test_avif_cdef.py`,
  `test_avif_deblock.py` — tous OK, corpus réel 27/27 et
  masques de refus vides là où ils sont mesurés.
- Assemblage win64 complet OK (3 warnings number-overflow
  préexistants hors AVIF) ; exe lié sous Linux (mingw-ld,
  imports système seuls : kernel32, user32, gdi32, shell32,
  comctl32, ole32). Le build de référence reste `build.bat`
  (NASM + GoLink) sur le PC de Jerome.

## Limites / non prouvé (honnête)

- GBR×SCT×grain simultanés : non constructible avec libaom
  (denoise sur GBR → `allow_sct=0` mesuré ; denoise + palette
  420 → palette active et grain appliqué, mais intrabc forcé
  à 0 par l'encodeur). Chemins prouvés deux à deux ; un flux
  tiers combinant les trois passerait par les mêmes portes,
  sans preuve directe.
- Limites héritées des chantiers : grain `update_grain=0` ou
  non conforme refusé proprement ; mono+grain et grain d'item
  alpha non constructibles ici ; `separate_uv_delta_q=1` en
  GBR non prouvé (libaom émet 0) ; CfL en GBR prouvé seulement
  tel qu'émis ; delta_q+IBC et alpha+SCT du même item non
  générés séparément (alpha×primaire SCT prouvé en fusion).
- Hors sous-ensemble, refus propre raison=7 detail 72, jamais
  de faux pixel : segmentation, qmatrix, superres, 4:4:0,
  mc=0 non conforme, tuiles > 32, combinaisons profil
  invalides, matrices 2020/… au wrapper, resize.
- Aucune validation Windows réelle encore : titre/log v55,
  cache 51 régénéré une fois, vignettes des 3 fichiers
  débloqués et d'un dossier AVIF mixte à tester sur le PC de
  Jerome. Les preuves Linux/mingw ne valent pas cette
  validation ; performance non mesurée.
