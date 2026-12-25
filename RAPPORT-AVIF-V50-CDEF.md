# AVIF v50 — CDEF intégré en copie isolée (2026-12-25)

Copie isolée `~/workspace/your_files/avif-v50-cdef/` (sources v49 +
`tests/avif/`, 4,5 Mio). **Projet principal
`navigateur-vignettes-asm/` non touché** : SHA-256 de
`avif.inc/avif2.inc/avif3.inc/av1_tables.inc/main.asm` vérifiés
identiques avant/après. Aucun push GitHub. Exe candidat
`navigateur-vignettes-v50.exe` construit dans la copie
(798 780 o, v49 : 791 600 o), imports exactement COMCTL32, GDI32,
KERNEL32, ole32, SHELL32, USER32 — aucune librairie de décodage
(ffmpeg/libaom/dav1d côté test uniquement). Validation sur le PC
de Jerome toujours à faire avant intégration.

## Résultat honnête

**CDEF AV1 est décodé jusqu'aux pixels, MAE = 0 contre
ffmpeg/libdav1d, sur corpus contraint CDEF on / deblocking off**,
dans le sous-ensemble v49 par ailleurs : profil 0, 8 bits,
mono/4:2:0, keyframe intra `primary_ref=7`, superbloc 64, 1 tuile,
filter-intra + intra-edge-filter acceptés, **loop filter = 0
(deblocking toujours refusé)**, restoration désactivée, pas
SCT/intrabc/palette/segmentation/delta_q/qmatrix/superres/grain/
alpha/lossless, tx largest/select, ≤ 4096×4096.
Tout le reste : refus propre avant tout pixel (placeholder
raison=7, detail 72), jamais de faux pixel.

**Corpus réel : toujours 0/27 décodé, 27/27 refusés proprement**
(mesuré via wrapper). La porte CDEF est levée (bit 128 jamais
posé), mais le deblocking bloque 21/27, dont **8 fichiers où il
est le seul blocage** (masque diag1 512). Prochain chantier par
impact : deblocking — il débloquerait au moins ces 8 fichiers.

## Syntaxe tuile (point à corriger dans la commande)

La commande parlait de « cdef_idx par superbloc via CDF » :
**il n'existe pas de CDF CDEF dans la spec AV1**. `read_cdef`
(spec 5.11.55) lit `cdef_idx` en **`L(cdef_bits)`**, littéral du
décodeur entropique (`read_literal` 8.2.5 : `read_bool`
équiprobable répété, déjà prouvé en avif2). Implémenté tel quel :

- Appelé dans `A3ModeInfo` juste après `read_skip`, avant
  `y_mode` (ordre `intra_frame_mode_info` 5.11.10 ; delta_q/
  delta_lf absents du sous-ensemble).
- Rien n'est lu si `skip`, `!enable_cdef`, `CodedLossless` ou
  `allow_intrabc` (ces deux derniers déjà refusés par les portes).
- Une seule lecture par cellule 64×64, au premier bloc non-skip
  de la cellule ; `cdef_bits=0` ⇒ `L(0)`, aucun bit, idx=0.
  Cellule dont tous les blocs sont skip ⇒ idx=-1, aucun filtrage.
- Superbloc 64 (128 refusé) ⇒ cellule = superbloc, aucun bloc ne
  traverse de frontière : la propagation spec se réduit à la
  cellule courante (commenté dans le code).
