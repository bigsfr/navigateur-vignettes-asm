# AVIF v49 — filter-intra + intra-edge-filter intégrés (2026-12-25)

Intégration dans le projet principal des deux copies prouvées
`avif-v49-filterintra/` (filter-intra MAE=0, 319 blocs) et
`avif-v49-edge/` (edge filter/upsample MAE=0, 22 cas).
Rapports d'origine conservés : `RAPPORT-AVIF-V49-FILTERINTRA.md`,
`RAPPORT-AVIF-V49-EDGE.md`. Exe/zip v49 produits (§6), push
GitHub `bigsfr/navigateur-vignettes-asm` main (§7).

## 1. Résultat honnête

**Filter-intra ET intra-edge-filter AV1 sont décodés jusqu'aux
pixels, ensemble inclus, MAE = 0 contre ffmpeg/libdav1d**, dans
le sous-ensemble v48 par ailleurs : profil 0, 8 bits, mono/4:2:0,
keyframe intra `primary_ref=7`, superbloc 64, 1 tuile,
**CDEF / loop restoration désactivés en séquence, loop filter
= 0 (deblocking refusé)**, pas SCT/intrabc/palette/segmentation/
delta_q/qmatrix/superres/grain/alpha/lossless, tx largest/select,
≤ 4096×4096, matrice BT.601/709 (non spécifiée → 601).
Tout le reste : refus propre avant tout pixel (placeholder
raison=7, detail 72), jamais de faux pixel.

**Corpus réel : 0/27 débloqué, 27/27 refusés proprement**
(mesuré via wrapper, §5). Les deux portes levées ne suffisent
pas : blocages restants CDEF actif 23/27, deblocking 21/27,
chroma hors mono/420 8/27, profondeur ≠ 8 5/27, multi-tuiles
2/27, SCT 1/27, grain 1/27, alpha 1/27. Deux fichiers à masque
de couverture 0 restent refusés par les portes renforcées :
`real_1x1_420.avif` (restoration activée en séquence) et
`real_64x48_crf0.avif` (lossless). Prochains chantiers par
impact : CDEF, puis deblocking.

## 2. Fusion (sans perte)

- `avif3.inc` : fusion 3 voies base v48 (5 973 lignes) +
  filter-intra (6 197) + edge (6 597) → **6 807 lignes**.
  2 conflits seulement : en-tête (réécrit, les deux acceptés)
  et **collision d'offset d'état 436** (`ST_ENABLEFI` côté FI,
  `ST_EDGE_EN` côté edge) → `ST_EDGE_EN` déplacé à **448**
  (libre, après `ST_FIMODE` 444 ; état 1 024 o inchangé).
  Vérification anti-perte : toute ligne ajoutée par chaque
  copie vs base est présente dans la fusion, sauf les lignes
  de porte/en-tête contradictoires réécrites (§3).
