# Rapport AVIF v51 — chantier C : tuiles / SB128 / alpha / lossless

Copie isolée `avif-v51-tiles-alpha/` (le projet principal
`navigateur-vignettes-asm` n'a pas été touché). Produit 100 %
assembleur NASM x64 maison, aucune librairie de décodage ;
ffmpeg/libaom/libdav1d uniquement côté test/référence.
Date : 2026-12-25.

## Résultat mesuré

**Corpus réel : 11/27 décodés exacts via wrapper, 16/27 refusés
proprement** (v50 : 7/27). Gain mesuré +4, par impact :

| Chantier | Fichiers réels débloqués | Preuve |
|---|---|---|
| Multi-tuiles | `real_1024x768_tiles2x2`, `real_1024x768_tiles4x1` | MAE=0 tuile + wrapper |
| Lossless | `real_64x48_crf0` | MAE=0 tuile + wrapper |
| Alpha | `real_64x48_alpha` | BGRA+alpha exact wrapper |
| SB128 | aucun fichier réel | corpus généré MAE=0 |

Décodés exacts (11) : 1024×768, tuiles 2×2, tuiles 4×1, 640×480,
333×257, 127×63, 64×48 420, 64×48 gray, 64×48 crf0 (lossless),
64×48 alpha, 8×800.
Refusés proprement (16, masques diag1) : chroma 8 (444/422/GBR,
dont lossless444), profondeur 5, SCT 1, grain 1, plus portes
renforcées (restoration séquence, petites tailles 1×1/2×2/3×5,
800×8 restoration). Jamais de faux pixel, jamais d'alpha ignoré.

## Implémentation

- **Tuiles ≤ 32** (`avif.inc`, `avif2.inc`, `avif3.inc`) :
  stockage des tuiles par `tile_id` (groupes multiples, ordre
  quelconque), validation défensive des bornes MI (starts
  monotones, multiples du superbloc, extents dans l'item), CDF et
  contextes coeff réinitialisés par tuile, disponibilités
  partition/mode bornées à la tuile, `BlockDecoded` borné par
  `MiColEnd/MiRowEnd` de la tuile (spec `decode_tile`) — ce
  dernier point corrigeait l'edge-filter aux frontières de tuile
  (diff mesurée 2 880 octets sur tuiles 4×1 avant correction,
  0 après). Deblock/CDEF traversent les frontières comme en
  mono-tuile : prouvé MAE=0 avec LF/CDEF actifs (voir corpus).
- **SB128** (`avif3.inc`, `av1_tables.inc`) : CDF partition W128
  spec 9.3 ajoutée (4 contextes × 9 entrées, 8 symboles, pas de
  HORZ_4/VERT_4 ; `split_or_horz/vert` sans le terme _4 en 128),
  `residual()` réécrit en chunks 64×64 spec 5.11.34 (ordre
  chunkY/chunkX/plane/y/x — cause des échecs SB128 lossy avant
  correction), `BlockDecoded` 3×34×34, propagation `read_cdef`
  aux cellules 64×64 couvertes.
- **Alpha** (`avif.inc`, `main.asm`) : `AvifParseAlpha` (item
  alpha, extents, ispe, av1C alpha stockée sans écraser le
  primaire), porte wrapper complète (couverture alpha, profil 0,
  8 bits, mono exigé, dimensions == primaire, pas
  delta_q/delta_lf/restoration, tx/base_q cohérents), décodage du
  plan alpha mono puis dispersion dans le canal A du BGRA,
  budget pixel doublé, workneed + w×h. Hors sous-ensemble alpha
  = refus code 4, jamais ignoré.
- **Lossless** (`avif2.inc`, `avif3.inc`) : WHT inverse réécrite
  selon spec 7.13.2.10 + 7.13.3 (lignes shift 2, clamp
  intermédiaire ±32768 à 8 bits, colonnes shift 0), tx 4×4 seul,
  déquant base_q=0. **Cause racine du blocage 4:2:0 trouvée dans
  la spec 8.3.2** : en lossless, la CDF `uv_mode` CfL n'est
  autorisée que si `get_plane_residual_size(MiSize,1)` vaut
  BLOCK_4X4 ; sinon CDF sans CfL. L'ancien choix (max ≤ 32)
  désynchronisait l'entropie dès le premier bloc chroma > 4×4
  (grad16×16 : MAE 27,9 → 0 après correction).

## Preuves (`tests/avif/test_avif_v51_tiles_alpha.py`)

MAE=0 contre ffmpeg/libdav1d, corpus généré libaom vérifié par
`ref_avif.py` (pas seulement l'intention d'encodage) :

- Tuiles : 2×1, 1×2, 2×2, 4×1, 4×1 LF actif (crf45, LF
  [7,7,0,10], CDEF on), 2×2 impair 255×191.
- SB128 : 256×192, 255×191, const 128×128, gray 256×256,
  lossless 256×192, SB128+tuiles 2×2 (`use128=1` vérifié).
- Lossless : grad16×16, photo 64×48/32×32, gray, impair
  127×63, lossless+tuiles 2×1 (`coded_lossless=1, base_q=0`).
- Alpha : réel + synthétiques `syn_alpha_idat`,
  `syn_alpha_iref_auxc`, BGRA exact canal A compris.
  (ffmpeg/libaom local ne produit pas d'item alpha AVIF depuis
  yuva420p : alpha généré non couvert, alpha réel/synthétique
  couvert.)
- Corpus réel wrapper : **11/27 exacts, 16 refus propres**,
  YUV de chaque décodé revérifié MAE=0.
- Fuzz mutations/troncatures tuiles+lossless+alpha+SB128,
  tuile + wrapper, aucun crash (200 cas en `--quick`, 600 en
  complet).
- Assemblage win64 de l'ensemble intégré OK.

Régressions rejouées dans la copie (adaptées au compte 11/27,
contrôles MAE=0 inchangés) : `test_avif2.py` (couverture :
masques tuiles/alpha mis à jour, fuzz 500+300), `test_avif3.py
--quick` (wrapper 11 décodés/16 refusés, grow/budget, fuzz 100),
`test_avif_v50.py --quick` (11/27, fuzz 200).

## Version / build

- `APP_VERSION "v51"`, `RENDER_VERSION` 46 → **47** (pixels AVIF
  nouveaux), fenêtre cache 47 seule, log `navigateur-v51.log`,
  cible `navigateur-vignettes-v51.exe` (`build.bat`).
- `main.asm` assemblé win64 (NASM) et lié en exe Linux/mingw
  pour contrôle : imports limités à COMCTL32/GDI32/KERNEL32/
  ole32/SHELL32/USER32, aucune librairie de décodage.
  SHA-256 de l'exe de contrôle :
  `42738ed765507c704b3ef1c1973e289d1a5058777bf053462ec00ff7e352b112`.
- Lignes : `avif.inc` 4 399, `avif2.inc` 1 284, `avif3.inc`
  9 478, `av1_tables.inc` 1 697, `main.asm` 12 562.

## Limites restantes (refus propre)

Tuiles > 32, alpha non mono / ≠ 8 bits / dimensions différentes,
lossless 4:4:4 (chroma = autre chantier), chroma 422/444/GBR,
profondeur 10/12 bits, restoration, delta_lf, delta_q,
segmentation, SCT/palette/intrabc, superres, grain, qmatrix,
profil ≠ 0, dimensions > 4096. Validation finale sur le PC de
Jerome encore à faire avant intégration au principal (décision
du parent ; rien poussé sur GitHub).
