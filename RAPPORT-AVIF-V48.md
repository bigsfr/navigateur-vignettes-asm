# AVIF v48 — intégration pixels (2026-12-25)

Intégration des trois chantiers isolés A/B/C dans le projet
principal. **Aucun push GitHub** (à faire après vérification).
Exe et zip produits comme les versions précédentes (voir §6).

## 1. Résultat honnête

**Les AVIF du sous-ensemble prouvé sont décodés jusqu'aux pixels,
MAE = 0 contre ffmpeg/libdav1d.** Le corpus réel reste
**0/27 décodé, 27/27 refusés proprement** (placeholder raison=7,
detail 72, masque de blocage en diag1) : la v48 ne décode pas
encore les AVIF « réels » courants. Aucun faux pixel, jamais.

Sous-ensemble accepté (tout le reste refusé avant tout pixel) :
profil 0, 8 bits, monochrome ou 4:2:0, keyframe intra
`primary_ref=7`, superbloc 64, **1 seule tuile**, CDEF /
loop restoration / filter-intra / intra-edge-filter désactivés
en séquence, loop filter = 0, pas de screen-content-tools,
intrabc, palette, segmentation, delta_q, delta_lf, qmatrix,
superres, film grain, **alpha** (non composé = refus), pas
lossless (`base_q > 0`), tx_mode largest/select, dimensions
≤ 4096×4096, ispe/render = frame, matrice BT.601/BT.709
(non spécifiée → BT.601, choix documenté), range limite/plein.
Implémenté dans ce périmètre : partition complète, skip, modes
Y/UV directionnels + angle delta, smooth/smooth-V/smooth-H,
PAETH spec, CfL, tx size/type, coefficients complets,
déquantisation, DCT (4→64) / ADST (4/8/16) / identité / flips,
reconstruction, contrôle `exit_symbol`.

Pourquoi le corpus réel est refusé (27 fichiers, masques
recalculés et journalisés en diag1) : filter-intra/edge activés
en séquence **27/27**, CDEF actif 23/27, deblocking actif
21/27, chroma hors mono/420 8/27, profondeur ≠ 8 5/27,
multi-tuiles 2/27, screen-content-tools 1/27, film grain 1/27,
alpha 1/27. Exemple : `real_64x48_420.avif` masque 33408
(filter-intra + CDEF + deblock), alpha 35456 (+ alpha).

## 2. Chantier A intégré

- `avif3.inc` (5 973 lignes, décodeur de tuile AV1 intra asm) et
  `av1_tables.inc` (1 674 lignes, tables normatives AV1
  générées : CDF par défaut, scans, quantificateurs ;
  provenance/licence AOM dans les en-têtes) copiés **verbatim**
  depuis `avif-v48-a/asm/` (SHA-256 identiques), inclus dans
  `main.asm` après `avif2.inc` :
  `avif.inc`, `avif2.inc`, `av1_tables.inc`, `avif3.inc`.
  Aucune collision de label/`%define` avec le projet (vérifié).
- Wrapper `DecodeAvifNative` dans `main.asm` (remplace
  `AvifLogPlaceholder`), même contrat que les autres décodeurs
  (`rcx=buf, rdx=len, r8d=thumb, r9=info128` → 1 ok / 2 grow
  pix / 3 grow work / 4 hors sous-ensemble raison=7 / 0 échec
  raison=3), **voie `A`, detail 72 | étape<<8** (1 parse,
  diag0=code ; 2 hors sous-ensemble, diag1=masque ; 3 tuile
  corrompue ; 4 matrice couleur ; budget = octet bas 33).
  Les deux dispatchs (extension/signature et `.jpg` déguisé)
  routent vers `DecodeViaDecoder` comme les autres formats :
  échelle vignette par `MakeThumb` (BGRA pleine résolution,
  ratio strict), cache, bilan, watchdog inchangés.
- Chaîne : `AvifParse` → porte `Avif2Coverage` → porte renforcée
  (profil, primary_ref, CDEF/restoration séquence, delta_q,
  lossless, use128, alpha, tx_mode, base_q, bornes 4096,
  ispe/render=frame, matrice) → `Av1TileDecode` (YUV crops dans
  le work du worker, après le workspace tuile) →
  `Av1Yuv420ToBgra` (avif2) → pipeline vignette existant.
  Workspace calculé depuis le layout avif3 (état + CDF + plans
  paddés + tableaux MI + contextes) + plans YUV + marge, avec
  minimum 81 920 o imposé par avif3 (bug trouvé par le test
  intégré sur 16×16/1×1, corrigé) ; grow work/pix via les
  retours 3/2 standards, décodage une seule fois après les
  grows. Aucun état global (thread-safe entre workers).
