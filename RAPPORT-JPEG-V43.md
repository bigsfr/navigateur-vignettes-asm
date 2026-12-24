# JPEG baseline v43 — profilage et prototype multi-symbole (isolé /tmp)

Projet `~/workspace/your_files/navigateur-vignettes-asm` **non modifié**
(md5 decoders.inc inchangé). Tout est dans `/tmp/jpeg-v43` :

- `jpeg-perf-v43.patch` (286 lignes) : `decoders.inc` (1 define),
  `jpeg-perf-v42.inc` (boucle tail + cache scan), `main.asm` (1 include),
  nouveau `jpeg-perf-v43.inc` (builder). S'applique proprement sur v42,
  assemblage `nasm -f win64 main.asm` vérifié sur copie patchée.
- `proto/` copies patchées, `avant/` copies v42, `corpus/` Pillow,
  `gen_corpus.py`, `sim.py` (simulateur entropie), `bench.c`/`one.c`
  (A/B entrelacé même processus), `build.sh`, `apply_proto.py`,
  `test_exact.py`, `psnr_aggr.py`, `bench_final.txt`.

## Profilage baseline grandes photos (avant, thumb 160)

Corpus Pillow photo (bruit multi-octaves + formes), 1024→6000 px,
q75–98, 4:2:0/4:2:2/4:4:4/gris, tables standard et `optimize=True`,
restart. Simulateur d'entropie exact (parse DHT/SOS, décode les symboles) :

| cas | blocs | AC/bloc | bits/sym | code moy | slow >10 bits | tail |
|---|---:|---:|---:|---:|---:|---:|
| 4032×3024 q95 4:2:0 dénom 8 | 285 768 | 10,5 | 5,81 | 3,69 | 0,72 % | 100 % AC |
| 2048×1536 q90 4:2:0 dénom 8 | 73 728 | 7,6 | 5,34 | 3,54 | 1,03 % | 100 % |
| 2048×1536 q98 4:4:4 dénom 8 | 147 456 | 10,7 | 5,93 | 3,72 | 0,93 % | 100 % |
| 1024×768 q90 dénom 4 | 18 432 | 11,2 | 5,52 | 3,59 | 0,99 % | 72,6 % |

- Ablation (scan seul, sans conversion couleur) : couleur = 1–2 % du
  temps en dénom 8/4. L'entropie + IDCT inline domine, comme en v42.
- Refill ENSURE32 : ~0,18/symbole (1 tous les ~5,5 symboles). Un refill
  64 bits ne peut gagner que quelques % au mieux, avec risque
  marqueur/pad : **non fait**, analyse seulement.
- Symboles courts : 01/02/03/04/00/11 = ~75 % des AC. Un lookahead
  12 bits contient donc souvent 2–3 symboles complets (code+valeur).
  Simulation greedy multi-symbole dans la tail : L11 −41 à −48 %
  d'itérations, **L12 −44 à −53 % (1,8–2,1 sym/lookup)**, L13 −47 à
  −55 %, L16 −57 à −64 % (table 128 Kio, écartée).

## Prototype v43 : table multi-symbole 12 bits (tail uniquement)

- Par table AC : 4096 entrées u16 indexées par les 12 prochains bits,
  construites au début du scan baseline depuis le lookahead 10 bits
  existant (builder ASM `JpegBuildMulti43`, 0,068 ms/table mesuré).
  Entrée : bits 0–4 = bits à consommer (≤25, garanti ENSURE32),
  bits 5–10 = dk total, bits 11–12 = statut (1 continuer, 2 EOB),
  0 = repli v42 symbole par symbole.
- Gate : baseline, dénominateur ≥4, ≥512 MCU. Sinon pointeur 0 et
  boucle v42 inchangée (boucles tail séparées : aucun test par symbole,
  dénom 2 revenu à ~1,00 après un premier essai à 1,02).
- Stockage work+45056, 4 slots × 8 Kio (index table AC), pointeur en
  `comp+152` (libre) ; `JPG_PLANES` 65536→81920, workNeeded +16 Kio.
- Exactitude par construction : séquence arrêtée à EOB/ZRL ; entrée
  prise seulement si k+dk≤64, sinon repli sans bit consommé.
  **Cas limite trouvé au harnais** : k+dk=64 avec EOB en fin de séquence
  replie aussi, car v42 termine le bloc à k=64 sans consommer l'EOB
  (bits du DC suivant) — premier bloc fautif isolé par bisection
  (bloc 4088, Y 83,20 sur 1024×768), corrigé, puis hash identique.

## Mesures A/B entrelacées (VM AMD EPYC partagée, médianes, build inclus)

Thumb 160, ratio après/avant (hash BGRA identique partout) :

