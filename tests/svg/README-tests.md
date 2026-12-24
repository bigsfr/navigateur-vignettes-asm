# Tests décodeur SVG (svg.inc)

Régénérer le corpus : `python3 gen_corpus.py` (81 cas dans `corpus/`,
manifest avec rc/detail attendus).
Vérifier : `python3 test_svg.py` — compile le harnais Linux (même
`svg.inc` que le binaire Windows, sentinelles registres préservés),
compare à la référence Python indépendante `ref_svg.py` (parse
xml.etree, stroke par union géométrique/distance, même grille
supersampling 4×4), capacités outCap/work, limites
anti-amplification, fuzz 600 mutations/troncations, bench.

Fuzz agressif : `python3 fuzz_svg.py [nb] [seed]` — harnais à pages
de garde `harness_guard.asm` (buffers in/out/work/info collés à des
pages PROT_NONE, modes overflow et underflow, capacités exactes
outW×outH×4 et workNeeded si rc=1, pile limitée à 1 Mio comme un
thread Windows, timeout 5 s/exécution). Cas ciblés (nombres extrêmes
1e308/NaN/Inf textuels, path 50 000 segments, transforms imbriqués,
use cycliques/exponentiels, viewBox dégénérés, stroke-width énorme,
polygones auto-intersectants massifs, entités XML, thumbs 1..1024),
mutations du corpus et génération structurée aléatoire. Échecs
sauvegardés dans `fuzz_crashes/`.

Tolérance AA documentée : diff moyenne ≤ 1,5/255 par canal et
≤ 2 % de pixels avec un canal diff > 32 (aplanissement courbes/
ellipses et contour de stroke ASM contre union géométrique Python).
Cas axes-alignés, composition source-over et aire du cercle vérifiés
exactement à part.

Résultat 2026-12-24 (après durcissement post-crash v29) : 81/81 cas
rc/detail conformes, 59 comparés à la référence (pire diff moyenne
0,647/255, pire fraction diff>32 0,0078, inchangés), fuzz intégré
600 cas 0 crash, registres préservés partout.
Fuzz agressif : 4 194 + 6 444 cas (deux graines) + 11 031 tronctions
à chaque offset du corpus = 21 669 cas, 0 crash, 0 timeout, 0 accès
hors garde. Avant correctifs, la même campagne trouvait 124 échecs :
modulo HSL en boucle (hsl(1e12,…) > 3 s), récursion url() (SIGSEGV
pile 1 Mio à 20 000 replis), use exponentiels sans budget
d'éléments (blocage), tri d'intersections quadratique (polygone
10 000 points 6,2 s, path stroke 50 000 points > 15 s).
Correctifs svg.inc : tri fusion O(n log n) (+ tampon dans work),
modulo HSL O(1), repli url() itératif, budget 100 000 éléments
rendus, comptabilité raster réelle (intersections ×24, plafond
250 M, detail 3 au-delà), Floor/Ceil bornés ±2^40 (NaN → −2^40),
bbox/intersections NaN ignorées, tableau hex8 déplacé (écrasait le
r15 sauvegardé).
workNeeded 100×50 = 7 916 608 octets (+2 097 152 de tampon de tri).
Bench (harnais inclus, CPU partagé, non comparable) : 200 formes
thumb 256 ≈ 4,37 ms/img, thumb 64 ≈ 1,37 ms/img.

## Gradient linéaire / clipPath / feGaussianBlur (2026-12-24)

Motivé par `~/workspace/user/files/TrixieForRil.svg` (Inkscape,
3500×3500) : 20 linearGradient (3 référencés, `userSpaceOnUse`, stops
et `gradientTransform` hérités par `href`), 23 clipPath (6 référencés,
rects et ellipses transformés), 1 filter `feGaussianBlur`
stdDeviation 420,885 + clip sur la même forme. Avant : rc=4 detail=6
(placeholder raison 7). Après : rc=1 à tous les thumbs testés.

Implémenté dans `svg.inc` : linearGradient fill/stroke
(objectBoundingBox/userSpaceOnUse, gradientTransform, spread
pad/reflect/repeat, stops, héritage href, repli couleur, sans stops =
none) ; clipPath forme/groupe/use/svg/symbol/racine (union enfants,
intersection imbriquée à l'échantillon 4×4, clip-rule, transform,
objectBoundingBox) ; filter feGaussianBlur chaîné (région,
filterUnits/primitiveUnits, héritage href, isolation + composition,
clip après filtre, transparent hors canvas). Références clip/filter
invalides ignorées, gradient invalide = repli ou detail 5 (vérifié
contre librsvg). Limites : pas de radialGradient/pattern/mask/
markers/texte/image/style/animation/dasharray ; autres primitives
de filtre, filtre imbriqué, clip/filter dans clipPath → detail 6 ;
flou = 3 boîtes séparables axe-alignées ; gradient dégénéré =
dernier stop (spec, librsvg diffère).