- Grille d'idx (octets signés, initialisée -1 = `clear_cdef`) et
  paramètres (`cdef_bits`, `CdefDamping`, forces relues dans
  l'info phase 1, bornes défensives pri ≤ 15, sec ∈ {0,1,2,4})
  dans l'état `r12`, aucun état global. Trace type 10 par idx lu
  (cellule, idx, bits, damping, forces packées).

## Filtre (spec 7.15, 100 % asm scalaire)

Après décodage complet de la tuile (`exit_symbol` vérifié), avant
crop, dans `A3CdefProcess` (fin de `avif3.inc`, +938 lignes) :

- Copie des plans paddés (`CurrFrame`, padding MI inclus) : le
  filtre lit la copie, écrit les plans, par bloc 8×8 luma /
  4×4 chroma — voisins toujours pré-CDEF, y compris dans le
  padding au-delà de w/h (disponibilité
  `is_inside_filter_region` : candidat MI dans le frame, tuile
  unique).
- Bloc sauté si idx=-1 ou si les 4 MI du 8×8 sont `skip`
  (spec 7.15.1) ; raccourci exact si les 4 forces sont nulles
  (sum=0, `Clip3(min,max,x)=x`, trace direction=-2).
- Direction/variance 7.15.2 (partial/cost en 64 bits, Div_Table),
  ajustement `pri` par `var` (`varStr`, `(pri*(4+varStr)+8)>>4`,
  pri=0 si var=0), `dir = pri_brut==0 ? 0 : yDir`.
- Filtre 7.15.3 : taps pri/sec selon parité du `priStr` transmis
  (pri **ajusté** en luma, pri brut en chroma), voisins dir et
  dir±2, `constrain` (damping luma `CdefDamping`, chroma
  `CdefDamping-1`), clip `[min,max]` des voisins disponibles,
  arrondi `(8+sum-(sum<0))>>4`. Chroma 4:2:0 :
  `Cdef_Uv_Dir[1][1]` = identité ; mono : pas de chroma.
- Trace type 11 par bloc 8×8 à idx ≠ -1 (direction, var, pri
  ajusté/sec y, pri/sec uv) : c'est elle qui prouve la couverture.
- Workspace : copies CurrFrame + grille idx allouées toujours
  (layout simple) ; `workneed` du wrapper majoré d'autant
  (grow vérifié par test_avif3). Décodage 1024×768 CDEF mesuré
  ~0,35 s sur la VM (~0,45 µs/px, budget pré-chargé inchangé).

Portes : `Avif2Coverage` ne pose plus le bit 128 (alias
historique conservé) ; `Av1TileDecode` et le wrapper acceptent
`enable_cdef` et **refusent explicitement tout niveau loop
filter non nul** (défense en plus du masque 512) ; restoration
inchangée refusée. Version candidate : `APP_VERSION "v50"`,
`RENDER_VERSION` 45 → 46 (fenêtre cache 46 seule), `build.bat`
cible v50, README section v50.

## Preuves (`tests/avif/test_avif_cdef.py`, ~85 s)

Corpus contraint libaom `enable-cdef=1:enable-restoration=0:
enable-filter-intra=1:enable-intra-edge-filter=1:
loopfilter-control=0:sb-size=64`, palette/intrabc off ; flags,
`cdef_bits`/`cdef_damping`/forces vérifiés par le parseur Python
indépendant `ref_avif.py` (patché : damping/bits exposés, sec
brut 3 remappé 4), LF vérifiés `[0,0,0,0]` partout :

- **21 fichiers générés MAE = 0** (16×16 → 1024×768, impairs
  63×65/37×29, mono dont quad 256×256, crf 5..63) + **corpus
  stocké `corpus_cdef/` 8/8 MAE = 0** (régénérable
  `--write-corpus`). Couverture traces : `cdef_bits`
  {0:11, 1:3, 2:6, 3:1}, damping {3:6, 4:11, 5:2, 6:2},
  **570 idx lus** valeurs {0:206, 1:137, 2:76, 3:54, 4:31,
  5:48, 6:6, 7:12} (toutes les cellules, chaque idx < 2^bits,
  forces packées = référence), **35 728 blocs 8×8**,
  directions 0..7 toutes présentes (+ 8 240 blocs à forces
  nulles), var > 0, pri ajusté pair et impair, sec=4 exercé.
- **Différentiel CDEF on/off** (même motif) : références dav1d
  différentes sur 17 077 octets (quad 256×256) et 4 octets
  (sinus 128×96, forces quasi nulles), MAE = 0 des deux côtés —
  le corpus dépend réellement du filtre.
- Combinaisons CDEF seul / +FI / +edge : MAE = 0 chacune.
- **Négatifs refus code 1** : deblock actif avec CDEF
  (LF=[2,1,30,30]), deblock sans CDEF, restoration avec CDEF.
- **Helpers vs référence Python spec 7.15**
  (`harness_cdef_helpers.asm`) : `constrain` 13 797 cas
  (thr 0..20, damping 0..8), direction 300 blocs, processus
  complet 60 plans synthétiques (idx=-1, 4 MI skip, forces
  nulles, bords, mono/420, tailles MI variées) — exacts. C'est
  là que les chemins skip/idx=-1 sont prouvés : libaom en
  still-picture intra n'émet pas de `skip=1` dans ce corpus
  (0/7 814 blocs vérifiés), donc aucun fichier généré ne les
  exerce.
- Wrapper `DecodeAvifNative` sur fichier CDEF stocké : code 1,
  BGRA exact. **Corpus réel wrapper : 0/27 décodé, 27 refusés**,
  masques diag1 {0:4, 2:2, 512:8, 513:2, 514:3, 515:3, 520:2,
  544:1, 1536:1, 2560:1} (512 = deblock seul ; 0 = 3 petits
  fichiers à restoration séquence + crf0 lossless, portes
  renforcées ; aucun masque avec bit 128).
- **Fuzz 500** mutations/troncatures sur fichiers CDEF sans
  crash (tuile + wrapper).
- **Régressions rejouées vertes** : `test_avif3.py` (phase2,
  variantes 1024×768, wrapper/grow/budget, réel 0/27, fuzz 300,
  win64), `test_filter_intra.py` (CDEF actif désormais exact,
  deblock refusé), `test_avif_v49.py` (combiné + CDEF exact,
  réel 0/27 masques à jour, fuzz 500), `test_avif_edge.py`
  (CDEF séquence exact, restoration/SCT/deblock refusés),
  `test_avif2.py` (masque sans bit 128 : deblock 21, chroma 8,
  depth 5, tuiles 2, SCT/grain/alpha 1), `test_avif.py` 47/47,
  `test_v27.py` 30/30.
- Assemblage `nasm -f win64 main.asm` OK (warnings
  préexistants hors CDEF), lien mingw OK, imports vérifiés
  (6 DLL système, aucune librairie de décodage).

## Limites restantes

- Corpus réel 0/27 : deblocking (21/27, seul blocage de 8
  fichiers) est la porte suivante ; chroma 8/27, profondeur
  5/27, multi-tuiles 2/27, SCT/grain/alpha 1/27 ensuite.
- Chemins `skip=1` / cellule idx=-1 prouvés en synthétique
  seulement (encodeur de test sans skip intra) ; à revalider
  sur un fichier réel dès que le deblocking ouvrira le corpus.
- `reduced_tx_set`/`disable_cdf_update` non exercés (inchangé
  v48/v49). Décodage scalaire, budget pré-chargé inchangé.
- Intégration au projet principal, push GitHub et test PC de
  Jerome (log `navigateur-v50.log`, un AVIF `corpus_cdef/`
  affiché, AVIF réels en placeholder raison=7 detail 72, cache
  46 redécodé une fois) : à décider par lui. À l'intégration :
  reprendre les fichiers modifiés ci-dessous, bumper
  version/cache comme fait ici.

## Fichiers modifiés / ajoutés (dans la copie uniquement)

Modifiés : `avif3.inc` (6 807 → 7 745 lignes : porte, syntaxe,
filtre, traces 10/11), `avif2.inc` (porte CDEF levée, deblock
inchangé), `main.asm` (v50, cache 46, wrapper CDEF + défense LF,
workneed, szVersion), `build.bat`, `README.md`,
`tests/avif/ref_avif.py` (cdef_bits/damping, sec 3→4),
`tests/avif/harness_avif3.asm` (cap trace 262 144 → 1 048 576),
`tests/avif/test_avif2.py`, `test_filter_intra.py`,
`test_avif_v49.py`, `test_avif_edge.py` (CDEF exact au lieu de
refus), `tests/avif/README-tests.md`.
Ajoutés : `RAPPORT-AVIF-V50-CDEF.md`,
`tests/avif/test_avif_cdef.py`,
`tests/avif/harness_cdef_helpers.asm`,
`tests/avif/corpus_cdef/*.avif` (8),
`navigateur-vignettes-v50.exe`.
Inchangés notamment : `avif.inc` (parseur, `cdef_params` déjà
lu), `av1_tables.inc` (aucune CDF CDEF n'existe), tous les
autres décodeurs, formats (342 formats, 430 extensions).
