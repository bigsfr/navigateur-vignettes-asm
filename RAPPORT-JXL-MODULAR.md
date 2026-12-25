# Rapport — chantier JXL maison B : Modular (v55, non intégré)

Date des mesures : 2026-12-25. `main.asm` et les autres `.inc` n'ont
pas été touchés. Aucun code tiers copié ; ffmpeg/libjxl uniquement
comme générateur du corpus et oracle de décodage BGRA.

## Fichiers exacts produits

| Fichier | Taille | Rôle |
|---|---:|---|
| `jxl_modular.inc` | 6 219 lignes, 128 128 octets | décodeur Modular 100 % NASM x86-64 scalaire (Haswell), primitives bit/ANS/prefix locales préfixées `JxlM`, aucune librairie, aucun appel système |
| `tests/jxl/test_modular.py` | 300 lignes, 12 169 octets | harnais ELF64 (même NASM, convention Win64/ms_abi), corpus, MAE/max, assemblage win64, capacités, fuzz guard-pages |
| `tests/jxl/corpus_modular/` | 774 647 octets | 24 cas `.jxl` + 21 oracles `.bgra` + `manifest.json` |
| `RAPPORT-JXL-MODULAR.md` | ce fichier | limites prouvées / non prouvées |

## API

```text
JxlModularDecode(rcx=buf codestream nu, rdx=len, r8=out BGRA,
                 r9=info 128 octets) -> eax
  1  ok, BGRA width*height*4 dans out
  0  entrée invalide / refus propre (info.detail posé)
  2  outCap insuffisant (width/height posés)
  3  work insuffisant (info.workNeeded posé, croissant à chaque
     relance : relancer avec workSize >= workNeeded jusqu'à autre code)
  4  variante valide mais hors sous-ensemble prouvé (detail posé)
```

`info` : entrées `+16 outCap`, `+24 workPtr` (aligné 16),
`+32 workSize` ; sorties width/height, src_width/src_height,
workNeeded, detail, channels, bit_depth, extra_channels,
groups_x/groups_y, flags (1 palette, 2 RCT, 4 squeeze, 8 prefix,
16 ANS, 32 weighted, 64 groupes, 128 alpha), tree_leaves,
coded_channels, transforms (flux global), group_dim, colour_space
(0 RGB, 1 gris), alpha_present. Détail complet en tête de
`jxl_modular.inc`. Registres callee-saved préservés.

Bornes : longueur ≤ 256 Mio, dimensions 1..8192 par axe,
≤ 16 777 216 pixels, canaux codés ≤ 96, transforms ≤ 64/flux,
nœuds d'arbre ≤ 8192, clusters ≤ 256, alphabet prefix ≤ 32768.
Lectures bornées par section/fichier, écritures bornées par
outCap/workSize vérifiés, état ANS final vérifié (`0x130000`) :
un flux incohérent est refusé, jamais rendu comme valide.

## Prouvé (pixel-exact, MAE 0 / max 0 contre oracle ffmpeg BGRA)

Commande : `python3 tests/jxl/test_modular.py`
Résultat mesuré le 2026-12-25 : **35 PASS, 0 FAIL**, dont
assemblage `nasm -f win64 jxl_modular.inc`, 21 décodages
pixel-exacts du corpus, 3 refus propres connus, outCap→2,
work→3 puis relance pixel-exacte, 5 entrées dégénérées refusées,
fuzz 600 mutations/troncatures déterministes en guard-pages
(répartition des retours : 464×0, 133×4, 3×1, aucun signal,
aucun timeout).

Corpus (`tests/jxl/corpus_modular/manifest.json`, généré par
ffmpeg/libjxl `-distance 0 -modular 1`, oracle
`ffmpeg -pix_fmt bgra -f rawvideo`) :

- gris, gris+alpha, RGB, RGBA 8 bits ; 1×1, 3×2, 16×16, 32×32,
  64×48, 64×64, 256×16, 17×257, 300×200 ;
- efforts présents pixel-exacts : 1, 2 (gris et gris+alpha),
  3 (gris), 4, 5, 6, 7 ;
