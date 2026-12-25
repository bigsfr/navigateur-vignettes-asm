# AVIF v49-edge — intra edge filter + edge upsample (copie isolée)

Chantier isolé dans `~/workspace/your_files/avif-v49-edge/`.
**Le projet principal `navigateur-vignettes-asm` n'a pas été touché**
(`avif.inc` / `avif2.inc` / `av1_tables.inc` copiés verbatim,
SHA-256 identiques ; seul `avif3.inc` diffère, 5 973 → 6 597 lignes).

## 1. Résultat

**`enable_intra_edge_filter=1` est décodé jusqu'aux pixels, MAE = 0
contre ffmpeg/libdav1d**, dans le même sous-ensemble que la v48 par
ailleurs : profil 0, 8 bits, mono/4:2:0, keyframe intra
`primary_ref=7`, superbloc 64, 1 tuile, **filter-intra / CDEF /
loop restoration désactivés en séquence, loop filter = 0**, pas de
SCT/intrabc/palette/segmentation/delta_q/qmatrix/superres/grain/
alpha/lossless, tx largest/select, ≤ 4096×4096.

Le corpus réel reste **0/27 décodé, 27/27 refusés proprement**
(filter-intra + CDEF + deblock toujours présents) : ce chantier seul
ne débloque aucun fichier réel, il retire un des trois blocages.
Aucun faux pixel : tout le reste est refusé avant tout pixel.

## 2. Syntaxe (point important)

**Il n'y a aucun bit par bloc pour l'edge filter.** Le seul élément
de syntaxe est `enable_intra_edge_filter` dans l'en-tête de séquence
(déjà parsé par `avif.inc` : `AV_FILTER_INTRA_BITS` bit 1, bit 0 =
`enable_filter_intra`). Par tx directionnel, tout est dérivé
(spec AV1 7.11.2.4) :

- `pAngle = Mode_To_Angle[mode] + angleDelta*3` ; si edge activé et
  `pAngle ∉ {90, 180}` :
- **filter corner** (7.11.2.7) si `90 < pAngle < 180` et `w+h ≥ 24` ;
- **filterType** (7.11.2.8 `get_filter_type`) : 1 si le bloc
  au-dessus **ou** à gauche (coordonnées MI du bloc, pas du tx,
  ajustements chroma 4:2:0 `c++/r--`, `c--/r++` selon parités
  `MiCol`/`MiRow`) utilise un mode smooth (9/10/11), lu dans les
  tableaux MI existants (0 = YModes, 1 = UVModes) ;
- **force** (7.11.2.9) par bord : fonction de `w+h`, `filterType`,
  `pAngle-90` (above, si `haveAbove`) / `pAngle-180` (left, si
  `haveLeft`) ; `numPx = min(w, maxX-x+1) + (pAngle<90 ? h : 0) + 1`
  (symétrique en left), filtre 5 taps `Intra_Edge_Kernel`
  (7.11.2.12) ;
- **upsample** (7.11.2.10/11) par bord, **sans condition
  haveAbove/haveLeft** : sélection sur `|delta| ∈ [1,39]` et
  `w+h ≤ 16` (filterType 0) / `≤ 8` (filterType 1),
  `numPx = w + (pAngle<90 ? h : 0)` (symétrique en left),
  noyau `(-1, 9, 9, -1)/16` avec clip ;
- boucle pixel directionnelle généralisée :
  `base = (idx >> (6-up)) + (j<<up)` / seuils `-(1<<up)` /
  `maxBase = (w+h-1)<<up` / `shift = ((idx<<up)>>1) & 0x1F`
  dans les trois régimes d'angle (`<90`, `90..180`, `>180`).

## 3. Changements dans `avif3.inc` (seul fichier produit modifié)

- Porte : `Avif2Coverage` met le bit 32768 pour filter-intra **ou**
  edge. `Av1TileDecode` ne lève la porte que si c'est le **seul**
  blocage **et** `enable_filter_intra=0` ; filter-intra=1 est refusé
  dans tous les cas (double contrôle). `ST_EDGE_EN` (offset 436,
  libre) reçoit le bit edge.
- Helpers nouveaux, aucune collision de label avec le projet :
  `A3EdgeStrength`, `A3EdgeUpsampleSel`, `A3EdgeFilter`,
  `A3EdgeUpsample`, `A3IsSmooth` (bornes MI défensives),
  `A3FilterType`, table `A3_EDGE_KERNEL`. Gardes dures :
  filtre `sz > 160` et upsample `numPx > 64` = retour sans écriture
  (impossibles par construction : `sz ≤ 129`, `numPx ≤ 16`).
- Buffers de bord décalés de +2 dans leur allocation (260 o au lieu
  de 256, +8 o de workspace au total) : l'upsample écrit `buf[-2]`
  à `ptr-1`, qui doit rester dans l'allocation et jamais écraser le
  tampon précédent (`ST_TBUF`).
- `A3PredictIntra` : pile 104 → 128 o (upA/upL/filterType/forces),
  processus edge avant le calcul dx/dy, boucle pixel généralisée.
  Edge désactivé ou angle 90/180 : chemin v48 inchangé.