| cas | avant | après | ratio |
|---|---:|---:|---:|
| 1024×768 q90 dénom 4 | 3,55 ms | 2,89 ms | 0,82 |
| 1280×960 q90 dénom 8 | 4,05 | 2,81 | 0,69 |
| 2048×1536 q75/q90/q90-opt 4:2:0 | 5,80/7,80/7,44 | 3,94/5,43/5,06 | 0,68/0,70/0,68 |
| 2048×1536 q90 4:2:2, q98 4:4:4 | 9,56 / 19,55 | 6,76 / 13,37 | 0,71 / 0,68 |
| 3000×2000 q92 | 15,27 | 10,21 | 0,67 |
| 4032×3024 q85/q95/q95-opt/q95-rst | 25,7/37,1/36,3/37,3 | 16,0/24,7/23,8/24,9 | 0,62/0,67/0,65/0,67 |
| 6000×4000 q90 | 42,9 | 28,2 | 0,66 |
| gris 4032×3024 q95 | 22,7 | 14,1 | 0,62 |
| 640×480 q90 dénom 4 | 1,52 | 1,27 | 0,84 |

Thumb 320 : 4032 q95 0,65 (dénom 8), 2048 q90 0,83 (dénom 4),
1024 q90 1,01 (dénom 2, gate fermée, bruit). Dénom 1 : ~0,99.
Petits fichiers sous gate (320×240) : 1,00.
Variantes L11/L13 mesurées : dans le bruit de L12 (L13 mieux sur
4032 : 0,65, pire sur 1024 : 0,85, builder ×2, table 16 Kio) ;
L12 gardé pour le L1 Haswell (8 Kio/table, Y+chroma chauds).

Projection log Jerome : JPEG 154–213 vignettes/s agrégé (4 threads)
→ baseline grandes photos ×~1,45 en débit si le mix est dominé par
dénom 8 ; à confirmer sur i5-4590 (ratios A/B fiables, absolus non).

## Exactitude vérifiée

- Corpus projet existant `tests/jpeg/corpus{,_v30}` : 150/150
  (rc/détail/hash, thumb 160/320/4096).
- Corpus v43 baseline : 51/51 (thumb 160/320/640) ; progressif
  (non-régression, gate baseline) : 4/4.
- Fuzz mutations : 600/600 ; troncatures restart/gris/4:4:4 : 545/545.
- Builder ASM comparé entrée par entrée au builder Python (AC0
  standard : 4096/4096) et table en situation réelle identique.
- Sortie **bit-identique** partout où le multi est actif.

## Dénominateur agressif borné : mesuré, non recommandé par défaut

Règle testée : dénominateur ×2 si sortie ≥0,75×thumb. Temps proto
×0,59–0,70, mais PSNR (upscale bilinéaire vs référence Pillow pleine
résolution au thumb) −8 dB environ : 1024 thumb160 36,9→28,2 dB
(MAE 2,18→6,04), 2048 thumb320 38,4→30,1, 4032 thumb640 40,5→32,7 ;
upscale nearest (affichage actuel) encore plus bas. Avec v43, le gain
ne justifie pas la perte : option « aperçu rapide » explicite seulement.

## Skip : rien de sûr à ajouter

- Chroma : impossible de sauter ses bits sans décoder l'entropie
  (c'est la tail, déjà multi) ; la supprimer = vignette grise.
- Restart fin (1 MCU) : on pourrait sauter l'AC par recherche de
  marqueur après les DC, mais les photos appareil ont restart 0 ou
  large ; niche, non prototypé.
- EXIF déjà utilisé ; parallélisme fichiers déjà 4 threads.

## Risques d'intégration

1. `workNeeded` +16 Kio (plans décalés) : mécanisme rc=3 de croissance
   du work buffer à vérifier sur le PC ; harnais à work fixe petit ?
2. Tout harnais incluant `decoders.inc`+`jpeg-perf-v42.inc` doit aussi
   inclure `jpeg-perf-v43.inc` après (symbole `JpegBuildMulti43`,
   `JPG_MULTI` défini dans decoders.inc patché).
3. `comp+152` : champ libre aujourd'hui (stride 160, dernier +144
   masque progressif) ; à documenter pour ne pas le réutiliser.
4. Gate ≥512 MCU / dénom ≥4 : seuils à valider sur le dossier photo
   de Jerome (log temps/fichier), surtout 640–1024 px dénom 4.
5. Haswell : aucune instruction nouvelle (shr/movzx/lea), table 8 Kio
   en L1/L2 ; builder ~0,07 ms/table sur EPYC, à re-mesurer i5-4590.
6. Budget/watchdog : inchangé (mêmes unités, builder hors budget,
   borné 4096×~4 symboles par table AC, max 4 tables).