- arbre MA (jusqu'à 49 feuilles dans le corpus), prédicteurs
  gradient et weighted (propriété 15 incluse, cas `gray32_e3`,
  `tiny3_e7`), RCT, palette explicite (`few64_e7`, `ts_e5`,
  `biggrad300_e7`), alpha extra channel non prémultiplié ;
- entropie ANS et prefix codes, context maps simples/complexes ;
- groupes 256 : 300×200 en 2×1 (`bigflat300_e1`,
  `biggrad300_e7` palette+alpha) et 17×257 en 1×2
  (`tall17x257_e7`), pixel-exacts.

Évaluation systématique hors corpus (même génération ffmpeg,
64×48, efforts 1..7) : gris testsrc2 7/7 pixel-exacts,
gris+alpha gradients 7/7, RGB testsrc2 efforts 1,4,5,6,7
pixel-exacts, RGBA gradients efforts 1,4,5,6,7 pixel-exacts.

## Non prouvé / refusé proprement (ne pas déclarer complet)

- **Efforts 2 et 3 RGB/RGBA** sur les images testées ≥ 64×48 :
  refus propre retour 0, détail 13 (état ANS final incorrect),
  ex. `rgb24_e2_refus` dans le corpus. Cause non résolue :
  le prototype de débogage reproduit le même échec sur l'arbre MA
  ANS de ces fichiers ; aucun contournement non prouvé n'a été
  introduit. Gris et gris+alpha efforts 2/3 passent sur les cas
  testés, sans garantie générale.
- **Certains flux multi-groupes** : `big300_e5_refus`
  (RGB 300×200 effort 5) refus propre retour 0 détail 1 (EOF
  borné pendant le décodage d'un groupe) ; même famille observée
  sur 300×200 effort 4/7 testsrc2/gradients et 300×300 effort 1.
  Les groupes sont donc prouvés sur les cas ci-dessus, pas en
  général.
- **`sq300_e7_refus`** (300×300 effort 7) : retour 4, détail 4
  (variante de frame hors sous-ensemble), refus propre.
- **Squeeze** : implémenté (meta-apply + inverse), mais aucun
  fichier ffmpeg généré pendant le chantier ne l'a produit ;
  **non prouvé sur fichier réel**.
- **Palette delta / implicite / delta weighted** : implémentés,
  non prouvés sur fichier réel (seule la palette explicite sans
  delta est pixel-exacte dans le corpus).
- **LZ77 entropique** : refus propre retour 4, détail 19.
- Refus propres retour 4 également : conteneur ISOBMFF (seul le
  codestream nu `FF 0A` est accepté), XYB, YCbCr, ICC, VarDCT,
  animation/preview, profondeur ≠ 8 bits (16 bits inclus),
  extra channel non-alpha, `dim_shift != 0`, alpha prémultiplié,
  upsampling, crop, blending non nul, passes multiples, flags
  patches/splines/noise/LF frame, restauration gab/EPF active ou
  par défaut, TOC permuté, LfGroup non vide, HfGlobal non vide,
  orientation ≠ 1.
- RCT types prouvés sur fichiers réels : 6 et 10 (le code couvre
  0..41, non tous prouvés). Propriétés de référence 16+ et
  prédicteurs autres que gradient/weighted : implémentés,
  couverture réelle limitée aux cas du corpus.
- Performances : non mesurées ; scalaire, aucun SIMD. Le besoin
  work initial est estimé à environ 2 Mio + 68 octets/pixel,
  puis allocations réelles bornées avec relance retour 3.

## Intégration

Non intégré : `main.asm` inchangé. `jxl_entropy.inc` étant fait en
parallèle avec une API inconnue, toutes les primitives sont locales
(préfixe `JxlM`) ; la fusion pourra les remplacer par celles du
chantier entropie après re-validation du corpus. Avant intégration
dans le navigateur, traiter au minimum les efforts 2/3 RGB/RGBA
et les flux multi-groupes refusés ci-dessus, ou accepter ces
refus propres comme limites du format supporté.
