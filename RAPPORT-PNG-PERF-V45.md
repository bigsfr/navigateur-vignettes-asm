# PNG perf v45 — grandes images type ComfyUI (decoders.inc seul)

Contexte : log v44, `H:\output_sd\comfyui10`, 139 vignettes en
20921 ms (6/s, 4 workers), premier fichier **4096×4096** (16,7 Mpx),
585 ms/PNG/thread en moyenne. `decoders.inc` modifié en place
(sauvegarde `decoders-v44.inc.bak`, patch `png-perf-v45.patch`),
aucun bump de version, `main.asm` non touché (chantier capture
parallèle), assemblage `nasm -f win64 main.asm` vérifié (warnings
préexistants de main.asm seulement).

## Profilage mesuré (avant, VM partagée AMD EPYC, A/B entrelacés)

Corpus généré type ComfyUI : PIL save par défaut (comme ComfyUI
SaveImage), RGB/RGBA 1024×1024 à 4096×4096, 1920×1080, 4032×3024,
variantes grainées et lisses (type SD), filtres forcés 0–4.

Constat clé : **PIL ne choisit pas Paeth comme libpng** — surtout
Up/Sub sur images grainées, Paeth dominant seulement sur images
lisses 1920. Le profil v43 (Paeth 49 %) ne s'applique pas au cas
ComfyUI. Ablations 1920×1080 RGB PIL (37,1 ms) :

| phase | part |
|---|---:|
| inflate symboles | ~88 % (32,8 ms) |
| défiltrate + conversion | ~12 % |
| conversion BGRA seule | ~1,5 % |
| copie de matchs | ~0 % (matchs 1 %, len moy 6,1) |

Statistiques deflate PIL : codes litlen **2–5 bits dominants**
(moyenne ~4,3 bits/symbole grainé, ~3,6 lisse), ~1 symbole/px,
blocs zlib de 32767 symboles (16383 si matchs fréquents),
matchs 0,3–1 % grainé, 33 % lisse (len moy 6,6, dist grandes).
Filtres forcés 1920 RGB : None 37,6 ms, Up 41,1, Average 43,2,
Sub 49,6, Paeth 67,0 (défiltrate Paeth ~27,7 ms, spéculatif v43
**plus lent** que par-pixel sur corpus grainé : pred=a 51 %/octet,
bloc 4 px tout-a 0,2 %).

## Changements (decoders.inc uniquement, sortie bit-identique)

1. **Inflate multi-symbole 10 bits** : table de 1024 entrées qword
   construite par bloc dynamique dans la zone work libre
   @16384 (8 Kio, aucun changement d'API/layout/workNeeded).
   Entrée = bytes prêts à stocker (≤3 littéraux) + total bits +
   count + match optionnel (longueur incluse, extra bits inclus).
   ~2,1 littéraux/entrée mesurés. Consommation déroulée ×4,
   ensure-40 bits (refill 24 bits quand bitcnt 33–39), repli
   symbole unique existant pour code long/EOB/match sans extra
   tenant. Activation seulement si brut ≥ 256 Kio, code Huffman
   **complet** (Kraft = 32768, sinon index décalé ≠ peek réel sur
   codes invalides — écart fuzz prouvé puis corrigé) et longueur
   moyenne pondérée Kraft ≤ 6 bits (filtre None E≈7,6 : multi
   perdant 1,21×, désactivé par ce critère, ratio 1,00).
   Tailles évaluées : B=11/12 construction trop chère (0,79/0,96
   photo), B=13 paresseux plus lent que l'existant (construction
   ~5885 entrées/bloc). Charge budget central/bloc 16384→32768
   quand multi possible.
2. **Paeth/Sub Jacobi + adaptatif** : sur échec de vérification
   spéculative 4 px, commit des k pixels avant le premier octet
   en échec (tzcnt du masque), 1 pixel exact, reprise spéculative
   (avant : 4 pixels exacts). Échecs k=0 répétés (×3) : 32 pixels
   par-pixel puis re-essai. a0 extrait du registre (vpextrd) au
   lieu d'un load après store. Vérification `vpminsw`+`vpcmpgtw`
   au lieu de 2 cmp+or.
3. `PngRefillReg` durci pour wanted>32 (shift>32 perdrait des bits).

