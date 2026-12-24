# Rapport JPEG turbo — gains sûrs, bit-identiques

> **Intégration v47 (2026-12-24)** : reporté sur la base v46
> (JP2 + GIF + sécurité) dans la copie isolée
> `navigateur-vignettes-jpeg-v47` — voir `INTEGRATION-V47.md`
> pour la fusion 3-way, les conflits vérifiés et les preuves
> rejouées contre les `.inc` v46. `APP_VERSION` passe à `v47`,
> `RENDER_VERSION` reste `43` (bit-identique). Le texte ci-dessous
> est le rapport d'origine sur base v45, mesures inchangées.

Base : `main` v45 (`c589d21`). Branche dédiée, PR **draft** : intégrer
après JP2 v46, la PR #3 (GIF) et la PR #4 (sécurité), en reportant ces
changements sur la base alors courante. `APP_VERSION` reste `v45` et
`RENDER_VERSION` reste `42` : aucun pixel ne change (voir Exactitude),
le cache de rendu existant reste valide. Aucun code copié : principes
inspirés de libjpeg-turbo (extend sans branche, IDCT sans tests de
zéro), implémentation assembleur originale, 100 % Haswell, aucune
librairie.

Fichiers touchés : `decoders.inc`, `jpeg-perf-v42.inc`,
`jpeg-perf-v43.inc`, ce rapport, `tests/test_jpeg_turbo.py`.

## Changements

### 1. Extend sans branche (`jpeg-perf-v42.inc`, `JPGR42_EXTEND`)
Seuil `2^(n-1)` ; `cmp` + `sbb rcx,rcx` donne le masque −1 si la valeur
brute est sous le seuil, on retranche alors `2^n−1 = 2·seuil−1`
(`lea`/`and`/`sub`), sinon rien. `n=0` sort directement (brut = 0).
`n ≤ 15` partout (catégorie DC contrôlée, taille AC = quartet).

### 2. Raffinement progressif sans branche (`JPGR42_REFINE_ONE`)
Le bit consommé, la validité du slot compact et l'absence du bit `Al`
deviennent trois masques ANDés ; le delta signé ±p1 (formule
`xor`/`sub` sur le signe du coefficient) est masqué à zéro dès qu'une
condition tombe. Le stockage final réécrit alors la valeur inchangée
(slot −1 ramené à 0 : `coeff[0]` relu puis réécrit à l'identique,
mono-thread par bloc, aucun effet observable).

### 3. Finition progressive sans zéroïsage inutile (`JpegFinish.finprog`)
Le bloc de 256 o n'est plus zéroïsé avant déquantisation : la boucle
écrit tout le coin n×n, et l'IDCT ne lit que ce coin (n=8 : les 64 ;
n=4/n=2 : coin au pas 8). Vérifié avec tampon de travail empoisonné
(`0xA5`) dans le harnais.

