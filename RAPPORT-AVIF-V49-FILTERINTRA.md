# AVIF v49 — filter-intra intégré en copie isolée (2026-12-25)

Copie isolée `~/workspace/your_files/avif-v49-filterintra/`
(sources v48 + `tests/avif/`, 3,6 Mio). **Projet principal
`navigateur-vignettes-asm/` non touché** : SHA-256 de
`avif.inc/avif2.inc/avif3.inc/av1_tables.inc/main.asm` vérifiés
identiques avant/après. Aucun push GitHub. Exe candidat
`navigateur-vignettes-v49.exe` construit dans la copie
(786 989 o, v48 : 783 935 o), imports exactement COMCTL32,
GDI32, KERNEL32, ole32, SHELL32, USER32. Validation sur le PC
de Jerome toujours à faire avant intégration.

## Résultat honnête

**Filter-intra AV1 est décodé jusqu'aux pixels, MAE = 0 contre
ffmpeg/libdav1d, sur corpus contraint sans CDEF/deblock/edge.**
Le corpus réel reste **0/27 décodé, 27/27 refusés proprement** :
les 27 activent aussi l'intra-edge-filter (bit séquence
distinct), 23 le CDEF, 21 le deblocking. Filter-intra seul ne
débloque donc aucun fichier réel du corpus ; le prochain
chantier par impact reste edge-filter, puis CDEF/deblock.
Aucun faux pixel, jamais.

## Implémenté (100 % asm, aucune librairie, aucun état global)

- **Porte séquence** : `enable_filter_intra` (bit0 de
  `AV_FILTER_INTRA_BITS`) accepté ; `enable_intra_edge_filter`
  (bit1) toujours refusé, dans `Avif2Coverage` (avif2.inc, bit
  diag1 32768 désormais « edge-filter seul ») et en défense
  dans `Av1TileDecode` (avif3.inc). CDEF/restoration/deblock
  inchangés refusés.
