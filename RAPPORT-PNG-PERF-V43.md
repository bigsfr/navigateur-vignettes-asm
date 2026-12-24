# PNG perf v43 — profilage et prototype (projet non modifié)

Livrables dans `/tmp/png-v43/` :

- `png-perf-v43.patch` — patch unifié sur `decoders.inc` seul
  (770 lignes ; s'applique proprement sur l'état copié au départ
  **et** sur l'état actuel du projet, vérifié `patch --dry-run` ;
  assemblage `nasm -f win64 main.asm` vérifié sur copie patchée
  des fichiers actuels du projet).
- `apres/decoders.inc` — état après patch ; `avant/decoders.inc` —
  base de comparaison.
- `bench.c`, `one_ab.c`, `guard.c`, `gen.py`, `gen_filters.py`,
  `stats.py`, `apply1..4.py` — harnais A/B entrelacé même processus,
  corpus photo synthétique Pillow, filtres forcés, statistiques
  inflate, exactitude, page de garde.

Le projet `~/workspace/your_files/navigateur-vignettes-asm` n'a pas
été modifié par cette mission (il a évolué en parallèle côté JPEG ;
le patch PNG s'y applique tel quel).

## Profilage (avant, VM partagée AMD EPYC, médianes/min)

Corpus photo Pillow (bruit multi-octaves + formes, comme le corpus
JPEG v42), RGB/RGBA 800×600 à 4032×3024, captures écran, filtres
forcés 0–4. PNG photo libpng : filtre Paeth quasi partout
(1077/1080 lignes en 1920×1080 RGB), ~1,0 symbole inflate/px
(1,37 en 1000×707), 94 % de littéraux, matchs len 6/7 dominants
dist ≥ 64, codes lit > 10 bits = 2,4 % des symboles.

Ablation 1920×1080 RGB, total 47,0 ms :

| phase | ms | part |
|---|---:|---:|
| inflate symboles (hors copie) | ~8,1 | 17 % |
| copie de matchs | ~15,0 | 32 % |
| défiltrate Paeth (par pixel AVX128) | ~23,2 | 49 % |
| conversion BGRA | ~0,5 | 1 % |
| resize MakeThumb | borné < 0,5 (dst ≤ 160×160, ~14 kpx en 160×90) | < 1 % |

Causes identifiées :

- Copie : cascade 32/16/8/4/1 + `vzeroupper` par match ; les
  matchs dominants len 6/7 dist ≥ 32 tombaient en boucle octet.
  Écran (dist 1–3, len ~248) : copie octet de 6,2 Mio = 7,1 ms
  sur 9,8 ms.
- Inflate : refill contrôlé à 15 bits avant chaque symbole et
  avant extra/dist, budget symboles `dec` mémoire par symbole,
  codes > 10 bits en décodage bit-à-bit avec locaux mémoire
  (`PngHuffSlowReg`, 48 k appels en 1920×1080).
- Paeth : ~25 instr VEX128/px, dont ~11 uops port5 (Haswell) ;
  prédicteur = a dans 77 % des octets, blocs de 4 px tout-a
  57 % (mesuré), ce qui rend la spéculation rentable.

## Ce que fait le patch

1. **Copie de match large** : len ≤ 16 dist ≥ 8 = 1–2 qwords
   séquentiels ; dist 1–7 = motif périodique `pshufb` (tables
   rotation pour len > 16) ; len > 16 = boucles ymm/xmm/qword
   selon dist, queue exacte deux-stores ; overshoot d'écriture
   uniquement gardé par la fin brute exacte `[rbp-376]` (jamais
   hors allocation, vérifié page de garde) ; `vzeroupper` une
   fois à la sortie PNG au lieu d'une fois par match.
2. **Inflate ensure-32** : 32 bits garantis avant le symbole ;
   batch jusqu'à 4 littéraux sans re-contrôle ; un match complet
   (extra ≤ 5 + dist ≤ 10 + extra ≤ 13 = 28 bits) sans re-contrôle ;
   tables base|extra combinées, `BZHI` (BMI2 Haswell) pour les
   extra bits ; chemin EOF prudent inchangé en repli.
3. **Codes > 10 bits canoniques en registres** (`PngHuffLongReg`) :
   reverse15 par table `pngRev8`, boucle len 11–15 sur
   `first_code`/`first_index` stockés par `HuffBuild` dans l'ex-zone
   `codes` jamais relue (@768/@832).
4. **Budget symboles supprimé, prouvé redondant** : chaque
   lit/match avance la sortie bornée par la taille brute exacte,
   EOB compté par bloc borné ; symboles ≤ brut + blocs + 1 <
   budget brut + blocs + 4096 ; détail 32 inatteignable par cette
   voie, sémantique inchangée. Budgets blocs/récupération/central
   inchangés.
5. **Défiltrate spéculatif par bloc de 4 px** (bpp 3/4, filtres
   Sub et Paeth) : `recon_spec` = somme préfixe Sub du bloc + a0 ;
   Sub exact sans vérification ; Paeth vérifié en vectoriel lanes
   word (`pa≤pb` et `pa≤pc` pour chaque octet, forme da/db) ;
   échec = repli boucle par pixel existante sur ces 4 px.
   Average/Up/None inchangés (Up déjà AVX2 32 o).

## Résultats A/B entrelacés (médianes, 31 reps, thumb 160)

| cas | avant | après | ratio |
|---|---:|---:|---:|
| photo RGB 800×600 | 13,30 ms | 11,88 ms | 0,89 |
| photo RGB 1000×707 | 18,71 ms | 16,35 ms | 0,87 |
| photo RGB 1600×1063 | 42,49 ms | 36,53 ms | 0,86 |
| photo RGB 1920×1080 | 47,37 ms | 39,04 ms | 0,82 |
| photo RGBA 1920×1080 | 54,21 ms | 36,98 ms | 0,68 |
| photo RGB 4032×3024 | 276,6 ms | 236,3 ms | 0,85 |
| photo RGB 1920×1080 niveau 1 | 43,22 ms | 34,93 ms | 0,81 |
| écran RGB 1920×1080 | 9,73 ms | 3,04 ms | 0,31 |
| écran RGBA 1600×1063 | 10,95 ms | 2,24 ms | 0,21 |

Filtres forcés 1920×1080 RGB : None 0,75, Sub 0,90, Up 0,74,
Average 0,80, Paeth 0,81 ; RGBA Paeth 0,65. Inflate seul
1920×1080 RGB : 23,1 → 16,1 ms. Sortie **bit-identique** partout.

Projection log Jerome (ratios VM, à confirmer sur i5-4590) :
52–124 ms/thread photo RGB → ~43–108 ms ; si le débit agrégé
32–77 vignettes/s est borné par le PNG photo, ~39–94/s.

## Exactitude vérifiée

- Corpus existants `tests/png/corpus` + `corpus_captures` +
  `corpus_captures_v30` + corpus généré + filtres forcés :
  **165/165** rc/détail/dims/hash BGRA identiques avant/après.
- Fuzz mutations (flips, troncatures, octets aléatoires, graine
  fixe) : **600/600** identiques, aucun blocage.
- Page de garde : buffers out/work exacts collés à `PROT_NONE`,
  6 cas photo/écran/filtres forcés, rc=1 sans faute (overshoot
  de copie contenu dans l'allocation brute).
- Assemblage win64 du `main.asm` actuel + patch : OK
  (warnings préexistants seulement).

## Intégration

```bat
patch -p1 < png-perf-v43.patch
build.bat
```

Aucun nouvel include, aucun changement d'API, de layout work
(hors ex-zone `codes` de la table Huffman PNG) ni de sémantique
de détail. Instructions utilisées : AVX2, `BZHI` (BMI2) — Haswell
OK, à confirmer par le log de Jerome sur son dossier PNG
(1000×707 / 1600×1063 / 1920×1080, temps par fichier et vignettes
identiques).

## Limites / pistes restantes

- Paeth RGB reste le poste dominant (~22 ms sur 39 en 1920×1080) :
  le spéculatif gagne surtout en RGBA/écran sur cette VM ; un
  bloc de 8 px ou un avancement variable au premier octet
  non-a (Jacobi) est la suite logique si Jerome confirme le gain.
- Conversion (1 %) et resize (< 1 %) : rien à gagner, non touchés.
- Mesures VM partagée throttlée : ratios A/B entrelacés fiables,
  valeurs absolues à re-mesurer sur le i5-4590.
