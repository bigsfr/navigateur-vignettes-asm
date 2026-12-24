# Tests JP2 v46

Corpus + harnais de validation du décodeur `jp2.inc`.

## Lancer

```sh
cd tests/jp2
python3 test_jp2.py --stub            # prouve harnais+realloc sans décodeur
python3 test_jp2.py                   # corpus 94 fichiers, guard, pleine rés.
python3 test_jp2.py --samples         # + sample.jp2 / sample1.jp2 (Jerome)
python3 test_jp2.py --fuzz 600        # + mutations/troncatures, guard, timeout
python3 test_jp2.py --only tiles      # sous-ensemble
python3 test_jp2.py --thumb 160       # thumb imposé, dims vérifiées
python3 test_extra.py                 # cas transformés + ffmpeg si présent
python3 gen_corpus.py                 # régénère corpus + samples (déterministe)
```

Sans `jp2.inc`, `test_jp2.py` sort en code 2 avec un message clair.
Dès que `../../jp2.inc` existe, le même script assemble
`harness_jp2.asm` (ELF, stubs BudgetInit/BudgetCharge conformes
decoders.inc, INF_* définis) et compare le BGRA à l'oracle PNG
PIL/OpenJPEG : lossless exact exigé, lossy MAE ≤ 1,0 et max ≤ 3,
LA/gris-16bits rc=1 comparé ou rc=4 accepté. Relances rc=2/3 en
réallouant outCap/workCap comme `DecodeViaDecoder`. Mode guard par
défaut : entrée, BGRA et work collés à une page PROT_NONE (prouvé :
lecture 1 octet après la fin du fichier = SIGSEGV en guard, OK sans).

## Corpus (`corpus/`, 94 fichiers + 94 oracles PNG + `manifest.csv`)

64 exact (5/3), 28 tolérance (9/7), 2 maybe (LA, gris 16 bits) ;
90 conteneur JP2, 4 codestream brut `.j2k` ; RGB 79, gris 7, RGBA 6,
LA 1, I;16 1. Tailles 1x1 → 1024x768, impaires (63x47, 255x171,
333x257), bandes 800x8/8x800/1x64/64x1. Lossy taux 5/10/20/40/80 et
PSNR 25/35/45 dB. Progressions LRCP/RLCP/RPCL/PCRL/CPRL × ll/lossy.
Couches 1/3/6 × ll/lossy (ll exact seulement si dernière couche taux 1).
Tuiles 16/32/64x48/grosse, offsets image/tuile alignés et désalignés
(le désaligné n'est pas exact vs source chez OpenJPEG/PIL : l'oracle
est le décodage PIL). Résolutions 1/2/3/6. Codeblocks
16x16/32x32/64x64/64x16/16x64. Précincts 16/32/64/128x32 (PIL les
interprète en taille max : le manifest relève les précincts réels par
résolution). MCT 0/1 RGB/RGBA ll/lossy (défaut PIL : MCT 0 ; RGBA
reste MCT 0 même demandé 1). PLT, commentaire COM.
Le manifest donne paramètres demandés **et** relevés réels du
codestream (SIZ/COD/QCD parsés : progression, couches, MCT, transform,
codeblock+style, précincts, tuiles, SOP/EPH, marqueurs, sha256).

## Échantillons Jerome (`samples/`)

- `sample.jp2` 320x200 RGB, 5/3 lossless, LRCP, 1 couche, 1 tuile,
  MCT 0 : `sample.oracle.png` pleine + `sample.ref320.png`.
- `sample1.jp2` 2717x3701 RGB, 9/7 lossy, RPCL, 6 couches, tuiles
  1024x1024 (3x4=12), MCT 1, précincts 128/256, SOP+EPH présents
  (5346 chacun), codeblock style 32, QCD style 2 : `sample1.ref320.png`
  (235x320). `samples.json` : sha256, extrema, moyennes, relevé complet.
  `--samples` compare en pleine résolution contre PIL décodé à la volée
  (sample exact, sample1 tolérance).

## Limites PIL/OpenJPEG (options d'écriture)

PIL 10.2 `Jpeg2KImagePlugin._save` expose : offset, tile_offset,
tile_size, quality_mode, quality_layers, num_resolutions,
codeblock_size, precinct_size, irreversible, progression, cinema_mode,
mct, signed, comment, plt, no_jp2. **Pas de SOP/EPH** (un kwarg
`sop=True` est silencieusement ignoré — vérifié ; SOP/EPH du corpus =
0 partout, couverts par sample1 réel et le fuzz), pas de styles de
codeblock (bypass/reset/termall/vsc/er/segmark), pas de PPM/PPT/TLM/
PLM, pas de QCD manuelle, pas de sous-échantillonnage de composantes,
pas de COC/QCC par composante, offset seul refusé (tile_size requis,
tile_offset ≤ offset). Pas d'`opj_compress` installé ici.
Intégration main.asm v46 appliquée le 2026-12-24 (voir `INTEGRATION.md`).
Corpus binaire non poussé sur GitHub (snapshot texte) : régénérer par
`gen_corpus.py` ; échantillons Jerome hors dépôt (`~/workspace/user/files/`).

## Résultats (2026-12-24)

- Corpus : **94 ok, 0 échec** (lossless exact, lossy MAE ≤ 0,007).
- Échantillons : `sample.jp2` exact (MAE 0, max 0) ;
  `sample1.jp2` MAE 0,0020, max 1 (2717x3701, workNeed
  293 517 504 octets, ~5,9 s sur la machine de test).
- `--thumb 160` : 94 ok. `--fuzz 600` : 0 échec (guard + timeout).
- `test_extra.py` : 12 ok — QCD style 1 (scalaire dérivé, formule
  E-5) identique au style 2 équivalent et MAE 0,0012 vs PIL, POC
  inséré, COC/QCC insérés, TLM sauté, PPM/PPT construits par
  déplacement des en-têtes de paquets, refus propres RGN et palette
  (rc=4), sous-échantillonnage 4:2:0 sYCC ffmpeg/libopenjpeg
  (MAE 0,467, réplication vs interpolation OpenJPEG), SOP/EPH
  ffmpeg natif 5/3 exact.
- Non prouvés faute d'encodeur disponible : styles codeblock
  bypass/reset/termall/vertically causal (implémentés ; segmentation
  symbols prouvée par sample1), PLM (sauté comme marqueur inconnu à
  longueur), POC multi-segments réordonnant le flux (segment unique
  couvrant tout prouvé), surcharges COD/COC/QCD/QCC/POC de tuile.
- `ref_jp2.py` est le prototype Python miroir (sans librairie codec)
  ayant servi à valider l'algorithme ; ses crochets de recherche
  (SCAN, PASSORDER, RESETMODE, SIGNMODE, SIGNMAP, REFCTX, INITCTX)
  sont inactifs par défaut et ne sont pas des options produit.

- Intégration v46 (2026-12-24) : `--samples --fuzz 600` = **96 ok,
  0 échec** en un run (corpus 94 + sample exact + sample1
  MAE 0,0020 max 1, fuzz 600). Sous forte charge machine, le
  décodage pleine résolution de sample1 peut dépasser le budget
  dur commun (detail 33) ; en taille vignette (thumb 256) il
  décode en ~0,1 s, c'est le chemin produit.
