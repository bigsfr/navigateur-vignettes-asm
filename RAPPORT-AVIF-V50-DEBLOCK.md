# AVIF v50 — deblocking AV1 (copie isolée, 2026-12-25)

Copie isolée `~/workspace/your_files/avif-v50-deblock/` depuis le projet
v49 (`avif.inc`, `avif2.inc`, `avif3.inc`, `av1_tables.inc` verbatim au
départ, SHA-256 vérifiés ; **projet principal non modifié**, hashes
inchangés en fin de chantier). 100 % assembleur NASM x64, aucune
librairie de décodage. Référence : spécification AV1 (sections citées
dans le code), preuve pixel contre ffmpeg/libdav1d.

## 1. Résultat honnête

**Le deblocking (loop filter 7.14) est décodé jusqu'aux pixels,
MAE = 0 contre dav1d**, dans le sous-ensemble v49 par ailleurs :
profil 0, 8 bits, mono/4:2:0, keyframe intra `primary_ref=7`,
superbloc 64, 1 tuile, filter-intra + intra-edge-filter acceptés,
**CDEF / loop restoration désactivés en séquence (CDEF toujours
refusé, même deblock actif)**, pas de segmentation, delta_q,
**delta_lf (refusé explicitement)**, qmatrix, SCT/intrabc, palette,
superres, grain, alpha, lossless ; tx largest/select ; ≤ 4096×4096.
Tout le reste : refus propre code 1 avant tout pixel.

**Corpus réel : 0/27 débloqué par le deblock seul, 27/27 refusés
proprement** (mesuré, §4). Ce n'est pas un échec du filtre : aucun
fichier réel n'était bloqué par le seul deblock. Bloqueurs restants
(recalculés par `ref_avif.py`) : forces CDEF non nulles 23/27,
chroma hors mono/420 8/27, profondeur ≠ 8 5/27, CDEF séquence à
forces nulles 4/27 (porte renforcée avif3), restoration séquence
4/27, multi-tuiles 2/27, lossless 2/27, SCT/delta_q/grain/alpha
1/27 chacun. Huit fichiers ne sont bloqués que par les forces CDEF :
le chantier CDEF, combiné à celui-ci, est celui qui les débloquera.

## 2. Syntaxe frame header (`avif.inc`, +48 lignes)

Déjà parsés en v49 mais deltas jetés ; désormais stockés dans la zone
libre de la structure info 4096 o (offsets 3912+) :

- `loop_filter_level[4]` (548, inchangé ; niveaux chroma remis à 0
  explicitement quand absents de la syntaxe), `loop_filter_sharpness`
  (564), `loop_filter_delta_enabled` (568) ;
- `lf_ref_deltas[8]` (3912) et `lf_mode_deltas[2]` (3944), signes
  `su(1+6)` : défauts spec `[1,0,0,0,-1,0,-1,-1]` / `[0,0]` posés
  avant l'update (setup_past_independence ; exacts pour
  `primary_ref=7` et coded-lossless/intrabc, seuls cas acceptés en
  aval — un frame à `primary_ref != 7` hériterait des deltas du frame
  précédent, hors sous-ensemble et refusé par avif3) ;
  `lf_delta_update` (3964) stocké ;
- `delta_lf_present/res/multi` (3952/3956/3960) et `delta_q_res`
  (3968) stockés au lieu d'être jetés : **delta_lf présent ⇒ refus**
  (porte avif3 + bit couverture dédié, §3), pas de syntaxe par bloc
  implémentée ;
- coded-lossless/intrabc : niveaux/sharpness/delta_enabled forcés à 0
  et défauts posés, comme la spec.

Vérification directe asm vs référence Python : harnais
`tests/avif/harness_info.asm` (dump info 4096 o), 36 fichiers
(corpus stocké + réel 27) exacts champ par champ.

## 3. Portes (`avif2.inc`, `avif3.inc`)

