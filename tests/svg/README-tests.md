# Tests décodeur SVG (svg.inc)

Régénérer le corpus : `python3 gen_corpus.py` (81 cas dans `corpus/`,
manifest avec rc/detail attendus).
Vérifier : `python3 test_svg.py` — compile le harnais Linux (même
`svg.inc` que le binaire Windows, sentinelles registres préservés),
compare à la référence Python indépendante `ref_svg.py` (parse
xml.etree, stroke par union géométrique/distance, même grille
supersampling 4×4), capacités outCap/work, limites
anti-amplification, fuzz 600 mutations/troncations, bench.

Tolérance AA documentée : diff moyenne ≤ 1,5/255 par canal et
≤ 2 % de pixels avec un canal diff > 32 (aplanissement courbes/
ellipses et contour de stroke ASM contre union géométrique Python).
Cas axes-alignés, composition source-over et aire du cercle vérifiés
exactement à part.

Résultat 2026-12-24 : 81/81 cas rc/detail conformes, 59 comparés à la
référence (pire diff moyenne 0,647/255, pire fraction diff>32
0,0078), fuzz 600 cas 0 crash, registres préservés partout.
Bench (harnais inclus) : 200 formes thumb 256 ≈ 2,84 ms/img,
thumb 64 ≈ 0,88 ms/img ; rect+cercle pleine page thumb 256
≈ 1,55 ms/img. workNeeded 100×50 = 5 819 456 octets.
