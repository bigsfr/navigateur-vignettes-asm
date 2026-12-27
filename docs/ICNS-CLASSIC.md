# Icônes Macintosh ICNS classiques

[Accueil](../README.md) · [Formats](FORMATS-IMAGES.md) · [V87](V87-INTEGRATION.md)

En complément de la voie PNG existante, certaines représentations classiques sont prises en charge : `is32/s8mk` (16 pixels), `il32/l8mk` (32), `ih32/h8mk` (48), `it32/t8mk` (128).

- RGB 24 bits sous forme de triples contigus ou de trois canaux RLE. La représentation `it32` doit commencer par quatre octets nuls. Le masque 8 bits optionnel fournit l'alpha continu ; sans masque, l'image est opaque.
- La représentation classique choisie est la plus petite disponible au moins égale à la taille souhaitée, sinon la plus grande en dessous. La voie PNG existante garde la priorité pour conserver les résultats précédemment valides.
- Longueur du conteneur et de chaque chunk, absence de doublons des types reconnus et longueur exacte des masques vérifiées. RLE borné à la surface et au contenu de l'élément. Pas de décodage de représentation mono/4/8 bits ancienne, JPEG 2000 encapsulé ou autres variantes dans ce lot.

Sources de définition : [Apple Icon Services](https://leopard-adc.pepas.com/documentation/Carbon/Conceptual/Icon_Service_nd_Utilities/IconServUtili.pdf), [analyse du format ICNS](https://github.com/relikd/icns-analysis). Pillow sert d'oracle indépendant, pas de dépendance de l'application.

Tests cloud : 128 comparaisons des rasters bruts avec Pillow, 32 paires ICNS/PNG à 64 et 160 px (cache froid/chaud), 5 choix multi-représentations, ancienne priorité PNG bit-identique. Le banc brut emploie une petite couche C de test pour le budget ; le banc DecodeThumb/cache exerce le budget de production. Pas de validation du bureau Windows sur cette intégration. Cache normal inchangé car cette voie n'est utilisée que lorsqu'aucun résultat PNG n'était sélectionné.

Reproduction Linux dans un dossier de sortie neuf :
```sh
nasm -f elf64 -I ./ tests/icns_classic/raw.asm -o /tmp/icns.o
cc -O2 -Wall -Werror -no-pie tests/icns_classic/raw.c /tmp/icns.o -o /tmp/icns-raw
python3 tests/photo84/build.py . /tmp/icns-candidate
python3 tests/test_icns_classic.py /tmp/icns-raw /tmp/icns-baseline/entry /tmp/icns-candidate/entry /tmp/icns-corpus
```
`/tmp/icns-baseline/entry` doit être construit à partir de V85/V87 précédant la voie classique. Aucune image personnelle requise.