- Trace type 9 (edge actif, angle ≠ 90/180, par tx directionnel) :
  `[9, plane|w<<8|h<<16|mode<<24, pAngle, filterType,
  strengthAbove (-1 sans bord), strengthLeft (-1 sans bord),
  upsampleAbove, upsampleLeft]` — sert aux assertions de couverture.

## 4. Preuves (`tests/avif/test_avif_edge.py`, ~19 s)

Corpus contraint généré libaom
(`enable-cdef=0:enable-restoration=0:enable-filter-intra=0:
enable-intra-edge-filter=1:loopfilter-control=0`, palette/intrabc
off), flags **vérifiés par le parseur Python indépendant**
(`tests/avif/ref_avif.py`, copie patchée pour exposer
filter/edge/LF/CDEF) : edge=1, filter-intra=0, CDEF=0,
restoration=0, LF=[0,0,0,0], SCT/intrabc=0, 1 tuile, superbloc 64.

- **22 cas générés MAE=0** (8×8 → 1024×768, impairs 37×29/63×65/
  127×63, mono, crf 5/10/15/25/28/30/35/40/63, cpu 2/4/6/8) +
  **22/22 du corpus sauvegardé `tests/avif/corpus_edge/` MAE=0**
  (régénérable : `--write-corpus`).
- Couverture trace (cas générés) : **2 626 tx directionnels**,
  filterType {0: 1 692, 1: 934}, strengthAbove
  {-1: 28, 0: 219, 1: 1 384, 2: 765, 3: 230}, strengthLeft
  {-1: 17, 0: 1 798, 1: 613, 2: 68, 3: 130},
  upsampleAbove=133, upsampleLeft=1 565, filter corner=221,
  bord absent + upsample : above 2, left 3 ; plans Y/U/V =
  1 934/346/346 ; modes 1..8 tous présents ; angles 36..212 ;
  tx 4×4, 4×8, 4×16, 8×4, 8×8, 8×16, 16×4, 16×8, 16×16, 32×16,
  32×32, 64×64.
- **Différentiel** : même image 128×96 encodée edge=1 / edge=0,
  références dav1d différentes sur 10 106 octets, asm MAE=0 dans
  les deux cas (le corpus dépend réellement de l'edge).
- **Helpers vs référence Python spec** : force + sélection
  exhaustives sur les tailles tx (19 100 cas), filtre 532 cas
  (sz 1..129 × forces 0..3), upsample 480 cas (numPx 1..16),
  gardes mémoire 0xA5 vérifiées autour des buffers.
- **Refus propres code 1** : filter-intra=1 (edge 0 et 1), CDEF
  séquence, restoration séquence, SCT (checker), deblocking
  (LF=[5,5,8,0]).
- Non-régression : `corpus_phase2` 4/4 MAE=0 sans trace edge ;
  corpus phase1 0 décodé / 47 refusés (réels 0/27), aucun faux pixel.
- **Fuzz 500** mutations/troncatures (fichier edge + subset) sans
  crash ; assemblage NASM win64 de l'ensemble
  avif+avif2+tables+avif3 OK.

## 5. Intégration dans le principal (à faire par le parent)

1. Copier `avif3.inc` de cette copie (seul diff produit).
2. **Scinder la porte dans `avif2.inc`** — sinon le wrapper
   `DecodeAvifNative` de `main.asm` refuse avant d'arriver à
   `avif3.inc` (il appelle `Avif2Coverage` et refuse sur masque ≠ 0).
   Changement exact, dans `Avif2Coverage` étiquette `.c15` :
   ne tester que le bit 0 (`enable_filter_intra`) au lieu de
   `AV_FILTER_INTRA_BITS != 0`, et mettre à jour le commentaire de
   `AV2_BLK_FILTERINTRA` (« filter intra actif ; edge supporté »).
   Le masque diag1 des fichiers edge-seul passe alors à 0 ;
   filter-intra reste 32768. Aucun changement de code nécessaire
   dans le wrapper lui-même (sa porte renforcée ne teste pas les
   bits filter/edge), seulement ses commentaires de sous-ensemble.
3. **Bump `RENDER_VERSION`** : des fichiers edge-seul précédemment en
   placeholder produisent maintenant des pixels.
4. Workspace : +8 o (buffers de bord) — couverts par la marge
   65 536 du calcul `workneed` du wrapper ; mettre à jour le terme
   `512+512` en `520+520` par exactitude.
5. Tests : ajouter `test_avif_edge.py`, `harness_edge_helpers.asm`,
   `corpus_edge/`, et le patch `ref_avif.py` (exposition des bits).
   `test_avif3.py` doit rester vert tel quel (corpus réel toujours
   0/27, wrapper inchangé) — à relancer après intégration, avec le
   bump de cache pris en compte dans ses attentes éventuelles.

## 6. Limites restantes

- filter-intra, CDEF, deblocking, restoration : toujours refusés
  (chantiers séparés ; briques C en réserve pour CDEF/deblock).
- Corpus réel toujours 0/27 tant que ces trois portes restent.
- `filterType` chroma suppose 4:2:0 (subsampling 1,1), vrai dans
  tout le sous-ensemble accepté ; à revisiter si 4:4:4/4:2:2 ouvre.
- Décodage scalaire inchangé ; coût edge négligeable (bord ≤ 129
  échantillons par tx).
