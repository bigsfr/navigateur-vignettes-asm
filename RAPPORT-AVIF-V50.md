# AVIF v50 — deblocking + CDEF intégrés (2026-12-25)

Intégration dans le projet principal des deux copies prouvées
`avif-v50-cdef/` (CDEF MAE=0 seul, `RAPPORT-AVIF-V50-CDEF.md`) et
`avif-v50-deblock/` (deblock MAE=0 seul,
`RAPPORT-AVIF-V50-DEBLOCK.md`), rapports d'origine conservés.
Exe/zip v50 produits (§6), push GitHub
`bigsfr/navigateur-vignettes-asm` main (§7). 100 % assembleur
NASM x64, aucune librairie de décodage (ffmpeg/libaom/dav1d côté
test uniquement).

## 1. Résultat honnête

**Deblocking (loop filter 7.14) ET CDEF (7.15) AV1 sont décodés
jusqu'aux pixels, ensemble inclus, MAE = 0 contre
ffmpeg/libdav1d**, ordre spec deblock puis CDEF, dans le
sous-ensemble v49 par ailleurs : profil 0, 8 bits, mono/4:2:0,
keyframe intra `primary_ref=7`, superbloc 64, 1 tuile,
filter-intra + intra-edge-filter acceptés, **loop restoration
refusée** (séquence), **delta_lf par bloc refusé**, pas
segmentation/delta_q/qmatrix/SCT/intrabc/palette/superres/grain/
alpha/lossless, tx largest/select, ≤ 4096×4096. Tout le reste :
refus propre avant tout pixel (placeholder raison=7, detail 72),
jamais de faux pixel.

**Corpus réel : 7/27 décodés exacts, 20/27 refusés proprement**
(mesuré via wrapper, §5) — premiers AVIF réels affichés.
Décodés, tous CDEF + deblock actifs, MAE=0 vs dav1d :
`real_1024x768_420`, `real_640x480_420`, `real_333x257_420`,
`real_127x63_420`, `real_64x48_420`, `real_64x48_gray`,
`real_8x800_420`. L'attente « au moins 8 » n'est pas tenue, et
c'est mesuré, pas contourné : le 8e fichier bloqué par le seul
deblock au masque de couverture 512 de la copie CDEF,
`real_800x8_420`, a `enable_restoration=1` en séquence
(`uses_lr=0`, masque 0 désormais) et reste refusé par la porte
renforcée, restoration refusée v50. Masques diag1 des 20 refusés :
{0:5, 1:2, 2:5, 3:3, 8:2, 32:1, 1024:1, 2048:1} (0 = portes
renforcées : restoration séquence ×4 dont 800×8, lossless crf0 ;
aucun bit 128 CDEF ni 512 deblock). Blocages restants : chroma
hors mono/420 8/27, profondeur ≠ 8 5/27, multi-tuiles 2/27,
SCT/grain/alpha 1/27 chacun.

## 2. Fusion (sans perte)

Base v49 : `avif.inc` 4 189, `avif2.inc` 1 307, `avif3.inc`
6 807 lignes. Fusionné : **4 237 / 1 296 / 8 977 lignes**.
Vérification anti-perte (comptage de lignes ajoutées par chaque
copie vs base, présentes dans la fusion) : seules manquent les
lignes de porte/en-tête contradictoires réécrites (§3), les
offsets d'état déplacés et la trace renumérotée ci-dessous.
Aucun label ni `%define` en double.