- Budget par fichier : parse chargé `len/16`, décodage
  pré-chargé 40 unités/pixel + 4/octet de fichier (avif3 n'a
  pas de crochet budget ; l'estimation borne le temps,
  ~0,4 µs/px mesuré en VM par le chantier A, donc ~7,5 Mpx max
  par fichier dans le budget de 300 M unités ; au-delà :
  placeholder raison=3 detail 33, jamais un worker coincé).

## 3. Défauts avif2 corrigés

Le chemin v48 n'utilise d'avif2 que l'entropie, la couverture
et YUV→BGRA ; les deux défauts signalés par A sont néanmoins
corrigés dans `Av1IntraPred` (primitives désormais spec) :

1. **PAETH** : à égalité `pLeft == pTop`, la spec choisit Left ;
   avif2 choisissait Above. Ordre spec appliqué
   (left si `pLeft≤pTop` et `pLeft≤pCorner`, sinon top si
   `pTop≤pCorner`, sinon corner).
2. **Bords V/H indisponibles** : avif2 remplissait above=127 /
   left=129 indépendamment de l'autre bord. Construction spec
   7.11.2.1 appliquée : sans above mais avec left, AboveRow est
   constant égal à `left[0]` (symétriquement LeftCol =
   `above[0]`), corner = `above[0]`/`left[0]` si un seul bord,
   128 si aucun, 127/129 seulement sans aucun bord.

Référence de `tests/avif/test_avif2.py` mise à jour en
conséquence : 96 blocs DC/V/H/PAETH toujours exacts.

## 4. Chantiers B et C : réserve prouvée, non intégrés (décision)

**B** (`avif-v48-b/avif_tx.inc`, DCT/ADST/déquantisation,
3 581 cas MAE=0) et **C** (`avif-v48-c/avif_pred.inc` +
`avif_loop.inc`, directionnels/smooth/CfL/palette/filter-intra/
deblock/CDEF, 22 051 + 23 658 cas MAE=0) **ne sont pas inclus
dans l'exe v48**. Arguments :

