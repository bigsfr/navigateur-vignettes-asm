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