Corpus : 96 cas (15 nouveaux gradient/clip/filter, les 3 anciens
`gradient_unsupported`/`filter_unsupported`/`clip_unsupported`
devenus supportés ; `radial_unsupported`, `mask_unsupported`,
`filter_primitive_unsupported` gardent rc=4).
`python3 test_svg.py` : tout passe, 59 comparés à la référence
Python (pire diff moyenne 0,647/255, pire fraction >32 0,0078,
inchangés), workNeeded 100×50 = 9 259 520 octets (39 o/px +
~9,1 Mio fixes), bench 200 formes thumb 256 ≈ 3,6 ms/img.

Preuve vs librsvg : `python3 test_fx_librsvg.py` (ctypes
librsvg-2/cairo, sauté proprement si absent) compare les cas
gradient/clip/filter du corpus et TrixieForRil si présent.
Résultats 2026-12-24 : gradient/clip moyenne ≤ 0,59/255 ; flou
≤ 2,28 (noyau boîtes contre noyau librsvg ; filtre de groupe
3,61, librsvg y élargit le sigma, l'ASM suit la spec) ;
TrixieForRil thumb 256 : moyenne 0,931/255, 0,05 % de pixels
diff>32, max 55, ~65 ms harnais inclus ; thumb 160 : 1,080 ;
thumb 64 : 1,815.

Fuzz agressif avec cas ciblés gradient/clip/filter (href cycliques,
stops 255..1000, sigma/région/clip extrêmes 1e308/NaN, clip imbriqué
×20, filtre imbriqué, références absentes, thumbs 1..1024) :
2 928 + 3 228 cas (graines 12345 et 777), 0 échec, gardes
overflow/underflow, capacités exactes, pile 1 Mio.

## Texte / stroke-dasharray (2026-12-24, menu.svg)

Motivé par `~/workspace/user/files/menu.svg` (graphe de menus :
29 étiquettes `text`/`tspan` font-size 12.7998 text-anchor middle
en style inline, 20 `stroke-dasharray: 4` en style sur rect/line,
viewBox décalé, 52cm×31cm). Avant : rc=4 detail=4 (texte) à tous
les thumbs = placeholder. Après : rc=1 partout, workNeeded inchangé.

Implémenté dans `svg.inc` : texte `text`/`tspan`/`a` avec police
vectorielle embarquée Noto Sans Regular/Bold (SIL OFL 1.1, contours
aplatis quantifiés 256/em, table lecture seule générée par
`gen_font_table.py`, ASCII + Latin-1 + ponctuation usuelle, .notdef
sinon), entités XML + Latin-1 nommées, UTF-8, espaces collapsés,
x/y/dx/dy/rotate (par glyphe), text-anchor, font-size
unités/%/em/mots-clés, font-weight bold, font-style oblique
synthétique, dominant-baseline middle/hanging, fill/stroke/
gradient/clip/filter/use/transform comme les formes ;
stroke-dasharray/dashoffset (motif impair dupliqué, zéro = point
selon linecap, redémarrage par sous-chemin, caps aux extrémités de
dash, motif trop fin = plein à alpha modulé par le rapport
cyclique, >32 valeurs = detail 11). Limites : une seule famille
(sans, serif/monospace rendus sans), pas de hinting/kerning,
letter-spacing/textLength ignorés, textPath = detail 4, anchor sur
le premier run du chunk, couture dash des sous-chemins fermés
approchée par les caps.

Preuves : `python3 ../test_menu_svg_v41.py` (menu vs librsvg,
cas unitaires texte/dash vs librsvg, limites, fuzz mutations
menu+graines au harnais guard) et planches `preuves-menu/`.
Résultats 2026-12-24 : menu MAE vs librsvg 0,560 (1024), 0,923
(512), 1,429 (256), 2,828 (160), 9,599 (64 ; dominé par l'AA des
traits fins, texte seul 0,42 à 64) ; corpus 108 cas tout passe ;
fuzz agressif 5 737 cas 0 échec. Un crash fuzz trouvé et corrigé
pendant le développement (index .notdef non sign-étendu).