- Le décodeur de tuile A implémente déjà, prouvées MAE=0 contre
  dav1d de bout en bout, ses propres transformées, déquantisation
  et prédictions dans le sous-ensemble ouvert. Inclure B/C
  ajouterait ~5 600 lignes de code mort dupliqué (plusieurs
  dizaines de Kio d'exe) sans décoder un pixel de plus.
- Les portes correspondantes (filter-intra, CDEF, deblocking)
  ne peuvent pas être levées par les seules primitives : il
  manque la syntaxe de tuile associée (syntaxe filter-intra par
  bloc, `cdef_idx`/forces par unité, niveaux/deltas loop filter
  par bord, dérivation `filterType`/`aboveClamp` côté tuile) et
  la preuve pixel-exacte par classe contre dav1d. Brancher B/C
  sans cette syntaxe produirait des pixels faux ou rien.
- Collision vérifiée au passage : aucun label B/C ne collisionne
  avec le projet ; un `%define L_TMP2` de C collisionne avec un
  define existant (à renommer lors de l'intégration future).
  Ce n'est pas la raison du non-branchement, juste un point à
  traiter le jour venu.

B/C restent donc en **réserve prouvée** dans leurs dossiers
isolés, prêts pour les chantiers filter-intra/CDEF/deblock
(ordre d'impact sur le corpus réel : filter-intra+edge 27/27,
CDEF 23/27, deblock 21/27), chacun devant être prouvé MAE=0 de
bout en bout avant d'ouvrir sa porte. Leurs suites ont été
relancées telles quelles (§5).

## 5. Preuves rejouées sur la copie intégrée

- `tests/avif/test_avif3.py` (nouveau, harnais
  `tests/avif/harness_avif3.asm` sur les sources intégrées +
  wrapper extrait de `main.asm`) : corpus contraint 4/4
  **MAE=0** ; 15 variantes générées **MAE=0** (8×8, 63×65,
  32×32 crf10, 120×120, 124×100, smooth/CfL/angle-delta
  64×64/96×80/37×29/200×150/512×384, monochrome 64×48,
  q extrêmes crf5/crf63, 256×192, **1024×768**) ; corpus phase1
  **0/47 décodé, 47 refus propres (réels 0/27)** ; wrapper
  BGRA exact sur les 4 contraints + mono (plein range), refus
  code 4 detail 584 (=72|2<<8) avec masques diag pour
  420/alpha/444/multi-tuiles, corpus réel wrapper 0/27,
  grow work (code 3, workneed 144 158 pour 64×48), grow pix
  (code 2), budget (code 0, detail 289=33|1<<8) ; **fuzz 300**
  mutations/troncatures sans crash (tuile + wrapper) ;
  assemblage win64 de l'ensemble intégré OK.
- Chantier A d'origine relancé : trace syntaxique identique
  (7/41/842/2 265 événements), MAE=0, 47 refus, fuzz 300, OK.
- Chantier B relancé : 3 581 cas, 928 597 valeurs, écart max 0,
  fuzz 3 000×3 sans crash, elf64+win64 OK.
- Chantier C relancé : prédictions 22 051 cas / 9 333 168
  pixels MAE=0 ; loop 23 658 cas / 609 967 unités MAE=0.
- Non-régression : `tests/avif/test_avif.py` 47/47 +
  corruptions 36/36 + fuzz 300 ; `test_avif2.py` OK (entropie
  10 655 symboles, intra 96 blocs, couverture 0/27) ;
  `test_v27.py` 30/30 ; **`tests/run_tests.py` : 6/6 OK +
  assemblage NASM win64** (780 937 o, 9 warnings préexistants).
  Un échec transitoire de `test_pixel_v40.py` (pattern de
  fenêtre cache littérale) a été corrigé en gardant le littéral
  `44` dans `CacheLoad`, comme les versions précédentes.

## 6. Version, build, livrables

- `APP_VERSION "v48"` (titre/log `navigateur-v48.log`/exe),
  `build.bat` cible `navigateur-vignettes-v48.exe`,
  **`RENDER_VERSION` 43 → 44** (pixels AVIF nouveaux ; fenêtre
  de lecture cache 44 seule), README section v48 honnête
  (sous-ensemble prouvé, corpus réel 0/27 et pourquoi).
- Build comme les versions précédentes sous Linux :
  `nasm -f win64 main.asm` (NASM `~/workspace/tools/nasm/nasm`)
  + `x86_64-w64-mingw32-ld -e WinMain --subsystem windows`
  (GoLink reste le chemin `build.bat` sous Windows).
  Exe 783 935 o (v47 : 688 821 o ; +95 Kio, dont .rdata tables
  47 Kio), PE32+ GUI x86-64, **imports vérifiés : exactement
  COMCTL32, GDI32, KERNEL32, ole32, SHELL32, USER32** — aucune
  librairie de décodage, pas de gdiplus.
- Livrables dans `~/workspace/your_files/` :
  `navigateur-vignettes-v48.exe` et
  `navigateur-vignettes-v48-sources.zip` (liste de fichiers de
  la v47 mise à jour + `avif3.inc`, `av1_tables.inc`,
  `RAPPORT-AVIF-V48.md`, `tests/avif/harness_avif3.asm`,
  `tests/avif/test_avif3.py` ; ni exe/obj/.bak/__pycache__).
  Copies aussi dans le dossier projet.
- **Non poussé sur GitHub**, comme demandé. Reste la validation
  sur le PC de Jerome : log `navigateur-v48.log`, un AVIF du
  sous-ensemble (corpus contraint) affiché, AVIF réels en
  placeholder raison=7 detail 72, cache 44 redécodé une fois,
  vignettes/s sur ses dossiers.

## 7. Fichiers modifiés / ajoutés

Modifiés : `main.asm` (version, cache 44, dispatch AVIF voie A
×2, includes, wrapper `DecodeAvifNative`, bilan detail 72,
`szVersion`), `avif2.inc` (PAETH + bords spec), `build.bat`,
`README.md`, `tests/avif/test_avif2.py` (référence spec),
`tests/avif/README-tests.md`. Sauvegardes `*-v47.*.bak` locales.
Ajoutés : `avif3.inc`, `av1_tables.inc`, `RAPPORT-AVIF-V48.md`,
`tests/avif/harness_avif3.asm`, `tests/avif/test_avif3.py`.
Inchangés notamment : `avif.inc`, `decoders.inc`, `jp2.inc`,
`securite.inc`, `formats.inc` (342 formats, 430 extensions).

## 8. Limites restantes

- Corpus réel 0/27 (voir §1) ; prochains chantiers par impact :
  filter-intra + intra-edge-filter, CDEF, deblocking
  (briques C en réserve), multi-tuiles, superbloc 128,
  profils 1/2 (444/422, 10/12 bits), séquence depuis av1C,
  film grain, alpha, lossless, loop restoration. Chacun prouvé
  MAE=0 avant ouverture de porte.
- `reduced_tx_set=1` et `disable_cdf_update=1` implémentés par
  A mais non exercés par un encodeur de test : non revendiqués.
- Décodage scalaire sans AVX2 (~317 ms pour 1024×768 contraint
  en VM, trace activée, mesure A) ; budget pré-chargé borne les
  très grandes images (~7,5 Mpx/fichier). Vectorisation
  possible plus tard sans changer la sémantique prouvée.
- Matrice non spécifiée → BT.601 et chroma nearest (avif2) :
  choix produit documentés, à revisiter si Jerome préfère
  autre chose pour les AVIF sans `colr` explicite.
