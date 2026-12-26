# V84 — deuxième lot PNG : Paeth et Average

Ce correctif indépendant **s'applique après** le lot PNG Sub V84. SHA-256 du `decoders.inc` attendu avant application : `415eaa0d842b9438ff9c83392efeb1b9bd60a6d38f107633bde3539701b88f3a`. Après application : `98ebbb260766637ee0d896328a52b665da8d1e3b83bfaa25bb588dec146cc7b5`. Ne pas remplacer un fichier source intégré par une ancienne copie : appliquer le patch.

## Algorithme

- Nouveau chemin SIMD pour Paeth et Average lorsque le pas vaut 1, 2, 6 ou 8 octets (ancien chemin scalaire par octet). Les huit lanes uint16 sont affectées aux octets des canaux ; Paeth n'utilise que des distances absolues, au plus 510, donc sans débordement. Respect des priorités exactes Paeth : a devant b devant c à distance égale. La reconstruction est calculée modulo 256.
- Chargement SIMD de huit octets uniquement si la ligne en contient au moins huit à partir du pointeur courant. Les écritures sont de 1, 2, 6 ou 8 octets seulement. Chaque lane inutilisée est ignorée. La queue de ligne reprend l'oracle scalaire historique en lisant les octets déjà défiltrés. Le résultat est exact également lorsqu'aucune ligne précédente n'existe.
- Pour les pas 3 et 4 (RGB8 et RGBA8), formule SIMD Paeth de repli simplifiée : calcul des trois distances par différence, minimum et sélection avec égalité. Le chemin spéculatif historique reste intact. Pas de changement du traitement Average 3/4, Sub/Up, streaming, DEFLATE, resize, transparence, formats de cache.
- Les variantes expérimentales SIMD Up déroulée et Paeth « blocs de zéro » n'ont pas montré de gain utile dans les images adaptatives ; elles n'ont **pas été conservées**.

## Mesures

Même harnais et mêmes 18 scènes synthétiques que le lot Sub, 15 paires par scène (ordre alterné, pixels identiques à chaque essai), CPU cloud sur un seul cœur, sans UI, disque ou cache. Ce n'est pas une mesure sur Alder Lake/Windows. Les mesures brutes figurent dans `PNG-PAETH-V84-mesures-cloud.jsonl`. Base = V84 Sub.

| PNG synthétique | Avant (ms) | Après (ms) | Médiane des ratios appariés |
| --- | ---: | ---: | ---: |
| RGBA16 Paeth | 269,919 | 24,642 | 11,26× |
| RGBA16 cinq filtres | 70,479 | 17,657 | 4,02× |
| Gris-alpha 8 bits cinq filtres | 14,823 | 6,625 | 2,24× |
| Palette 8 bits cinq filtres avec transparence | 6,698 | 5,172 | 1,31× |
| RGBA8 Paeth | 20,964 | 18,523 | 1,09× |
| RGB8 Paeth | 20,954 | 18,889 | 1,10× |
| RGBA8 cinq filtres | 10,363 | 9,122 | 1,13× |
| Photo synthétique avec filtres adaptatifs | 30,327 | 30,034 | 1,04× |
| Dégradé RGBA opaque avec filtres adaptatifs | 3,380 | 3,269 | 1,01× |
| 4K RGBA Sub, témoin inchangé | 8,831 | 8,654 | 1,00× |

Ces résultats ne signifient pas que chaque PNG est décodé onze fois plus vite. Le gain élevé vise les anciennes voies scalaires, notamment RGBA16. Les dégradés auto-encodés profitent peu ; sur les images courantes, les gains restent modestes. Les témoins sans Paeth/Average restent globalement comparables.

## Contrôles et reproduction

- 31 200 lignes exactes face à l'oracle scalaire indépendant, 6 pas x 5 filtres, pages de garde et ligne précédente optionnelle en lecture seule. Pas de chargement vectoriel au-delà de la ligne.
- 96/96 images du corpus PNG historique exactes par comparaison Pillow ; les mêmes 69 cas invalides sont refusés ; 18 scènes x 15 paires de mesures + échauffement, vignettes exactes à chaque appel.
- Rejouer le même banc livré dans le lot Sub, mais avec l'état V84 Sub sans ce patch comme base de comparaison.

```sh
tests/png_sub84/run.sh /chemin/vers/V84-Sub/sources
python3 tests/png/gen_png.py
python3 tests/png/test_png.py
```

Pas de publication, ni intervention sur le PC de Jérôme dans ce lot cloud.