Pistes évaluées et **non retenues, par mesure** : fusion
défiltrate+conversion+downscale vignette (conversion ~1,5–3 %,
risque d'API outW/outH pour un gain borné à ce poste) ;
parallélisme intra-image (aucun appel OS dans decoders.inc, et
4 workers saturent déjà les cœurs : gain de latence, pas de
débit) ; Paeth 8 px (vérification amortie moins bien que Jacobi
au vu des longueurs de runs mesurées) ; table multi 11–13 bits
(construction dominante).

## Résultats A/B entrelacés même processus (médianes, 15 reps)

| cas | avant | après | ratio |
|---|---:|---:|---:|
| ComfyUI 1024×1024 RGB | 18,7 ms | 13,2 ms | 0,70 |
| ComfyUI 1024×1024 RGBA | 23,3 ms | 16,3 ms | 0,70 |
| ComfyUI 1440×1024 RGB | 28,8 ms | 21,2 ms | 0,73 |
| photo 1920×1080 RGB | 37,1 ms | 25,1 ms | 0,68 |
| photo 1920×1080 RGBA | 46,4 ms | 33,7 ms | 0,73 |
| lisse 1920×1080 RGB (Paeth) | 52,4 ms | 43,7 ms | 0,83 |
| lisse 1024×1024 RGBA | 27,4 ms | 23,2 ms | 0,84 |
| filtre None 1920 RGB | 37,4 ms | 37,4 ms | 1,00 |
| filtre Sub 1920 RGB | 49,7 ms | 37,7 ms | 0,76 |
| filtre Up 1920 RGB | 41,1 ms | 33,4 ms | 0,81 |
| filtre Average 1920 RGB | 43,7 ms | 38,5 ms | 0,88 |
| filtre Paeth 1920 RGB | 66,7 ms | 56,7 ms | 0,85 |
| ComfyUI 4096×4096 RGB | 287 ms | 189 ms | 0,66 |
| lisse 4096×4096 RGB | 259 ms | 190 ms | 0,73 |
| photo 4032×3024 RGB | 207 ms | 137 ms | 0,66 |

Projection log Jerome (ratios VM, à confirmer sur i5-4590) :
585 ms/PNG/thread → ~390–430 ms sur les 4096, débit agrégé
6/s → ~8,5–9/s si borné par le décodage PNG. Le reste du temps
est l'inflate séquentiel de 50 Mio bruts par image 4096 : aucun
gain d'ordre de grandeur sans changer la sémantique (échantillonnage
vignette non bit-identique, écarté).

## Exactitude vérifiée

- Corpus existants `tests/png/corpus` + `corpus_captures` +
  `corpus_captures_v30` : **134/134** rc/détail/dims/workNeeded/
  hash BGRA identiques avant/après (buffers empoisonnés 0xA5/0x5A).
- Corpus généré (16 cas ci-dessus) : **16/16** identiques.
- Fuzz mutations (flips/troncatures/bit-flips, graine fixe,
  bases grandes + corpus) : **600/600** identiques, aucun blocage
  (1 écart initial détail 12/13 sur code Huffman invalide,
  corrigé par le garde Kraft, re-vérifié 600/600).
- Page de garde : entrée, sortie et work exacts collés à
  `PROT_NONE` (1920 RGB, 1024 RGBA lisse, Paeth forcé, 4096 RGB),
  rc=1 sans faute (overshoot multi gardé par rbx+16≤fin brute).
- Assemblage win64 du `main.asm` actuel + nouveau decoders.inc : OK.

## Limites honnêtes

- VM partagée throttlée (1,5 CPU) : ratios A/B entrelacés fiables,
  valeurs absolues et port5 Haswell non représentés ; à confirmer
  par le log de Jerome sur `comfyui10` (ms/PNG et vignettes
  identiques). Instructions nouvelles : tzcnt, vpminsw, vpextrd —
  Haswell OK.
- Images < 256 Kio bruts : multi désactivé, chemin inchangé sauf
  Jacobi/adaptatif Paeth-Sub.
- Blocs à codes longs (E>6, ex. filtre None, photo brute) : multi
  désactivé par bloc, ratio ~1,00 mesuré.
- PNG à flush par ligne (blocs ~2561 symboles, E≈6,3 mesuré) :
  multi désactivé par le critère E≤6, pas de régression.