### 4. IDCT sans tests zéro, choix adaptatif par densité
Trois corps générés par macro (n=8 et n=4) : int64 avec saut des nuls
(historique), int32 avec saut, int32 sans aucun test de zéro par
coefficient (les lignes entièrement nulles restent sautées par
`vptest` de ligne dans les trois cas). Le choix densité évite la
pénalité du sans-test sur image plate :
- baseline denom1 : position k finale du bloc (EOB) ≤ 8 → saut des
  nuls, sinon sans test (seuil mesuré : k≤8 bat k≤16 et k≤4 sur
  q75/q90/dégradé/plat ; sans adaptatif, l'image plate régressait) ;
- baseline denom2 (n=4) : sans test toujours, gagnant mesuré même sur
  image plate ;
- progressif : popcnt du masque non-nuls du coin ≤ 16/64 (denom1) ou
  ≤ 4/16 (denom2) → saut des nuls, sinon sans test.

### 5. IDCT int32 `vpmulld` avec garde débordement
Les modes int32 exigent max|coefficient déquantisé| < 2048 sur le coin
lu. L'appelant le garantit par un drapeau suivi à l'écriture de chaque
coefficient du coin (baseline : DC en 64 bits — `dcPred` peut dépasser
int32 en crafted — et AC gardés, produit int32 exact car
|AC| ≤ 32767 et quant ≤ 65535 ; finition progressive : boucle de
déquantisation, coeff int16 × quant uint16, produit int32 exact).
Drapeau levé → repli int64 historique, bit-identique sans borne.
Preuve de borne (n=8, |K| ≤ 8035) : |acc ligne| ≤ 8·2047·8035 =
131 581 160, |tmp| ≤ 8032 après `(acc+8192)>>14`, |acc colonne| ≤
8·8032·8035 = 516 296 960 ; n=4 : 61 966 784 / 3783 / 114 518 976.
Tous produits et sommes tiennent en int32 signé, `vpmulld`/`vpaddd`
sont exacts, `vpsrad` égale le décalage arithmétique scalaire, et le
clamp `vpminsd`/`vpmaxsd` de `acc+8192` à [−128<<14, 127<<14] avant
`>>14` égale le clamp final [0,255] après +128.
Un balayage AVX2 du bloc dans l'IDCT a été mesuré puis abandonné :
il coûtait plus cher que le gain sur image plate (solid denom2 :
+0,55 ms) ; le drapeau à l'écriture est au même coût sur photo dense
et gratuit sur image plate.

### 6. Cache du builder multi-symbole, clé exacte (`jpeg-perf-v43.inc`)
La table multi ne dépend que du lookahead 10 bits de la table AC
(1024 mots à +1408, seuls lus par le builder), et les tables Huffman
standard se répètent d'une photo à l'autre. Cache statique entre
images : un slot par index de table AC (0..3), clé = copie intégrale
du lookahead (2 Kio) comparée octet par octet en AVX2 — aucun hash,
aucune collision possible ; la dernière table vue pour l'index écrase
la précédente. Concurrence (workers ≤ 4) : spinlock `xchg` + `pause`
protégeant comparaison, copie sortante (8 Kio) et publication
(clé+table, valide en dernier) ; la construction se fait hors verrou
dans le tampon de l'appelant, deux workers sur la même table nouvelle
construisent en parallèle le même résultat. Aucun appel ni échec
possible sous verrou. Gate inchangé (baseline, denom ≥ 4, ≥ 512 MCU) :
le multi en denom2 restait perdant aux mesures prototypes.

Alignements 16 ajoutés sur les entrées chaudes (bloc baseline,
boucles AC/tail, IDCT et ses corps, finition) : effet mesuré sur
image plate.

## Exactitude (base v45 contre nouveau, même processus ou harnais)

- Corpus 74 fichiers × 4 vignettes (160/256/640/4096) = **296/296
  identiques** (rc, dimensions, échelle, detail, hash MD5 BGRA) :
  corpus généré (baseline/progressif, q75–q98, 411/420/422/444, gris,
  CMYK, plat, uni, dégradé) + `tests/jpeg/corpus{,_v30}`.
- Fuzz mutations (octets aléatoires, troncatures, bit-flips, splices,
  graines progressif incluses) : **480/480 identiques**.
- Crafted débordement : quant 16 bits 65535/1000/300, coefficients
  taille 15, accumulation DC (+15000/bloc, quant 100), baseline et
  progressif, frontière déquantisé 2047/2048/2049 — **tous identiques
  à la base** aux dénominateurs 1/2/4/8. Ces cas discriminent : le
  prototype combo sans garde y différait de la base (denom1/2).
- Cache builder : alternance tables standard/optimisées (200
  décodages séquentiels) et 4 threads × 200 décodages denom4,
  hash identiques à la base, aucune erreur.
- `tests/test_jpeg_turbo.py --base-dir <.inc de la base>` rejoue
  stabilité, corpus+crafted, fuzz et bench A/B (33 fichiers générés,
  132 cas, fuzz 240 : 0 erreur à la livraison de cette branche).
- Assemblage `nasm -f win64 main.asm` OK (warnings préexistants
  uniquement), `main.obj` 612 477 o. Non testé sur le PC de Jerome :
  à valider là-bas (log, vignettes/s) après intégration.

## Mesures A/B (médianes entrelacées, même processus, ms)

Corpus photo généré par le générateur de `tests/test_jpeg_perf_v42.py`
(graine 1000+largeur), machine partagée : lire les ratios, pas les
absolus. `d1/d2/d4/d8` = dénominateur DCT. Hash identique partout.

| cas | base | nouveau | ratio méd | ratio min | hash = |
|---|---:|---:|---:|---:|:--:|
| base640_t256_d2 | 2.81 | 1.97 | 0.700 | 0.692 | oui |
| base640_t640_d1 | 3.94 | 2.36 | 0.599 | 0.598 | oui |
| base1024_t512_d2 | 5.85 | 3.97 | 0.679 | 0.673 | oui |
| base1024_t640_d1 | 8.21 | 5.09 | 0.620 | 0.631 | oui |
| base1024_t256_d4 | 2.83 | 2.35 | 0.831 | 0.826 | oui |
| base1024_t128_d8 | 2.00 | 1.75 | 0.874 | 0.876 | oui |
| base1024q75_t640_d1 | 6.10 | 4.09 | 0.671 | 0.671 | oui |
| base1024q98_444_t1024_d1 | 20.09 | 11.07 | 0.551 | 0.568 | oui |
| base2048_t640_d2 | 16.76 | 11.36 | 0.678 | 0.674 | oui |
| base2048_t2048_d1 | 24.18 | 15.96 | 0.660 | 0.671 | oui |
| base2048_422_t2048_d1 | 29.75 | 25.77 | 0.866 | 0.674 | oui |
| base2048_444_t2048_d1 | 59.44 | 32.97 | 0.555 | 0.684 | oui |
| gray2048_t2048_d1 | 14.42 | 9.53 | 0.661 | 0.656 | oui |
| base4032_t1024_d2 | 80.90 | 54.12 | 0.669 | 0.665 | oui |
| base4032_t512_d4 | 35.55 | 30.06 | 0.846 | 0.846 | oui |
| base4032_t256_d8 | 25.50 | 24.21 | 0.949 | 0.939 | oui |
| solid2048_t2048_d1 | 8.29 | 7.98 | 0.962 | 0.949 | oui |
| solid2048_t1024_d2 | 3.65 | 3.25 | 0.892 | 0.909 | oui |
| grad2048_t2048_d1 | 11.62 | 10.58 | 0.910 | 0.910 | oui |
| grad2048_t1024_d2 | 6.47 | 5.67 | 0.876 | 0.878 | oui |
| flat1024q95_t640_d1 | 3.62 | 3.18 | 0.879 | 0.885 | oui |
| flat1024q95_t512_d2 | 2.29 | 1.94 | 0.848 | 0.856 | oui |
| prog640_t256_d2 | 6.13 | 4.75 | 0.774 | 0.775 | oui |
| prog1024_t256_d4 | 9.46 | 8.07 | 0.853 | 0.858 | oui |
| prog1024_t128_d8 | 0.79 | 0.68 | 0.856 | 0.856 | oui |
| prog1024_t512_d2 | 12.48 | 9.71 | 0.778 | 0.775 | oui |
| prog1024_t640_d1 | 15.61 | 13.32 | 0.853 | 0.852 | oui |
| prog2048_t512_d4 | 27.26 | 23.31 | 0.855 | 0.853 | oui |
| prog2048_t256_d8 | 2.87 | 2.43 | 0.849 | 0.847 | oui |
| prog2048_t1024_d2 | 35.31 | 27.89 | 0.790 | 0.790 | oui |
| prog2048_t2048_d1 | 47.18 | 42.76 | 0.906 | 0.903 | oui |
| prog4032_t512_d4 | 129.60 | 107.47 | 0.829 | 0.829 | oui |
| prog4032_t256_d8 | 11.32 | 9.41 | 0.831 | 0.829 | oui |
| solidprog_t2048_d1 | 19.55 | 20.63 | 1.055 | 1.048 | oui |
| solidprog_t1024_d2 | 9.27 | 8.85 | 0.954 | 0.951 | oui |

Synthèse : baseline denom1 ≈ 0,62, denom2 ≈ 0,67–0,70, progressif
denom4 ≈ 0,85, denom8 ≈ 0,85 — conformes aux prototypes mesurés,
garde et adaptatif inclus. Image plate baseline : gain net
(0,96 denom1, 0,89 denom2) au lieu de la régression du sans-test
systématique. Seule régression : progressif uni denom1 (1,05,
entropie des scans dominante, garde de finition par coefficient) ;
progressif uni denom2 gagne (0,95).
