# PSP v50 — échec raison 3, detail 2347 (43 | 9<<8), diag1 = 5

> **Intégré en v53** (2026-12-25) dans le principal : `psp.inc`,
> `tests/test_psp_v41.py`, `tests/test_psp_reel.py`, `preuves-psp/`,
> cache rendu 49, log `navigateur-v53.log`. Le texte ci-dessous est
> le rapport d'origine de la copie isolée (base v50).


Copie isolée `navigateur-vignettes-psp-fix` (base v50 copiée le
2026-12-25, version inchangée, aucun push). Projet principal non touché
— il est passé en v51 pendant ce travail (autres agents), le diff
ci-dessous est calculé contre son `psp.inc` actuel, inchangé par eux.

## Diagnostic

Fichiers réels fournis : `1268799536308.psp` (2000x1454, 2 136 205 o)
et `1268806894009.psp` (1680x1050, 405 224 o). Reproduit au harnais
avant correction, à l'identique du log : rc=0, detail=2347,
diag0=1, diag1=5 (couche + JPEG composite, pas de miniature).

Structure réelle (les deux) : PSP **version 4.0**, 24 bits,
compression 1 (RLE), **planeCount = 1**, 1 couche raster visible
plein cadre « Arrière-plan », banque composite avec seulement
attributs + miniature JPEG (200x145 / 200x125), 3 canaux couche.

Chaîne d'échec, trois bugs empilés :

1. **planeCount** : `PspClassify` exigeait plans=3 pour du 24 bits.
   Le réel écrit plans=1 → échec contexte 10 (43|10<<8). Le corpus
   v41 (chat.psp, 8 bits gris LZ77) ne prouvait rien sur le RVB.
2. **Type de canal** : ce n'est pas un DWORD mais deux WORD —
   bitmap (bas : 0/5 image, 1 transparence, 2 utilisateur,
   3 sélection, 4 alpha) et canal (haut : 0 composite, 1=R, 2=V,
   3=B, 4=A). Réel : (0,1) R, (0,2) V, (0,3) B, lus par le code
   comme 65536/131072/196608, donc aucun canal reconnu (contexte 6)
   même après correction du bug 1. Chat : (0,0) gris, (1,0)
   transparence, miniature (5,0) — cohérent.
3. **Masquage diagnostic** : couche exacte essayée d'abord (échec
   10), miniature absente, miniature JPEG refusée pour dimensions
   différentes avec contexte 9 posé en dernier → detail final 2347,
   la vraie cause (10) invisible dans le log.

Bug latent trouvé au passage, indépendant :

4. **Descripteurs de canaux** : `PspDescPtr` additionnait index*48
   à rbp-936 au lieu de soustraire. Descripteur i prévu à
   rbp-(936+i*48), sous les locaux ; en réalité desc2 écrasait
   L_TMP7, desc3 L_TMP0..5 (mode RLE), desc4-6 L_CUR*. Les 3 canaux
   réels passaient par chance ; 7 canaux échouaient en contexte 10,
   RVBA RLE aurait corrompu le plan alpha. Corrigé (soustraction),
   prouvé par les tests 7 canaux et RVBA RLE exact.

## Correction (100 % ASM Haswell, aucune librairie, `psp.inc` seul)

- planeCount=1 accepté pour 24/32/48/64 bits (en plus de 3/4) ;
  la classification se fait sur les canaux, plus sur planeCount
  (seuil plans répétés et plafond de plans déduits de la profondeur).