- `Avif2Coverage` : le bit deblock 512 n'est plus jamais posé
  (alias historique conservé) ; nouveau bit `AV2_BLK_DELTA_LF`
  131072 si `delta_lf_present`. CDEF (bit 128, forces non nulles)
  inchangé refusé.
- `Av1TileDecode` : défense en profondeur — `enable_cdef` séquence,
  `enable_restoration` séquence et `delta_lf_present` refusés
  explicitement ; état loop filter chargé depuis l'info
  (`ST_LF_*` offsets d'état 452–532, libres en v49).
- Workspace : +192 o (structure paramètres deblock), alloués dans le
  layout existant ; à l'intégration, la marge wrapper de 65 536 o
  couvre, mais la formule `workneed` de `main.asm` doit être mise à
  jour et `RENDER_VERSION` incrémentée (pixels nouveaux).

## 4. Filtre (`avif3.inc` 6 807 → 8 040 lignes)

- Itération spec 7.14.1 : plan par plan (chroma sauté si
  `level[1+plane]==0`), **passe verticale puis horizontale**,
  row/col par pas 1 (luma) ou 2 (chroma 420), segment de bord =
  4 échantillons du plan. Appelé après décodage de la tuile et
  contrôle `exit_symbol`, avant le crop de sortie. À l'intégration
  CDEF : ordre spec deblock → CDEF → restoration.
- Décision 7.14.2 complète : `onScreen`, row/col ajustés
  (`row|subY`, `col|subX`), `prevRow/prevCol`, `MiSize`/`txSz`/
  `prevTxSz` du plan (luma : tableau MI tx ; chroma : `get_tx_size`
  dérivé de la taille résiduelle du plan, comme `A3GetTxSize`),
  `isBlockEdge` (multiple de Block_Width/Height du plan),
  `isTxEdge` (multiple de Tx_Width/Height), `applyFilter =
  isTxEdge && (isBlockEdge || !skip || isIntra)` — `isIntra=1` dans
  tout le sous-ensemble, formule conservée telle quelle.
- Taille 7.14.3 : `filterSize = min(16 luma / 8 chroma, txDim,
  prevTxDim)` ; force adaptive 7.14.4/5 : niveau de base
  `level[pass]` luma / `level[plane+1]` chroma, delta ref intra
  `<< (lvl>>5)` si `delta_enabled`, clip 0..63, repli bloc précédent
  si `lvl==0` (identique ici : ni segmentation ni delta_lf),
  `limit/blimit/thresh` avec sharpness 0..7. **Mode deltas parsés et
  stockés mais sans effet en intra** (spec 7.14.5 : ajoutés seulement
  pour les refs inter) — documenté dans le code, pas un oubli.
- Échantillons 7.14.6 : primitives `A3LfParams`/`A3LfFilterEdge`
  extraites de la réserve prouvée `avif-v48-c/avif_loop.inc`
  (708 lignes, MAE=0 contre transcription spec au chantier C),
  renommées `A3Lf*`, **partie CDEF non incluse**. Seule modification :
  bornes ref/mode deltas élargies à −64 (`su(1+6)` peut valoir −64 ;
  prouvé par chirurgie, §5). Lectures bornées à la portée réelle du
  filtre, plans paddés existants, aucun état global.
- Trace type 10 par bord filtré (plan/passe/filterSize/lvl,
  row/col, xP/yP, txSz/prevTxSz/isBlockEdge/skip,
  limit/blimit/thresh), recalculée et vérifiée en Python.

## 5. Preuves (`tests/avif/test_avif_deblock.py`, OK complet)

Corpus libaom `enable-cdef=0:enable-restoration=0:
loopfilter-control=1`, filter-intra/edge actifs sauf variantes :

- **Naturel : 16 fichiers MAE=0** (128×96 → 512×384, impairs
  63×65/65×63/127×63, mono, crf 15..45, sans edge, sans
  filter-intra), **13 453 bords filtrés**, distribution
  (plan, passe, filterSize) complète : plans 0/1/2, passes 0/1,
  filterSize luma 4/8/16 et chroma 4/8 tous exercés. Régression
  deblock off (niveaux 0) MAE=0, 0 bord.
- L'encodeur n'émet ni sharpness ≠ 0, ni `delta_enabled=0`, ni
  `delta_update=1` : **chirurgie d'en-tête documentée** dans le test
  (remplacement d'un champ de bits du frame header, tuile inchangée,
  tailles OBU/mdat/iloc corrigées, reparse + référence dav1d sur le
  fichier modifié) :
  - niveaux forcés [63,63,63,63], asymétriques, chroma 0, faibles,
    vertical/horizontal seuls × **sharpness 0..7** : 14 fichiers
    MAE=0, trace force exacte ; différentiel tuile identique
    niveaux 1 vs 63 : 2 024 octets de référence différents, MAE=0
    des deux côtés ;
  - `delta_enabled` 1→0 : MAE=0 ; `delta_update=1` ref delta
    +20/−20/−64/+63 et mode deltas non défaut (dont −64) : MAE=0,
    champs relus exacts, différentiel +20 vs −20 : 1 809 octets
    différents ; ref −64 ⇒ lvl 0 partout, 0 bord, MAE=0 ;
  - mono niveaux/sharpness forcés : MAE=0.
- **Corpus stocké `corpus_deblock/` : 9/9 MAE=0** (5 naturels +
  4 chirurgies, provenance dans le test, régénérable
  `--write-corpus`).
- **Négatifs refus code 1** : CDEF actif à forces non nulles
  (deblock actif aussi), restoration active, `delta_lf_present=1`
  (chirurgie sur `deltaq-mode=2`, res/multi relus exacts).
- **Réel 27 : 0 décodé, 27 refusés propres** (bloqueurs §1).
- **Fuzz 500** mutations/troncatures (naturel + chirurgie) sans
  crash ; assemblage NASM elf64 (harnais) et win64 vérifiés.
- Champs info asm vs référence : 36 fichiers exacts (§2).

Relancer : `python3 tests/avif/test_avif_deblock.py [--quick]`
(ffmpeg/libaom/Pillow côté test uniquement).

## 6. Fichiers

Modifiés vs v49 : `avif.inc` (4 189 → 4 237 lignes), `avif2.inc`
(1 307 → 1 304), `avif3.inc` (6 807 → 8 040). Inchangé :
`av1_tables.inc` (verbatim). Ajoutés : ce rapport,
`tests/avif/test_avif_deblock.py`, `tests/avif/harness_info.asm`,
`tests/avif/corpus_deblock/` (9), `tests/avif/corpus/` (réel 27,
copie). `tests/avif/ref_avif.py` étendu (champs loop filter/delta_lf
+ positions de bits pour la chirurgie), `test_filter_intra.py` et
`harness_avif3.asm` copiés tels quels (motifs/encode/harnais).

## 7. Intégration / limites

- Fusion avec le chantier CDEF parallèle : conflits probables sur
  `Avif2Coverage` (c7/c9), porte/en-tête avif3, offsets d'état
  libres 452+ et offsets info 3912+, trace type 10 — à arbitrer à
  la fusion, comme FI×edge en v49. Ordre d'appel : deblock puis CDEF.
- Tests du projet principal à mettre à jour à l'intégration :
  négatifs « deblock refusé » (v49/edge/filter-intra), masques
  `test_avif2.py` (bit 512 disparu, bit delta_lf nouveau), README,
  version/cache rendu.
- Non fait, inchangé : CDEF, restoration, delta_lf/delta_q par bloc,
  segmentation ALT_LF, multi-tuiles, superbloc 128, 422/444,
  10/12 bits, alpha, lossless, grain. Décodage scalaire.