- **Syntaxe tuile** `filter_intra_mode_info` (spec 5.11.24),
  à sa place exacte après uv_mode/angle_uv (palette absente :
  SCT refusé) : lu seulement si `enable_filter_intra`,
  `YMode == DC_PRED`, `Max(Block_Width, Block_Height) <= 32`.
  `use_filter_intra` symbole CDF `TileFilterIntraCdf[MiSize]`,
  puis `filter_intra_mode` CDF unique si use=1. CDF par défaut
  spec ajoutées à `av1_tables.inc` (22×3 + 6 mots,
  `A3_CDF_TOTAL_BYTES` 11098 → 11242, copiées/adaptées comme
  les autres, `disable_cdf_update` respecté par l'entropie).
- **Prédiction récursive** 7.11.2.3 dans `A3PredictIntra`
  (plan luma uniquement, par bloc tx, patches 4×2,
  `Intra_Filter_Taps` repris de la réserve prouvée avif-v48-c,
  `Clip1(Round2Signed(pr,4))`, bords AboveRow/LeftCol déjà
  construits spec par avif3). Garde défensive tx > 32 →
  erreur propre, jamais de faux pixel.
- **`intraDir` du type de transformée** (spec 9.3) :
  `Filter_Intra_Mode_To_Intra_Dir = {DC,V,H,D157,DC}` quand
  use_filter_intra, au lieu de YMode, dans
  `A3TransformTypeRead`. Point facile à rater, couvert par le
  MAE=0 (modes V/H/D157 exercés).
- **Trace type6** nouvelle (row, col, MiSize, mode) à chaque
  bloc use_filter_intra=1 : c'est elle qui prouve que la
  syntaxe est exercée, pas seulement acceptée.
- Version candidate : `APP_VERSION "v49"`, `RENDER_VERSION`
  44 → 45 (fenêtre cache 45 seule, littéral CacheLoad aligné),
  workneed wrapper +144 o (CDF), `build.bat` cible v49.

Bug trouvé et corrigé pendant la preuve : première version de
la prédiction sans offset (x,y) du bloc tx (écriture au coin
du plan, MAE ~70) ; variante « syntaxe seule, prédiction DC »
MAE ~3–15 a isolé la syntaxe (correcte) de la prédiction
(fausse), puis correction des 3 accès pred → MAE = 0 partout.

## Preuves

`tests/avif/test_filter_intra.py` (nouveau, relançable,
`--quick` possible) + corpus stocké
`tests/avif/corpus_filter_intra/` (6 fichiers,
`gen_corpus_filter_intra.py`) :

- Corpus contraint libaom : `enable-filter-intra=1`,
  `enable-intra-edge-filter=0`, `enable-cdef=0`,
  `enable-restoration=0`, `loopfilter-control=0`,
  palette/intrabc off ; tier forcé (smooth/paeth off) et tier
  complet (smooth/angle-delta/CfL actifs). Motifs déterministes
  + bruit : sans bruit, libaom détecte du screen-content et
  pose `allow_sct=1` (refusé) — constaté, contourné côté
  corpus, pas côté décodeur. 16 fichiers générés
  (16×16 → 256×192, impair 63×65, mono, crf 5..35) :
  **MAE = 0 tous**, **319 blocs filter-intra** décodés,
  modes {0:108, 1:20, 2:10, 3:158, 4:23} (5/5),
  MiSizes {1,2,3,4,5,6,8,9,16,17,19} (4x8, 8x4, 8x8, 8x16,
  16x8, 16x16, 32x16, 32x32, 4x16, 16x4, 32x8).
  Corpus stocké : 6/6 MAE = 0, blocs FI présents chacun,
  masque couverture 0, filterbits=1, tx_mode=2, lf=0 vérifiés.
- Wrapper `DecodeAvifNative` sur fichier FI stocké : code 1,
  BGRA exact. Contrôles négatifs (même motif) : edge-filter=1,
  CDEF actif, deblock actif → refus propre code 1 chacun.
- Régression : corpus_phase2 4/4 MAE = 0 ; corpus réel
  0 décodé / 27 refusés ; `test_avif3.py` complet OK
  (variantes jusqu'à 1024×768, wrapper, grow, budget, fuzz
  300, win64) ; `test_avif2.py` OK (masque de référence mis à
  jour : bit 32768 = edge seul ; blocages réels edge 27,
  CDEF 23, deblock 21 inchangés en nombre).
- **Fuzz 300** mutations/troncatures sur un fichier
  filter-intra : aucun crash, codes propres.
- Assemblage `nasm -f win64 main.asm` OK (9 warnings
  préexistants), lien mingw OK, imports vérifiés (6 DLL
  système, aucune librairie de décodage).

## Limites restantes

- Corpus réel 0/27 (edge-filter 27/27, CDEF 23/27, deblock
  21/27, chroma 8/27, profondeur 5/27, multi-tuiles 2/27…).
- Bloc 4x4 en use_filter_intra=1 non exercé par l'encodeur
  du corpus (primitive 4x4 prouvée en réserve C ; la ligne
  CDF MiSize=0 n'est exercée qu'en use=0 si bloc DC 4x4).
- `reduced_tx_set=1` / `disable_cdf_update=1` toujours non
  exercés par un encodeur de test (inchangé v48).
- Intégration au projet principal, push GitHub et test PC de
  Jerome : à décider par lui. À l'intégration : reprendre les
  fichiers modifiés ci-dessous, bumper version/cache comme
  fait ici, revalider log + un AVIF FI du corpus stocké.

## Fichiers modifiés / ajoutés (dans la copie uniquement)

Modifiés : `avif3.inc` (+224 lignes : porte, syntaxe,
prédiction, intraDir, taps, trace), `av1_tables.inc` (CDF
filter-intra), `avif2.inc` (porte edge seul), `main.asm`
(v49, cache 45, workneed, commentaires), `build.bat`,
`README.md`, `tests/avif/test_avif2.py` (référence masque),
`tests/avif/README-tests.md`.
Ajoutés : `RAPPORT-AVIF-V49-FILTERINTRA.md`,
`tests/avif/test_filter_intra.py`,
`tests/avif/gen_corpus_filter_intra.py`,
`tests/avif/corpus_filter_intra/*.avif` (6),
`navigateur-vignettes-v49.exe`.
Inchangés notamment : `avif.inc` (parseur, bits séquence déjà
lus), tous les autres décodeurs.