- Nouveau mode « typed réel » dans `PspClassify` : présence R/V/B
  (bitmap 0/5, canal haut 1/2/3) exigée, alpha canal 4 en plan,
  masques bitmap 1/4 → alpha, 2 → masque utilisateur (appliqué à
  l'alpha après la transparence, comportement v41 conservé),
  3 → ignoré, doublon de plan : premier gagne.
- Replis v41 conservés sans interférer avec le réel (plans=1) :
  types DWORD 0,1,2(,3) seulement si plans>=3 (sinon entrelacé +
  transparence + utilisateur serait lu comme plans), plans répétés
  type 0 = B,V,R, canal unique 24/32 = entrelacé BGR/BGRA.
- RLE : forme réelle **compte exact** (contrôle >=128 : répétition
  contrôle&127 ; <128 : littéral contrôle octets) essayée en
  premier, replis compte+1 et PackBits gardés, toujours à
  consommation exacte. Sur les 6 canaux réels : sortie pleine,
  source consommée à l'octet près.
- En-tête canaux : compte canaux = second WORD (1 bitmap / 3 canaux
  sur le réel, 2/2 sur chat), premier WORD ignoré comme avant.
- **Miniature JPEG en dernier recours** : si toutes les routes
  échouent (hors budget/outCap/workCap), la miniature JPEG composite
  à dimensions différentes est décodée telle quelle (srcW/H = image,
  outW/H = miniature, detail route 3) au lieu d'un placeholder.
  Le refus pour dimensions n'est plus un échec contexte 9 mais un
  report ; le premier échec couche/miniature est mémorisé et restauré
  si tout échoue (plus de masquage). diag0/diag1 PSP restaurés après
  délégation JPEG (le décodeur JPEG les écrase).

## Preuves

Référence Python indépendante (`tests/test_psp_reel.py`, parseur +
RLE exact écrits depuis les octets) contre harnais ASM ELF, mêmes
sources que le binaire Windows :

- 1268799536308.psp : rc=1, detail=299 (route couche), 2000x1454,
  diag0=1, diag1=5, BGRA **octet à octet identique** à la référence,
  sha256 `6a4189a0a9e67769a9480120613afe06f197f3ac541c59d4a80b30ffb9ae9168`.
  Réduction boîte du rendu à 200x145 vs miniature JPEG embarquée
  (PIL) : MAE **1,893** ; meilleure permutation/flip suivante 3,619,
  flips 28–35. Ordre R,V,B et haut→bas prouvés.
- 1268806894009.psp : rc=1, detail=299, 1680x1050, diag 1/5, BGRA
  exact, sha256
  `d060bda778259767fdf72b5eee59f04b0b741d620f27fe13d19e0080a29eb2c0`.
  MAE vs miniature 200x125 : **0,782**, suivante 1,216.
- Visuel : planches `preuves-psp/*-asm-vs-thumb.png` (rendu ASM |
  miniature embarquée agrandie ; dessous miniature | rendu réduit),
  regardées : couleurs et composition concordent. `*-asm-800.png`.
- chat.psp inchangé : rc=1, detail=299, sha256 pixels
  `90d8229892a2…` identique avant/après.
- Temps harnais processus complet : ~0,12 s (2000x1454, écriture
  11,6 Mio incluse), ~0,07 s (1680x1050).

Suites (toutes dans la copie isolée) :

- `NAV_CORPUS=~/workspace/user/files python3 tests/test_psp_v41.py` :
  **62 contrôles, 0 échec**, fuzz guard 707 cas inclus. Nouveaux cas :
  RVB réel plans=1 canaux hauts RLE exact, + masques bitmap 1/2/3 +
  doublon R (7 canaux), RVBA32 plans=1 canaux hauts LZ77 et RLE,
  48/64 plans=1, entrelacé+masques plans=1 non confondu, plans
  répétés B,V,R plans=1, couche cassée → miniature JPEG 6x4 dernier
  recours (src 13x7, out 6x4, diag 1/5), miniature JPEG illisible →
  detail couche restauré (1835, pas 2347). Fuzz synthétique encodage
  réel ajouté (troncatures + 160 mutations) dans les 707 cas.
- `python3 tests/test_psp_reel.py` : **0 échec**, fuzz guard
  **128 cas par fichier réel** (troncatures, 90 mutations graine
  fixe, longueurs de blocs falsifiées), pages PROT_NONE entrée/
  sortie/work collées à la garde.
- `nasm -f win64 main.asm` (copie v50) : assemble, objet 804 927 o.
  6 warnings `number-overflow` préexistants dans main.asm
  (CreateFileA, lignes 12083/12252), sans rapport avec PSP.
  Pas de lien GoLink ni d'exécution Windows ici : à valider par
  Jerome sur son PC avec les 11 PSP.

## Fichiers modifiés (copie isolée uniquement)

- `psp.inc` : +248 / -62 lignes (en-tête format réel, route JPEG
  dernier recours + détail mémorisé, descripteurs, classification,
  RLE exact d'abord, diag restaurés).
- `tests/test_psp_v41.py` : +168 / -6 (cas réels synthétiques,
  fuzz encodage réel, en-tête canaux 1/N, limites mises à jour).
- `tests/test_psp_reel.py` : nouveau, 228 lignes (preuve fichiers
  réels, visuels, fuzz réel ; fichiers absents = sortie 2 explicite).
- `preuves-psp/*.png` : 4 planches/rendus.
- `RAPPORT-PSP-V50.md` : ce rapport.
- Aucun autre fichier touché, version toujours v50 dans la copie,
  aucun push GitHub.

## Limites / à décider à l'intégration

- Seuls 2 des 11 PSP ont été fournis ; les 9 autres sont supposés de
  même structure (même échec, même detail/diag). Si l'un diffère
  (multi-couches, 32 bits, vecteur), la miniature JPEG dernier
  recours donne au moins une vignette au lieu d'un placeholder —
  changement de comportement à valider par Jerome (outW/H =
  miniature, detail route 3, srcW/H = image).
- Non prouvés par un fichier réel : alpha en canal haut 4, 48/64
  bits, entrelacé BGR/BGRA, plans répétés B,V,R, miniature composite
  RVB (type 9). Code + synthétiques seulement, comme avant.
- Intégration dans le principal (v51 en cours par d'autres agents) :
  appliquer le diff `psp.inc` + tests, bump de version/cache rendu
  à décider par l'agent principal (les pixels PSP changent :
  placeholder → image, le cache doit être invalidé).
