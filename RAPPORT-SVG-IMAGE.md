# Rapport correctif SVG images embarquées (2026-12-25, copie isolée)

> **Intégré en v53** (2026-12-25) dans le principal : `svg.inc`,
> `tests/svg/` (harnais, corpus 125 cas, preuves-appart), cache
> rendu 49, log `navigateur-v53.log`. Le texte ci-dessous est le
> rapport d'origine de la copie isolée.


Travail fait uniquement dans `navigateur-vignettes-svg-fix/`
(principal non touché, rien poussé, aucune version bumpée).
`svg.inc` du principal était inchangé au moment du rapport
(sha256 `1100128c…`, 15 550 lignes) : intégration = remplacer
`svg.inc` (17 368 lignes) + fichiers `tests/svg/` ci-dessous,
puis bump version + cache rendu par l'intégrateur (les pixels SVG
changent : appart_t passe de placeholder à rendu réel).

## Diagnostic

- `appart_t.svg` (535 081 o, SweetHome3D, 747×885) : 286 `<g>`,
  84 `<image>` toutes `data:image/PNG;base64` (75 icônes 128×128
  répétées, textures de sol clippées aux pièces), 63 `<path>`,
  222 transforms `matrix(...)`, 9 clipPath rectangles. Avant :
  rc=4 detail=7 (`<image>` non supporté) = placeholder raison 7.
- Log v50 « Console raison7 detail10 » : script/animation/
  foreignObject/switch faisaient échouer tout le fichier.
- « test.svg 1,27 Mo budget33 » : contenu non fourni ; trous de
  charge budget identifiés et fermés (passes plein-canvas du
  masque clip non chargées, décodages d'images répétées).

## Correctifs (svg.inc uniquement, 100 % maison, aucune librairie)

1. `<image>` data: URI base64/percent, PNG/JPEG/GIF via les
   décodeurs maison de `decoders.inc` (déjà inclus avant
   `svg.inc` dans `main.asm`, aucun changement d'ordre).
   x/y/width/height unités et %, absent = intrinsèque/ratio,
   preserveAspectRatio meet/slice/none + alignements, transforms
   quelconques par inverse par pixel, couverture bords 4×4,
   clip/filter/opacity/visibility comme une forme, mip box 2×2
   prémultiplié en place jusqu'à échelle device ≥ 0,5 puis
   bilinéaire prémultiplié, `image-rendering:
   pixelated/optimizeSpeed/crisp-edges` = plus proche voisin,
   cache 1 entrée (href exact + niveau mip + thumb JPEG).
   Externe, format inconnu (WebP), corrompu, data > 6 Mio,
   > 4 Mpx ou work décodeur > 18 Mio : rc=4 detail=7 comme avant.
2. Régions image +40 Mio dans `workNeeded` seulement si
   « image » apparaît dans le fichier : un grow par thread,
   inchangé pour les SVG sans image (+1 088 o de slots).
3. Rendu statique comme librsvg : script/animation/
   foreignObject ignorés, switch = premier enfant. Detail 10
   n'est plus émis.
4. Budget dur (detail 33) chargé proportionnellement pour
   masque clip plein-canvas, memcmp cache, base64/percent,
   pixels décodés, composite ; budget/deadline partagés
   transmis au décodeur embarqué et relus dans tous les cas.
5. Balayage balises et valeurs quotées SWAR 8 octets borné au
   buffer ; fill/zero/AND du masque clip en qword.

## Preuves (harnais Linux, même svg.inc, CPU partagé throttlé)

- appart_t : rc=1 detail=0 regsOk=1 ; 216×256 à thumb 256,
  workNeeded 53 164 992. MAE vs librsvg : 3,552/255 à 256
  (frac diff>32 3,56 %, max 133), 3,897 à 160, 7,025 à 64,
  3,070 à 512, 2,422 à 1024. Géométrie/couleurs identiques
  (planches `tests/svg/preuves-appart/`), écart = filtrage des
  textures/icônes fortement réduites. Seuil mip 0,5 meilleur
  que 1,0 et 0,25 mesurés à 256.
- Temps CPU/render en boucle : ~25 ms thumb 64, ~33 ms 256,
  ~133 ms 1024. Librsvg mêmes conditions : ~47/58/192 ms.
- Corpus 125 cas (`gen_corpus.py` régénéré : image_png/par/
  slice/alpha/transform+clip/repeat/no_wh/w_only/jpeg/gif/
  pixelated/invalide/inconnu, script/animate/switch/foreign) :
  `test_svg.py` tout passe (59 comparés à la référence Python,
  pire MAE 0,647 inchangée, fuzz intégré 600 cas 0 crash).
- `test_fx_librsvg.py` tout passe (image/switch/script/foreign/
  animate + gradient/clip/filter + appart_t 64/160/256).
- Fuzz agressif guard (overflow/underflow, capacités exactes,
  pile 1 Mio) : 3 889 cas, 0 crash, 1 timeout `etoile_30000`
  préexistant (temps CPU identique avant/après, throttling).
  Cas ciblés image/switch/script 35 + mutations/troncations
  appart_t 68 : 0 échec. 200 images distinctes bruitées
  (13 Mo) : rc=1 en ~213 ms CPU ; clip massif ×2000 : detail 3
  propre ; cas type Console (script+switch) : rc=1.
- Bugs trouvés et corrigés pendant le développement : canaux
  float écrasant l'indice y1 (segfault path+image), matrice
  copiée en adresses croissantes vs locaux décroissants, rect
  contenu écrasé par la struct Fx, ROOTSLOTS+1040 chevauchant
  TEXTX (TEXT* déplacés), magic GIF faux.

## Limites restantes

- Image externe (http/fichier) et WebP embarqué : detail 7.
- Image > 4 Mpx décodés : detail 7 (décodeur PNG pleine
  résolution, pas de décodage réduit).
- Certains petits JPEG échouent dans le décodeur JPEG maison
  préexistant (vérifié hors SVG) → detail 7 propre, pas de crash.
- Width seul sans height : ratio conservé (navigateurs),
  librsvg donne la hauteur intrinsèque ; divergence assumée.
- À prouver sur le PC de Jerome : build Windows par
  l'intégrateur (version suivante), log sur appart_t.svg et
  Console/test.svg réels, temps sur son CPU.

## Fichiers modifiés dans la copie isolée

- `svg.inc` (seul fichier de production)
- `tests/svg/harness.asm`, `harness_guard.asm` (incluent
  decoders+jpeg-perf avant svg.inc, workbuf 96 Mio)
- `tests/svg/gen_corpus.py`, `corpus/` (125 cas, manifest)
- `tests/svg/test_fx_librsvg.py`, `fuzz_svg.py`,
  `README-tests.md`, `preuves-appart/` (3 planches)
- `RAPPORT-SVG-IMAGE.md` (ce fichier)
