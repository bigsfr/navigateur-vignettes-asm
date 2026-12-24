# JPEG perf v42 — profilage et prototype (sans toucher v41)

Livrables, à intégrer après v41 :

- `jpeg-perf-v42.inc` — nouveau code (macros entropie, blocs baseline/DC/AC
  v42, scan v42, tables). Garde d'inclusion : double `%include` sûr.
- `jpeg-perf-v42.patch` — patch unifié `decoders.inc` + `main.asm`
  (168 lignes, s'applique proprement sur l'état v41 du 2026-12-24,
  assemblage `nasm -f win64 main.asm` vérifié sur copie patchée).
- `tests/test_jpeg_perf_v42.py` — harnais : corpus photo Pillow,
  mesures A/B entrelacées même processus, exactitude, fuzz, qualité
  du dénominateur agressif. Ne modifie ni `decoders.inc` ni `main.asm`.

`decoders.inc` et `main.asm` du projet n'ont **pas** été modifiés.

## Résultat (médianes A/B entrelacées, VM partagée, thumb 160)

| cas | avant | après | ratio |
|---|---:|---:|---:|
| baseline 2048×1536 q90 4:2:0 | 8,20 ms | 7,62 ms | 0,93 |
| baseline 4032×3024 q95 4:2:0 | 38,75 ms | 36,60 ms | 0,94 |
| baseline 2048×1536 q98 4:4:4 | 20,21 ms | 19,13 ms | 0,95 |
| baseline 1024×768 q90 (dénom 4) | 3,60 ms | 3,53 ms | 0,98 |
| **progressif 1024×768 q90 (dénom 4)** | **13,73 ms** | **9,34 ms** | **0,68** |
| **progressif 2048×1536 q90 (dénom 8)** | **3,88 ms** | **2,77 ms** | **0,71** |
| **progressif 3000×2000 q92 (dénom 8)** | **7,60 ms** | **5,33 ms** | **0,70** |
| **progressif 2048×1536 q98 4:4:4** | **9,46 ms** | **5,75 ms** | **0,61** |

Thumb 320 : progressif 2048×1536 q90 (dénom 4) 41,44 → 26,64 ms (0,64),
progressif q98 4:4:4 95,67 → 60,93 ms (0,64), baseline −2 à −8 %
(dénom 2 : +1 à +3 %, dans le bruit mais répété, voir limites).
Sortie **bit-identique** partout (hash BGRA), baseline et progressif.

Le « JPG très long » de Jerome, c'est surtout le progressif : à image
égale, 1024×768 progressif coûtait 13,7 ms contre 3,6 ms en baseline
(thumb 160), et 2048×1536 progressif dénom 4 coûtait 41 ms contre
10 ms. Il reste ~2,6× plus cher que la baseline après v42 : c'est
inhérent au format (10 scans, ~2× plus de symboles, bits de
raffinement), pas un bug restant identifié.

## Profilage (avant v42)

Corpus photo synthétique Pillow (bruit multi-octaves + formes +
détails, qualités 75–98, 4:2:0/4:2:2/4:4:4/gris, restart, baseline
et progressif, 640×480 à 4032×3024). Ablation + compteurs + rdtsc
par type de scan, thumb 160 sauf mention :

- Baseline 2048×1536 q90 dénom 8 : entropie+scan ≈ 95 % du temps,
  IDCT ≈ 0,2 ms, couleur ≈ 0,15 ms. Pleine résolution : entropie
  ≈ 12 ms, IDCT ≈ 8 ms, couleur ≈ 2 ms sur 24 ms. L'IDCT AVX2 et la
  couleur AVX2 v20 ne sont pas le problème en vignette.
- 559 450 symboles AC/DC, 73 728 blocs, chemin Huffman lent
  (>10 bits) : 5 783 symboles, soit ~1 %. Un lookahead 11/12 bits
  ne peut donc pas rapporter plus de ~0,5 % : **non fait**, tables
  inchangées (10 bits, 2 Kio par table, chaudes en L1).
- Progressif 2048×1536 dénom 4 (thumb 320) : raffinement AC ≈ 66 %
  des cycles, AC premier ≈ 15 %, DC ≈ 6 %, finition ≈ 12 %.
  467 364 appels `BudgetCharge` (1 par bloc et par scan),
  7 865 224 itérations de boucle k dans le raffinement
  (balayage k=Ss..Se par bloc), plans coefficients 128 o/bloc
  retraversés à chaque scan (~9 Mio × 10 scans).
- Progressif dénom 8 : les scans AC sont déjà sautés (v34), il reste
  147 456 blocs DC décodés un par un + recherche de marqueur octet
  par octet sur ~400 Kio.

## Ce que fait v42

1. **Entropie combinée** : 25 bits garantis avant le symbole
   (`JPGR42_ENSURE32`, refill 32 bits SWAR existant), code Huffman
   (≤10) + bits de valeur (≤15) consommés sans second contrôle de
   refill. Chemin lent inchangé via `JpegHuffDecode`.
2. **Baseline** : boucle « tail » dès k > kmax(dénominateur)
   (24/4/0 pour dénom 2/4/8) — plus de lecture keep/zigzag/quant ni
   d'extend/store, juste Huffman + saut des bits ; EOB rapide ;
   IDCT n=1 inline en dénom 8.