- `av1_tables.inc` : version filter-intra verbatim (CDF
  `Default_Filter_Intra_Cdf[22][3]` + mode `[6]`,
  `A3_CDF_TOTAL_BYTES` 11 098 → 11 242 ; edge n'y touchait pas).
- `avif2.inc` : porte `Avif2Coverage` — le bit 32768 n'est plus
  jamais posé (filter-intra bit0 et edge bit1 acceptés) ;
  CDEF (bit 128, forces non nulles) et deblock (bit 512,
  niveaux LF non nuls) inchangés refusés. Alias historiques
  `AV2_BLK_FILTERINTRA`/`AV2_BLK_EDGEFILTER` conservés.
- `avif.inc` inchangé (bits séquence déjà parsés, identique
  dans les trois copies, SHA-256 vérifié).
- Interaction FI×edge : un bloc `use_filter_intra=1` est DC
  luma, prédiction récursive 7.11.2.3 par tx ; l'edge filter
  ne s'applique qu'aux tx directionnels (angle ≠ 90/180) du
  même fichier — les deux chemins coexistent dans
  `A3PredictIntra`, prouvé par le corpus combiné (§5).
  Buffers de bord edge décalés +2 (upsample `buf[-2]`),
  workneed wrapper `512+512` → `520+520`, CDF +144 o.

## 3. Portes levées / maintenues

Levées, uniquement : `enable_filter_intra` (syntaxe tuile
5.11.24 après uv/angle si DC et bloc ≤ 32, CDF par MiSize +
mode, prédiction récursive, `intraDir` transformée
{DC,V,H,D157,DC}, trace type6) et `enable_intra_edge_filter`
(aucun bit par bloc ; filter corner 7.11.2.7, `filterType`
7.11.2.8 depuis modes smooth voisins MI, force 7.11.2.9,
upsample 7.11.2.10/11, noyaux 7.11.2.12, trace type9).
Défense en profondeur : `Av1TileDecode` relit les deux bits
dans `ST_ENABLEFI`/`ST_EDGE_EN` et refuse tout masque de
couverture non nul, CDEF/restoration séquence, etc.
Maintenues : CDEF, deblocking, restoration et tout le reste
du sous-ensemble v48. Négatifs rejoués : CDEF actif, deblock
actif, restoration active → refus code 1 (tuile) chacun,
y compris en combinaison FI+edge.

Bug corrigé au passage (copie filter-intra) : fenêtre cache
`cmp 45 / jb` + `cmp 44 / ja` (aucune version acceptée) →
45/45, fenêtre 45 seule comme annoncé.

## 4. Version

`APP_VERSION "v49"` (titre/log `navigateur-v49.log`/exe),
`build.bat` cible `navigateur-vignettes-v49.exe`,
**`RENDER_VERSION` 44 → 45** (pixels AVIF nouveaux, fenêtre
cache 45 seule), README section v49, `szVersion` à jour.

## 5. Preuves rejouées sur les sources intégrées

- **Combiné FI+edge** `tests/avif/test_avif_v49.py` (nouveau) :
  corpus contraint libaom FI=1+edge=1, CDEF/restoration/deblock
  off, tiers forcé (smooth/paeth off) et complet, flags vérifiés
  par `ref_avif.py` : **18 fichiers générés MAE=0** (16×16 →
  512×384, impairs 63×65/37×29, mono, crf 5..35), **424 blocs
  filter-intra** (modes {0:148, 1:29, 2:12, 3:177, 4:58}),
  **1 453 tx edge** (trace type9) ; corpus stocké
  `corpus_fi_edge/` **8/8 MAE=0** ; wrapper BGRA exact ;
  négatifs CDEF/deblock/restoration refus code 1 ;
  **corpus réel wrapper 0/27 décodé, 27 refusés**, masques
  diag1 {0:2, 2:2, 128:2, 640:8, 641:2, 642:3, 643:3, 648:2,
  672:1, 1664:1, 2688:1} (640 = CDEF+deblock) ;
  **fuzz 500** mutations/troncatures combiné sans crash
  (tuile + wrapper).
- **Filter-intra seul** `test_filter_intra.py` rejoué :
  **319 blocs**, modes 5/5, corpus stocké 6/6 MAE=0, combiné
  FI+edge MAE=0, négatifs CDEF/deblock refusés, réel 0/27,
  fuzz 300 OK.
- **Edge seul** `test_avif_edge.py` rejoué : 22 cas générés +
  22/22 corpus stocké MAE=0, différentiel edge on/off
  (10 106 octets de référence différents, MAE=0 des deux
  côtés), helpers vs référence spec, combiné FI (edge 0/1)
  MAE=0, refus CDEF/restoration/SCT/deblock, phase1 0/47,
  fuzz 500, assemblage win64 OK.
- **Régressions** : `test_avif3.py` OK (phase2 4/4, variantes
  jusqu'à 1024×768, wrapper/grow/budget, réel 0/27, fuzz 300) ;
  `test_avif2.py` OK (masques sans 32768 : CDEF 23, deblock 21,
  chroma 8, depth 5, tuiles 2, SCT/grain/alpha 1) ;
  `test_avif.py` 47/47 + corruptions 36/36 + fuzz 300 ;
  `test_v27.py` 30/30 ; **`tests/run_tests.py` 6/6 OK +
  assemblage NASM win64** (788 377 o, 9 warnings préexistants).

## 6. Build / livrables

Build Linux comme les versions précédentes : `nasm -f win64`
+ `x86_64-w64-mingw32-ld -e WinMain --subsystem windows`
(GoLink reste le chemin `build.bat`). Exe **791 600 o**
(v48 : 783 935 o), PE32+ GUI x86-64, **imports exactement
COMCTL32, GDI32, KERNEL32, ole32, SHELL32, USER32** — aucune
librairie de décodage. Livrables `~/workspace/your_files/` :
`navigateur-vignettes-v49.exe` et
`navigateur-vignettes-v49-sources.zip` (liste v48 + rapports
v49, tests FI/edge/combiné, corpus stockés ; ni exe/obj/.bak/
__pycache__), copies dans le dossier projet.
Reste la validation PC de Jerome : log `navigateur-v49.log`,
un AVIF combiné `corpus_fi_edge/` affiché, AVIF réels en
placeholder raison=7 detail 72, cache 45 redécodé une fois.

## 7. GitHub

Poussé sur `bigsfr/navigateur-vignettes-asm` main en snapshot
texte (même périmètre que le zip sources, sans binaires),
enregistrement de synchronisation tenu à jour. Détail du
commit dans le rapport de livraison.

## 8. Fichiers modifiés / ajoutés

Modifiés : `main.asm` (v49, cache 45/45, workneed, commentaires,
szVersion), `avif3.inc` (fusion), `av1_tables.inc` (CDF FI),
`avif2.inc` (porte FI+edge), `build.bat`, `README.md`,
`tests/avif/test_avif2.py` (masque), `tests/avif/ref_avif.py`
(bits FI/edge/LF/CDEF exposés), `tests/avif/README-tests.md`.
Ajoutés : `RAPPORT-AVIF-V49.md` (+ rapports FI/edge d'origine),
`tests/avif/test_avif_v49.py`, `test_filter_intra.py`,
`gen_corpus_filter_intra.py`, `test_avif_edge.py`,
`harness_edge_helpers.asm`, corpus `corpus_fi_edge/` (8),
`corpus_filter_intra/` (6), `corpus_edge/` (22).
Sauvegardes locales `*-v48.*.bak`. Inchangés notamment :
`avif.inc`, `decoders.inc`, `jp2.inc`, `securite.inc`,
`formats.inc` (342 formats, 430 extensions).

## 9. Limites restantes

- Corpus réel 0/27 : CDEF (23/27) et deblocking (21/27)
  restent les portes suivantes ; briques C en réserve,
  syntaxe tuile + preuve MAE=0 par classe requises.
- Bloc 4x4 `use_filter_intra=1` non exercé par l'encodeur
  (inchangé) ; `reduced_tx_set`/`disable_cdf_update` non
  exercés (inchangé v48).
- Décodage scalaire, budget pré-chargé inchangé (~7,5 Mpx).
