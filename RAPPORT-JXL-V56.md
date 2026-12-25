# Rapport — v56 : intégration JXL Modular (wrapper + conteneur)

Date des mesures : 2026-12-25. Base : v55, commit GitHub
`684bc2f94b745cdd5bc3977bd5ef49a1a90194c1`. 100 % assembleur NASM
x86-64 Haswell, aucune librairie de décodage, aucun autre décodeur
touché. ffmpeg/libjxl uniquement comme encodeur de corpus et oracle
BGRA des chantiers amont.

## Ce qui est intégré (et ce qui ne l'est pas)

Liés dans l'exe, et eux seuls côté JXL :

| Fichier | Rôle |
|---|---|
| `jxl_container.inc` (1 213 lignes) | conteneur ISOBMFF + identification d'en-tête, struct 1152 o (`JxlContainerExtract/Copy/IsJxl`), chantier D prouvé (`RAPPORT-JXL-CONTAINER.md`) |
| `jxl_modular.inc` (6 219 lignes) | décodeur Modular codestream nu → BGRA, chantier B prouvé (`RAPPORT-JXL-MODULAR.md`) |
| `jxl.inc` (381 lignes, nouveau) | wrapper `DecodeJxlNative` ABI projet, voie `L`, detail 71 |

**Non liés** : `jxl_entropy.inc` (headers/entropie, chantier A,
`RAPPORT-JXL-ENTROPY.md`) et `jxl_vardct.inc` (reconstruction
XYB→BGRA depuis coefficients, chantier C, `RAPPORT-JXL-VARDCT.md`)
restent des sources prouvées dans le dépôt ; aucun de leurs
symboles (`JxlE*`/`JxlV*`, vérifié dans l'objet win64 : 0) n'est
dans l'exe. Le VarDCT n'est donc **pas** décodé bout-en-bout :
il manque le parsing du codestream VarDCT (entropie des
coefficients, quantification, CfL, sigma EPF) entre les deux.

## Wrapper `DecodeJxlNative` (`jxl.inc`)

ABI projet `(rcx=buf, rdx=len, r8d=thumb, r9=info128)` → 1 ok
(BGRA pleine résolution dans `INF_OUTPTR`, `srcW/H = outW/H`,
`INF_SCALE=1`, `INF_FMT='L'`, thumb ignoré, `MakeThumb` réduit) /
0 échec raison 3 / 2 outCap / 3 work (`INF_WORKNEED` strictement
croissant) / 4 hors sous-ensemble raison 7 via la voie `L` ajoutée
dans `DecodeViaDecoder`.

Chaîne : `JxlContainerExtract` (struct 1152 o sur pile) →
codestream nu ou `jxlc` contigu zéro copie, ou `jxlp` réassemblé
par `JxlContainerCopy` en tête du work → `JxlModularDecode`
(info Modular 128 o propre sur pile, ABI différente de l'info
projet). Work = `[réassemblage jxlp aligné 16][work Modular]` ;
estimation initiale 1 Mio + 68 o/pixel, relances traduites
(`workNeed = offset + besoin Modular`, forcé > workSize courant).
Budget : `len/16 + 1024` avant l'extract, 8 unités/pixel avant le
décodage Modular (detail 33 contexte 8 si dépassé ; le module
Modular ne vérifie pas la deadline pendant son exécution, bornes
structurelles len ≤ 256 Mio, ≤ 8192/axe, ≤ 16 Mpx).

`detail = 71 | contexte<<8` : contexte 1–7 = code conteneur,
8 = wrapper/budget, 16+detail = detail Modular `JXLM_D_*`
(1 header, 2 dims, 3 meta, 4 frame, 5 TOC, 6 entropie, 7 ANS,
8 prefix, 9 ctxmap, 10 arbre, 11 transform, 12 canal, 13 état
final, 14 palette, 15 squeeze, 16 groupe, 17 work, 18 outCap,
19 LZ77, 20 couleur). `INF_DIAG0` = drapeaux conteneur,
`INF_DIAG1` = code conteneur ou detail Modular. Bilan detail 71
mis à jour dans `szFmtBilanDetail8`. Dimensions Modular ≠
conteneur = échec, jamais de faux pixel.

Pré-refus wrapper (retour 4) : codestream > 256 Mio, dimensions
hors 1..8192 ou > 16 Mpx, animation/preview (jamais la première
frame), orientation ≠ 1.

## Dispatch

- Extension `.jxl` → voie `L` (nu et conteneur).
- Signature conteneur complète (12 o, `JxlContainerIsJxl == 2`)
  hors extension → voie `L`, y compris conteneur déguisé en
  `.jpg` (`DecodeJpegEntry`, après le test JP2).
- Codestream nu `FF 0A` déguisé hors `.jxl` : **non routé**
  (2 octets, faux positifs) — décision documentée, comme prévu
  par la carte d'intégration du chantier D.
- L'ancien placeholder `.jxlnodecoder` est supprimé.

## Version / cache

`APP_VERSION "v56"` (titre, log `navigateur-v56.log`, exe),
`RENDER_VERSION` 51 → **52** + fenêtre `CacheLoad` 52 seule
(pixels JXL nouveaux), `szVersion` segment v56 en tête,
`build.bat` cible `navigateur-vignettes-v56.exe`, README section
v56. Sauvegardes `main-v55.asm.bak`, `README-v55.md.bak`,
`build-v55.bat.bak`.

## Couverture prouvée (mesurée le 2026-12-25)

`python3 tests/jxl/test_v56.py` : **52 PASS, 0 FAIL** (ajouté à la
suite par défaut de `tests/run_tests.py`) :

- **Corpus Modular via le wrapper intégré : 21/21 pixel-exacts
  MAE = 0** contre oracles ffmpeg BGRA (gris, gris+alpha, RGB,
  RGBA 8 bits, 1×1 à 300×200, efforts 1/2 gris/3 gris/4/5/6/7,
  palette explicite, RCT, weighted, groupes 256 2×1 et 1×2),
  detail 71, `src = out`, fmt `L` ; 3 refus connus préservés
  (ci-dessous).
- **Conteneur Modular pixel-exact** : `rgb64_e7` enveloppé en
  `jxlc`, en `jxlp` ×2 avec métadonnée entre pièces, et en
  `jxlp` en-tête découpé à 1 octet → BGRA identique à l'oracle.
- **Refus retour 4** (detail 71|contexte<<8, contexte ≥ 16) :
  VarDCT XYB RGB/gris/RGBA, animation RGB/VarDCT/conteneur
  `jxlp`, 16 bits gris/RGB/RGBA du corpus conteneur.
- **`sample.jxl` réel** (320×200, VarDCT XYB, codestream nu) :
  refus propre retour 4, detail **4935** (contexte 19 = 16+3
  meta), src 320×200 posée, aucun pixel.
- Capacités : outCap → 2 (detail contexte 34), work → 3
  strictement croissant puis relance pixel-exacte, y compris
  avec réassemblage `jxlp` compté dans le besoin.
- Fuzz wrapper : 600 mutations/troncatures déterministes sous
  guard-pages, retours {0: 522, 4: 74, 1: 4}, aucun crash,
  detail bas toujours 71 ou 33.
- Suites amont rejouées : `tests/jxl/test_modular.py` 35 PASS
  (fuzz 600 {0: 464, 4: 133, 1: 3}) ;
  `tests/jxl/gen_corpus.py --selftest --fuzz 500` OK (81/81,
  500 mutations + 25 727 troncatures, harnais win64 assemblé+lié,
  non exécuté, wine absent).
- Suite projet `python3 tests/run_tests.py` : **11/11 tests OK,
  assemblage win64 OK** (objet 1 033 621 o).

## Limites honnêtes

- **Sous-ensemble Modular exact seulement** : 8 bits, gris/RGB +
  alpha extra non prémultiplié, orientation 1, pas
  d'animation/preview/crop/upsampling/blending/passes multiples,
  restauration gab/EPF inactive, TOC non permuté, ≤ 64 segments
  `jxlp`. Tout le reste = refus propre, jamais de faux pixel.
- **Efforts 2 et 3 RGB/RGBA** (≥ 64×48 testés) : refus propre
  retour 0, detail Modular 13 (contexte 29, raison 3), cause non
  résolue (arbre MA ANS) — ex. `rgb24_e2_refus`. Gris et
  gris+alpha efforts 2/3 passent sur les cas testés, sans
  garantie générale. C'est le trou le plus visible : un lossless
  RGB d'effort par défaut libjxl (3) peut tomber dedans selon
  l'image.
- **Certains flux multi-groupes** refusés retour 0 detail 1
  (ex. `big300_e5_refus` 300×200 effort 5) ; groupes prouvés sur
  les cas du corpus, pas en général. `sq300_e7_refus` retour 4
  detail 4.
- Squeeze, palette delta/implicite, RCT autres que 6/10,
  prédicteurs autres que gradient/weighted : implémentés dans le
  module, **non prouvés sur fichier réel**.
- LZ77 entropique refusé retour 4 detail 19.
- **VarDCT/XYB non décodé** : `sample.jxl` et tout lossy
  photo typique restent en placeholder raison 7. Les briques
  entropie (A) et reconstruction (C) existent et sont prouvées
  séparément ; il manque le parsing bout-en-bout.
- Performances non mesurées (Modular scalaire, pleine résolution
  avant `MakeThumb`, work ≈ 1 Mio + 68 o/pixel estimé).
- Corpus d'un seul encodeur (ffmpeg/libjxl) ; validation sur le
  PC Windows de Jerome encore à faire (titre/log v56, cache 52,
  dossier mixte nu/conteneur/déguisé `.jpg`).

## Build

- `nasm -f win64 main.asm` OK (avertissements `number-overflow`
  préexistants, constantes `0x80000080`/`CW_USEDEFAULT`).
- Lien PE mingw-ld `-e WinMain --subsystem windows` :
  `navigateur-vignettes-v56.exe`, imports système seulement
  (KERNEL32, USER32, GDI32, SHELL32, COMCTL32, ole32 — mêmes
  qu'en v55, aucun import de décodage).
- `navigateur-vignettes-v56.exe` : **1 034 366 o** (v55 :
  978 537 o), SHA-256
  `7730c6acdf7c71dbcf373ab8d4eaa0c5ec10183346df32a1c094dfb6c04b1a10`
  (build mingw-ld local ; `build.bat` GoLink sur Windows produira
  un binaire différent, même source).
- Livrables : `navigateur-vignettes-v56-exe.zip` (exe seul) et
  `navigateur-vignettes-v56-sources.zip` (sélection texte du
  snapshot GitHub, 222 fichiers, + corpus binaires de tests
  AVIF/JXL nécessaires aux suites, comme en v55) dans
  `~/workspace/your_files/` et dans le dossier du projet.