3. **Progressif compact + masque** : seuls les coefficients du coin
   gardé n×n sont stockés (128/32/8/2 o/bloc selon dénominateur au
   lieu de 128), plus un masque 64 bits des non-nuls par bloc
   (plan dédié, `composant+144`, maintenu par DC/AC-premier).
   Raffinement : seuls les non-nuls du coin sont visités un par un,
   les bits de raffinement hors coin sont comptés en `popcnt` et
   consommés en vrac, positions des zéros par `PDEP` sur le masque,
   le tout inline (macros) au lieu de ~429 000 appels de
   sous-routines par décodage (1024×768).
4. **Scan v42** : flux entropie en registres (r13/r14/r15) pendant
   tout le scan, composants/tables DC/AC/quant en cache cadre,
   budget chargé par MCU (entrelacé) / par ligne (composant unique)
   au lieu d'un appel par bloc, dispatch direct.
5. **Patchs associés** : `div` par bloc supprimée (table
   `jpgDenomToN`, IDCT + finition), recherche du marqueur du scan
   sauté en AVX2 (32 o/itération, jamais de lecture hors fichier),
   stride compact dans `JpegCoeffPtr`/allocation/finition.

Sémantique inchangée : mêmes coefficients, même IDCT entière, même
couleur → sortie bit-identique. Seule différence observable :
granularité du budget (détail 33) à l'MCU/la ligne près, total
d'unités identique (64/bloc) ; en cas d'épuisement du budget en
plein MCU, l'image partielle peut différer de quelques blocs.

## Exactitude vérifiée

- Corpus photo généré (16 cas × thumb 160/320) : hash identique.
- Corpus existants `tests/jpeg/corpus` + `corpus_v30` (50 fichiers,
  scripts progressifs, restart, tronqués, Facebook) : rc, détail et
  hash identiques, thumb 160 et 4096 — 100/100.
- Fuzz mutations (flips, troncatures, marqueurs) : 400/400 dans le
  harnais livré, 600/600 dans un run séparé, rc/détail/hash égaux.
- Assemblage win64 du `main.asm` patché (copie) : OK. Pas de test
  sur le PC de Jerome (Haswell) : `PDEP`/`tzcnt`/`blsr`/`popcnt`
  sont Haswell (BMI1/BMI2), à confirmer par son log v42.

## Dénominateur agressif : mesuré, non activé

Forcer dénom 8 quand la sortie passe sous la vignette (1024×768,
thumb 160 : sortie 128 au lieu de 256, upscale ×1,25 ensuite) :
MAE 2,18 → 6,04, PSNR 36,9 → 28,2 dB contre référence Pillow
160×120. Gain de temps réel en progressif (les scans AC deviennent
sautables) mais perte de qualité nette et upscale nearest-neighbor
dans l'affichage actuel. **Non activé** ; à ne proposer qu'en option
explicite « aperçu rapide » si Jerome le demande.

## Intégration exacte (après v41)

```bat
patch -p1 < jpeg-perf-v42.patch
```

Le patch fait, atomiquement (ne pas appliquer partiellement) :

1. `main.asm` : `%include "jpeg-perf-v42.inc"` juste après
   `%include "decoders.inc"`.
2. `decoders.inc` : dispatch scan → `JpegDecodeScanV42`, allocation
   compacte + plan masque, finition compacte, `div` → table,
   skipscan AVX2, `JpegCoeffPtr` stride compact.

Ensuite, **chaque harnais qui inclut `decoders.inc` seul doit aussi
inclure `jpeg-perf-v42.inc` juste après** (sinon symboles
`jpgDenomToN`/`JpegDecodeScanV42` indéfinis) :
`tests/png/harness_lib.asm`, `tests/png/harness.asm`,
`tests/harness*.asm`, `tests/work/harness.asm`. La garde d'inclusion
rend le double include sûr.

Attention : les anciennes fonctions `JpegDecodeScan`,
`JpegDecodeBlockBaseline`, `JpegBlockDC`, `JpegBlockAC` restent dans
`decoders.inc` mais sont **incompatibles** avec le stockage compact
progressif (elles supposent 128 o/bloc raster). Ne pas les
réactiver ; les supprimer dans un nettoyage ultérieur si souhaité.

`workNeeded` : plans coefficients réduits, +8 o/bloc de masque en
progressif (dénom 1 : net +8 o/bloc). Le mécanisme de croissance du
work buffer (rc=3) couvre les deux sens.

Vérification après intégration :

```bat
python tests\test_jpeg_perf_v42.py
python tests\jpeg\test_jpeg_v30.py
build.bat   (bumper la version/log en v42)
```

Puis test Jerome sur son dossier photo (baseline + progressif,
thumb 160 et taille agrandie) : temps par fichier dans le log,
vignettes identiques à v41.

## Limites / pistes restantes

- Baseline : −5 à −8 % seulement. La boucle symbole est bornée par
  la chaîne de dépendances bitbuf → table → décalage ; un gain
  supérieur demanderait du multi-symboles par lookahead ou un
  bitstream type libjpeg-turbo, gros chantier, risque d'exactitude.
- Progressif dénom 1 (pleine résolution) : coefficients compacts =
  128 o/bloc comme avant, gain limité au masque/vrac ; la finition
  IDCT y domine davantage.
- Mesures sur VM partagée (AMD EPYC, CPU throttlé) : ratios A/B
  entrelacés fiables, valeurs absolues à re-mesurer sur le i5-4590.
