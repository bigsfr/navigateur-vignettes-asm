# Rapport AVIF v51 — loop restoration + delta_q/delta_lf (chantier B, copie isolée)

Date : 2026-12-25. Base : v50 (deblock 7.14 + CDEF 7.15, réel 7/27).
Copie isolée : `~/workspace/your_files/avif-v51-restoration/`.
**Le projet principal `navigateur-vignettes-asm/` n'a pas été touché**
(hashes SHA-256 revérifiés en fin de chantier, voir §8). Aucun push.

## 1. Résultat mesuré

- **Loop restoration AV1 complète dans le sous-ensemble** (profil 0,
  8 bits, mono/4:2:0, keyframe intra, superbloc 64, 1 tuile,
  ≤4096×4096) : types frame NONE/WIENER/SGRPROJ/SWITCHABLE par plan,
  unités 64/128/256, `lr_uv_shift` 0/1, Wiener + SGRPROJ, syntaxe
  `read_lr` complète. **MAE = 0 contre ffmpeg/libdav1d** sur tout le
  corpus généré du test v51.
- **`delta_q_present` + `delta_lf_present` acceptés** (multi ou non).
  `delta_lf` exige `delta_q` dans la syntaxe (`delta_lf_params`
  n'existe que si `delta_q_present=1`, spec 5.9.19) : les deux sont
  implémentés, pas delta_lf seul.
- **Corpus réel : 11/27 décodés exacts MAE=0, 16/27 refusés
  proprement** (v50 : 7/27). Les 4 gagnés sont les fichiers
  `enable_restoration=1` en séquence (`real_1x1_420`, `real_2x2_420`,
  `real_3x5_420`, `real_800x8_420`), tous `uses_lr=0` : ils étaient
  refusés par la porte séquence, ils décodent maintenant. Aucun
  fichier réel du corpus n'exerce un filtre LR actif.
- Exe candidat `navigateur-vignettes-v51.exe` construit dans la copie
  (819 756 octets, NASM win64 + `x86_64-w64-mingw32-ld -e WinMain
  --subsystem windows`), imports DLL système uniquement (KERNEL32,
  USER32, GDI32, SHELL32, COMCTL32, ole32). **Non testé sur le PC de
  Jerome** (build.bat GoLink à rejouer là-bas).

## 2. Implémentation (100 % assembleur scalaire, aucune librairie)

### Syntaxe loop restoration (spec 5.11.57/58)

- `lr_params` était déjà parsé par `avif.inc` (types remappés
  {0:NONE, 1:SWITCHABLE→3, 2:WIENER→1, 3:SGRPROJ→2}, unit shift,
  uv shift, uses_lr) : aucun changement nécessaire là.
- `A3ReadLr` appelé par la boucle superblocs **avant**
  `decode_partition` (ordre `decode_tile` 5.11.4), avec
  `ReadDeltas = delta_q_present` posé au même endroit.
- Unités couvertes par le superbloc via bornes `ceil` spec,
  `count_units_in_frame(unit, size) = Max((size + unit/2)/unit, 1)`
  (la dernière unité partielle peut fusionner : ne pas supposer
  `ceil(w/unit)`).
- `read_lr_unit` : CDF `use_wiener` / `use_sgrproj` /
  `restoration_type` (défauts spec ajoutés dans `av1_tables.inc`,
  CDF totale 11 242 → 11 322 octets), coefficients Wiener et xqd
  SGRPROJ en **subexp booléen signé avec référence**
  (`A3SubexpBool`/`A3Ns`/`A3InvRecenter`/`A3SignedSubexpRef`),
  références par plan/pass initialisées par tuile
  (`Wiener_Taps_Mid {3,-7,15}`, `Sgrproj_Xqd_Mid {-32,31}`),
  premier coefficient Wiener chroma forcé à 0 et non lu, règle
  SGR radius=0 (xqd[1] = Clip3(-32,95,128-RefSgrXqd[plane][0])).
- Unité stockée 32 octets (type, sgr_set, xqd[2], wiener[2][3]
  octets signés ; pass 0 = vertical, pass 1 = horizontal).

### Filtre 7.17

- Ordre spec : deblocking 7.14 → CDEF 7.15 → **restoration 7.17**
  → crop. Sources : copie CdefFrame post-CDEF (`ST_LR_CDEF*`,
  nouvelles copies paddées) dans la stripe, copie CurrFrame
  pré-CDEF existante (`ST_CDEF_SRC*`) hors stripe ; si CDEF
  désactivé, CurrFrame = CdefFrame = plans post-deblock copiés
  dans les deux. Écriture en place dans les plans.
- Traitement par **rectangle** (segment stripe × unité, découpé en
  chunks ≤64 de large) plutôt que bloc 4×4 : équivalence exacte
  car tous les échantillons du rectangle partagent unité et
  stripe (les frontières d'unité sont incluses dans les frontières
  stripe : segments luma [0,56), [56,120), …), le début de segment
  est pair (parité des lignes A/B SGR pass 0 préservée) et
  `get_source_sample` borne au plan, pas au rectangle.
- Fenêtre source (w+6)×(h+6) construite une fois par rectangle via
  `get_source_sample` (clamp PlaneEnd d'abord, puis
  StripeStart-2/StripeEnd+2). Scratch fixe 128 Kio dans le
  workspace (fenêtre + intermédiaire Wiener + A/B/F SGR).
- Wiener 7.17.4 : horizontal d'abord (coefficients pass 1),
  Round2(·,3) clip [-2048,6143], vertical Round2(·,11) clip 8 bits.
- SGRPROJ 7.17.2/3 : box filter A/B (r/eps `Sgr_Params[16]`,
  calculs 64 bits pour `p*s`), poids pass 0 lignes impaires
  seulement, projection w0/w1/w2=128-w0-w1 sur CdefFrame direct,
  Round2(·,11). Sets à r0=0 et r1=0 exercés (voir couverture).

### delta_q / delta_lf (spec 5.11.13/14)

- `A3ReadDeltas` appelé dans `A3ModeInfo` après `read_cdef`
  (ordre spec : skip, cdef, delta_q, delta_lf, ReadDeltas=0),
  retour sans lecture si bloc superbloc entier skip.
- `CurrentQIndex` (init `base_q_idx`, Clip3(1,255)) appliqué dans
  `A3Reconstruct` à la place de `ST_BASEQ` (le q_idx des contextes
  coefficients reste dérivé de base_q, inchangé).
- `DeltaLF[4]` cumulé entre superblocs, Clip3(-63,63), stocké par
  MI (`DeltaLFs`, 4 octets signés/MI) dans `A3DecodeBlock`, lu par
  le deblocking 7.14.4 : index 0 si non-multi, sinon pass (luma)
  ou plane+1 (chroma) ; **repli bloc précédent si lvl==0 relit le
  DeltaLF du MI précédent** (en v50 le second calcul était
  identique, ce n'est plus vrai avec delta_lf).
- CDF `DeltaQ`/`DeltaLF`/`DeltaLFMulti[4]` par défaut spec.
- **Piège spec vérifié par la mesure** : le wrapup
  (`decode_frame_wrapup`) n'invoque le loop filter que si
  `level[0]` ou `level[1]` ≠ 0, et 7.14.1 saute les plans chroma
  à niveau 0 — `delta_lf_present` ne ressuscite pas le deblock.
  Première version qui levait ces court-circuits : MAE faible non
  nulle sur les fichiers delta_lf naturels à niveaux [0,0,0,0]
  (DeltaLF=-10, lvl=1 par le ref delta intra) ; court-circuits
  restaurés tels quels, MAE=0. C'est le comportement de dav1d.

### Portes levées / version

- `avif2.inc` : bits couverture 256 (LR) et 131072 (delta_lf)
  jamais posés (alias historiques commentés, comme CDEF/deblock v50).
- `avif3.inc` : refus delta_q/delta_lf/restoration remplacés par
  chargement + bornes défensives (types ≤3, unit shift ≤2,
  uv shift ≤1, res ≤3, multi ≤1 ; types forcés NONE si
  `enable_restoration=0`).
- `main.asm` (copie) : mêmes portes levées dans le wrapper,
  workneed majoré (CDF +80, copies CdefFrame, unités majorées,
  DeltaLFs 4 o/MI, scratch 128 Kio), `APP_VERSION "v51"`,
  `RENDER_VERSION` 46 → **47** (pixels nouveaux).
- Traces nouvelles : type 13 (unité lue), 16 (deltas par
  superbloc), 17 (rectangle filtré).

## 3. Preuves (`tests/avif/test_avif_restoration.py`, complet rejoué)

Corpus libaom contraint (`enable-restoration=1`, sb-size=64,
palette/intrabc off ; ffmpeg/libaom côté test uniquement) :

- **18 fichiers LR naturels MAE=0** : CDEF+deblock+LR, LR sans
  CDEF, LR sans deblock, mono Wiener et mono switchable, impairs
  333×257, petit 64×48, extrêmes 800×8/8×800, 512×384 (stripes et
  unités multiples). Couverture traces type 13 : **103 unités
  lues** (compte exact `count_units_in_frame` vérifié par fichier),
  49 Wiener (toutes à coefficients non triviaux), 30 SGRPROJ
  (sets {0,5,8,9,10,13,14,15}, xqd non nuls), 24 NONE ; unités
  luma 64 (1 fichier), 128 (3), 256 (14) ; types frame NONE /
  WIENER / SGRPROJ / SWITCHABLE tous présents.
- **Différentiel LR on/off** même motif : références dav1d
  différentes, MAE=0 des deux côtés.
- **delta_q seul + delta_lf naturels** (7 fichiers, mono inclus) :
  traces type 16 par superbloc (CurrentQIndex varié, ex. 72→120,
  DeltaLF -12→0), lvl trace 12 recalculés exacts quand le deblock
  est actif (1 264 bords sur `dlf_blobs`).
- **Chirurgie niveaux forcés** (insertion des niveaux chroma
  absents du flux quand les niveaux luma d'origine sont nuls —
  patcher [20,20] sans insertion décale toute la syntaxe aval) :
  delta_lf vs delta_q seul à niveaux [20,18,12,10], références
  différentes, **13 121 bords lvl recalculés exacts des deux
  côtés** ; idem sharpness 2.
- **Chirurgies même longueur** (tuile réinterprétée, référence
  dav1d sur le fichier modifié) : `delta_lf_res` 0 et 3
  (DeltaLF -5 / -40), `delta_q_res` 0 et 3, **`delta_lf_multi=1`**
  sur 3 fichiers à niveaux forcés (DeltaLF[4] variés par
  superbloc, lvl traces vérifiés : 7 793 bords sur walk),
  **`lr_uv_shift=1`** sur 4 fichiers (dont unité chroma 32).
  L'encodeur n'émet ni multi=1 ni uv_shift=1 dans nos essais :
  ces deux points sont prouvés par chirurgie, pas par corpus
  naturel, et c'est dit comme tel.
- **8 fichiers stockés** `tests/avif/corpus_restoration/`
  (régénérables `--write-corpus`), redécodés MAE=0.
- **Wrapper** `DecodeAvifNative` : BGRA exact pleine résolution
  sur fichier LR et fichier delta_lf, diag1 sans bits 256/131072.
- **Réel 27 : 11 exacts / 16 refusés proprement** (asserté).
- **Fuzz 500** mutations/troncatures (seeds LR, delta_lf, multi) :
  aucun crash, codes propres {0:242, 1:2, 102-113:256}.

## 4. Régressions rejouées (copie, tests adaptés au nouveau sous-ensemble)

Anciens négatifs « restoration refusée / delta_lf refusé » devenus
positifs MAE=0 (v50, CDEF, deblock, v49, edge), masques couverture
avif2 recalculés, compteurs réel 7→11 (v50, avif3) — aucun échec
masqué, chaque adaptation vérifie les pixels.

- `test_avif_restoration.py` complet : OK (55 s + fuzz).
- `--quick` : v50, CDEF, deblock, v49, filter-intra, edge, avif3
  (assemblage win64 inclus) : OK.
- `test_avif.py`, `test_avif2.py`, `test_v27.py` : OK.
- Non rejoués en complet : v50/CDEF/deblock/v49/edge/filter-intra/
  avif3 (quick seulement) ; `tests/run_tests.py` absent de la copie
  (seul `tests/avif/` a été copié).

## 5. Limites honnêtes

- `delta_lf_multi=1` et `lr_uv_shift=1` : prouvés par chirurgie
  d'en-tête seulement (libaom ne les émet pas ici). Une chirurgie
  multi sur quad 256 donne un flux réinterprété **invalide**
  (libaom : « corrupt tile data » ; dav1d tolère et produit des
  pixels divergents des nôtres, MAE 0,59 sur le dernier
  superbloc) : ce candidat est écarté et documenté dans le test,
  les 3 candidats retenus sont MAE=0 avec lvl vérifiés. Sur flux
  invalide, notre sortie peut différer de dav1d — jamais de crash
  observé (fuzz), mais pas de garantie pixel hors flux valide.
- Aucun helper synthétique isolé subexp/Wiener/SGR : la preuve est
  le corpus MAE=0 + traces (coefficients/sets/xqd comptabilisés).
  Les extrêmes subexp (coefficients aux bornes min/max) ne sont
  pas forcément atteints par l'encodeur.
- Performance non mesurée (scalaire, rectangles ≤64, fenêtre
  source par rectangle) : à mesurer sur le PC de Jerome si
  intégration. Workspace majoré d'environ 2× les plans paddés +
  128 Kio + DeltaLFs (workneed wrapper mis à jour, grow testé via
  les tests wrapper existants).
- Hors sous-ensemble inchangé : segmentation, qmatrix, SCT,
  intrabc, palette, superres, grain, alpha, lossless, 422/444,
  10/12 bits, multi-tuiles, superbloc 128 — refus propre.

## 6. Fichiers modifiés dans la copie

- `avif3.inc` 8 977 → 10 882 lignes (état LR/delta, syntaxe,
  filtre, traces 13/16/17).
- `av1_tables.inc` 1 687 → 1 712 lignes (6 CDF défaut LR/delta).
- `avif2.inc` 1 296 → 1 294 lignes (portes LR/delta_lf levées).
- `main.asm` 12 408 → 12 437 lignes (portes wrapper, workneed,
  v51/cache 47). `avif.inc` inchangé.
- `build.bat`, `README.md` : v51.
- `tests/avif/test_avif_restoration.py` nouveau,
  `tests/avif/corpus_restoration/` 8 fichiers,
  `tests/avif/ref_avif.py` (champs lr_* + bitpos delta_q/lr),
  tests copiés adaptés (avif2, v50, cdef, deblock, v49, edge,
  avif3).
- `navigateur-vignettes-v51.exe` candidat (819 756 octets).

## 7. Intégration future (hors chantier)

Reprendre `avif3.inc` + `av1_tables.inc` + `avif2.inc` + les
hunks wrapper/version de `main.asm`, le test et son corpus ;
rejouer les régressions complètes dans le principal, construire
via `build.bat` (GoLink) et faire tester l'exe par Jerome sur
son PC (vignettes AVIF réelles, log `navigateur-v51.log`, cache
47). Conflits possibles : tout chantier touchant `avif3.inc`
entre-temps (état r12 offsets 632+, fin de fichier), CDF offsets
11 242+ dans `av1_tables.inc`, workneed wrapper.

## 8. Principal intact

SHA-256 du principal avant/après chantier (identiques) :
`avif.inc` 2b61f221…, `avif2.inc` f48a6ae5…, `avif3.inc`
f39da9fc…, `av1_tables.inc` 31e7d674…, `main.asm` a6e85f8d…
(vérification complète rejouée en fin de chantier).