- `avif.inc` : version deblock verbatim (CDEF n'y touchait pas) —
  `lf_ref_deltas[8]`/`lf_mode_deltas[2]`/`delta_lf_*`/
  `lf_delta_update`/`delta_q_res` stockés en info 3912–3971
  (zone libre, après `AV_DEADLINE` 3904 qword ; aucun conflit
  avec les champs CDEF existants), défauts spec, niveaux chroma
  remis à 0, lossless/intrabc forcés spec.
- `avif2.inc` : `Avif2Coverage` c7 (CDEF) et c9 (deblock) ne
  posent plus les bits 128/512 (alias historiques conservés) ;
  nouveau bit `AV2_BLK_DELTA_LF` 131072 si `delta_lf_present`.
- `avif3.inc` : en-tête réécrit (les deux acceptés) ;
  **collision d'offsets d'état 452+** (CDEF 452–548, LF
  452–532) → état loop filter déplacé à **552** (`ST_LF_LEVEL`
  552, `ST_LF_SHARP` 568, `ST_LF_DELTA_EN` 572,
  `ST_LF_REFDELTA` 576, `ST_LF_MODEDELTA` 608, `ST_LF_STRUCT`
  616 q, `ST_LF_EDGES` 624 ; état 1 024 o inchangé, aucun
  chevauchement avec `ST_CDEF_*` 452–548) ; **collision trace
  type 10** (cdef_idx côté CDEF, bord filtré côté deblock) →
  bord deblock renuméroté **type 12** (10/11 = CDEF), code,
  commentaire et tests alignés ; porte `Av1TileDecode` :
  paramètres CDEF relus + bornes défensives (copie CDEF),
  refus explicites `delta_lf_present` et
  `enable_restoration`, défense LF de la copie CDEF retirée ;
  état LF chargé depuis l'info ; workspace : copies CurrFrame
  CDEF + grille idx, puis struct params deblock 192 o ;
  **appel ordre spec : `A3LoopFilter` (7.14) puis
  `A3CdefProcess` (7.15)**, après `exit_symbol`, avant crop,
  restoration jamais appelée ; `read_cdef` après `skip` dans
  `A3ModeInfo` (copie CDEF) ; les deux filtres appendus en fin
  de fichier, labels disjoints (`A3Cdef*`/`A3Constrain` vs
  `A3Lf*`/`A3LoopFilter`).
- `main.asm` : wrapper `DecodeAvifNative` — CDEF et deblock
  acceptés, refus explicites `delta_lf_present` et
  `enable_restoration` (défense en plus du masque), workneed
  majoré des copies CDEF (copie CDEF) + 192 o struct deblock.
- `av1_tables.inc` inchangé (aucune CDF CDEF/LF n'existe).

## 3. Portes levées / maintenues

Levées, uniquement : CDEF (syntaxe `read_cdef` `L(cdef_bits)`
par cellule 64×64, filtre 7.15 direction/variance/damping/
pri/sec/constrain/clip, mono + 4:2:0) et deblocking (niveaux/
sharpness/deltas frame header, décision/taille/force/sample
filter 7.14, filterSize 4/8/16 luma et 4/8 chroma, mode deltas
sans effet en intra). Maintenues : restoration (séquence),
delta_lf par bloc, et tout le reste du sous-ensemble v49.
Négatifs rejoués : restoration active (CDEF+deblock actifs
aussi), `delta_lf_present=1` par chirurgie (combiné aussi) →
refus code 1 chacun.

## 4. Version

`APP_VERSION "v50"` (titre/log `navigateur-v50.log`/exe),
`build.bat` cible `navigateur-vignettes-v50.exe`,
**`RENDER_VERSION` 45 → 46** (pixels AVIF nouveaux, fenêtre
cache 46 seule), README section v50, `szVersion` à jour.

## 5. Preuves rejouées sur les sources intégrées

- **Combiné CDEF+deblock** `tests/avif/test_avif_v50.py`
  (nouveau) : corpus libaom `enable-cdef=1:loopfilter-control=1`
  (les deux vérifiés actifs par `ref_avif.py` fusionné : niveaux
  LF non nuls, forces CDEF non nulles) **12 fichiers MAE=0**
  (63×65 → 512×384, mono, crf 15–55), **182 idx CDEF**,
  **10 987 blocs 8×8** directions 0–7 toutes présentes,
  **28 133 bords deblock** (plans 0/1/2, passes 0/1, filterSize
  luma 4/8/16 et chroma 4/8) ; chirurgie LF sur fichier combiné
  (niveaux 1/63/asymétriques, sharpness 7/3, tuile+CDEF
  inchangés) MAE=0, différentiel 31 069 octets ; négatifs
  restoration/delta_lf refus code 1 ; wrapper BGRA exact ;
  **corpus réel wrapper 7/27 décodés exacts, 20 refusés** (§1) ;
  **fuzz 500** combiné sans crash (tuile + wrapper).
- **CDEF seul** `test_avif_cdef.py` rejoué : 21 générés MAE=0
  (cdef_bits {0:11, 1:3, 2:6, 3:1}, damping {3:6, 4:11, 5:2,
  6:2}, 570 idx valeurs 0–7, 35 728 blocs 8×8), corpus stocké
  `corpus_cdef/` 8/8, différentiel on/off (17 077 et 4 octets),
  combinaisons FI/edge, deblock+CDEF et deblock seul désormais
  exacts, helpers spec 7.15, réel 7/27, fuzz 500.
- **Deblock seul** `test_avif_deblock.py` rejoué : 16 naturels
  MAE=0 (13 453 bords, distribution complète), chirurgies
  niveaux/sharpness 0–7/delta_enabled/delta_update (ref/mode
  deltas dont −64) MAE=0, corpus stocké `corpus_deblock/` 9/9,
  CDEF+deblock exact, négatifs restoration/delta_lf, réel 7/27,
  champs info asm vs référence 36 fichiers exacts, fuzz 500.
- **Régressions** : `test_avif_v49.py` (combiné FI+edge 18
  MAE=0, 424 blocs FI, 1 453 tx edge, CDEF/deblock exacts,
  réel 7/27, fuzz 500) ; `test_filter_intra.py` (319 blocs,
  réel 7/20, fuzz 300) ; `test_avif_edge.py` (22 cas + 22/22
  stockés, différentiel, phase1 22 décodés dont 3 synthétiques
  conteneur `syn_*` décodés asm mais inouvrables par ffmpeg —
  aucune référence pixel, comptabilisés à part, jamais un réel —
  fuzz 500, win64) ; `test_avif3.py` (phase2, variantes
  1024×768, wrapper/grow/budget, réel 7/20, fuzz 300, win64) ;
  `test_avif2.py` (masques sans 128/512 : chroma 8, depth 5,
  tuiles 2, SCT/grain/alpha 1, 12 réels masque 0 dont 5 refusés
  par portes renforcées) ; `test_avif.py` 47/47 + corruptions
  36/36 + fuzz 300 ; `test_v27.py` 30/30 ;
  **`tests/run_tests.py` 6/6 OK + assemblage NASM win64**
  (803 676 o, 6 warnings préexistants hors AVIF).
- Défauts de test latents corrigés au passage (réel gray comparé
  en yuv420p dans cdef/filter-intra, latent tant que 0 réel
  décodait ; liste « hors sous-ensemble » de test_avif3).

## 6. Build / livrables

Build Linux comme les versions précédentes : `nasm -f win64` +
`x86_64-w64-mingw32-ld -e WinMain --subsystem windows` (GoLink
reste le chemin `build.bat`). Exe **806 636 o** (v49 : 791 600 o),
PE32+ GUI x86-64, **imports exactement COMCTL32, GDI32,
KERNEL32, ole32, SHELL32, USER32** — aucune librairie de
décodage. Livrables `~/workspace/your_files/` :
`navigateur-vignettes-v50.exe` et
`navigateur-vignettes-v50-sources.zip` (périmètre v49 + rapports
v50 ×3, tests combiné/CDEF/deblock, harnais helpers/info, corpus
stockés `corpus_cdef/` 8 + `corpus_deblock/` 9 ; ni exe/obj/.bak/
__pycache__), copies dans le dossier projet.
Reste la validation PC de Jerome : log `navigateur-v50.log`, un
AVIF réel décodé (p. ex. `real_64x48_420.avif`) et un combiné
affichés, AVIF hors sous-ensemble en placeholder raison=7
detail 72, cache 46 redécodé une fois.

## 7. GitHub

Poussé sur `bigsfr/navigateur-vignettes-asm` main en snapshot
texte (même périmètre que le zip sources, sans binaires),
enregistrement de synchronisation tenu à jour. Détail du commit
dans le rapport de livraison.

## 8. Fichiers modifiés / ajoutés

Modifiés : `avif.inc` (deltas LF/delta_lf stockés), `avif2.inc`
(portes CDEF+deblock, bit delta_lf), `avif3.inc` (fusion),
`main.asm` (v50, cache 46, wrapper, workneed), `build.bat`,
`README.md`, `tests/avif/ref_avif.py` (fusion cdef_bits/damping
+ champs LF/delta_lf/chirurgie), `harness_avif3.asm` (cap trace
1 048 576), `test_avif2.py`, `test_avif3.py`,
`test_filter_intra.py`, `test_avif_v49.py`, `test_avif_edge.py`,
`tests/avif/README-tests.md`.
Ajoutés : `RAPPORT-AVIF-V50.md` (+ rapports CDEF/deblock
d'origine), `tests/avif/test_avif_v50.py`, `test_avif_cdef.py`,
`test_avif_deblock.py`, `harness_cdef_helpers.asm`,
`harness_info.asm`, corpus `corpus_cdef/` (8),
`corpus_deblock/` (9). Sauvegardes locales `*-v49.*.bak`.
Inchangés notamment : `av1_tables.inc`, `decoders.inc`,
`jp2.inc`, `securite.inc`, `formats.inc` (342 formats,
430 extensions).

## 9. Limites restantes

- Corpus réel 7/27 : chroma 422/444 (8), profondeur 10/12 (5),
  multi-tuiles (2), restoration séquence (4, dont 800×8),
  lossless (2), SCT/grain/alpha (1 chacun) sont les portes
  suivantes, par impact.
- Chemins `skip=1` / cellule CDEF idx=-1 prouvés en synthétique
  seulement (inchangé copie CDEF) ; à revalider sur fichier réel
  dès qu'un encodeur en émettra dans le sous-ensemble.
- `reduced_tx_set`/`disable_cdf_update` non exercés (inchangé).
  Décodage scalaire, budget pré-chargé inchangé (~7,5 Mpx).
