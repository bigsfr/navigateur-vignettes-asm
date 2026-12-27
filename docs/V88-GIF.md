# V88 – GIF sur la toile logique

[Accueil](../README.md) · [Formats](FORMATS-IMAGES.md) · [Historique](HISTORIQUE-VERSIONS.md)

Un GIF définit une toile logique et des rectangles d'images, avec des décalages gauche/haut. La V87 décodait le rectangle de la première image à la place de la toile ; une petite image décalée apparaissait recadrée et agrandie. La V88 compose cette première image à sa position réelle, avec la palette globale en arrière-plan opaque et l'alpha de la GCE lorsque la transparence est déclarée. Le cas sans palette globale utilise un fond transparent lorsque la couleur de fond est indéfinie. Les images suivantes restent ignorées.

La voie LZW, les plafonds de dimensions et le budget de décodage sont conservés. Une toile incomplètement remplie paie un budget supplémentaire de quatre octets par pixel. Le chemin d'une image couvrant toute la toile ne remplit pas deux fois les pixels. La destination est calculée par ligne, pas par pixel. Les dimensions de sortie sont connues avant l'agrandissement du tampon.

## Cache

La version normale passe de 67 à 68. Les anciennes vignettes normales sont renouvelées au prochain affichage, y compris les GIF ayant une extension différente, puisqu'un cache normal ancien ne stocke pas la famille du décodeur. Ce choix conservateur implique un premier affichage plus lent après migration d'une collection déjà en cache. Le cache JPEG XL DC séparé n'est pas modifié. Aucune image originale n'est changée ni supprimée.

## Validation

- 216 cas BGRA bruts : dimensions logiques, décalages, palettes globales/locales, alpha, interlace, tailles faibles, et 166 comparaisons exactes avec Pillow pour les cas compatibles avec sa convention de fond.
- 14 paires GIF/PNG en pipeline DecodeThumb à froid et à chaud, pixels identiques.
- Deux tests GIF historiques (première image seule et palette locale) conservés. Les performances des GIF pleine toile sont vérifiées sans changer leurs pixels.

## Validation native Windows 11 / Core i5-12400F

Même dossier et mêmes fichiers (14 GIF décalés ou pleine toile, 14 PNG de référence) :
- V87 v67, froid puis chaud : 2/14 paires exactes, 28/28 hits à chaud.
- V88 v68, première ouverture sur le cache v67 : 0/28 hits, 28/28 nouveaux en-têtes v68 après fin des écritures asynchrones, 14/14 paires exactes.
- V88 v68, deuxième ouverture : 28/28 hits, cache identique octet par octet.

Pour quatre GIF pleine toile synthétiques (320×240, 800×600, 1280×720, 1920×1080), 7 paires A/B alternées, 12 voies, même PC : 112 vignettes froid/chaud identiques. Médiane du décodage moyen par image 12,669 → 11,584 ms (-8,6 %, 7/7 paires gagnantes) ; durée app 32 → 31 ms (3/7), délai lancement + peinture/cache 203 → 172 ms (5/7), CPU processus 187,5 → 171,875 ms (4/7). Les mesures UI varient, le gain du noyau ne garantit pas une accélération perceptible partout.

Régressions natives V87 reprises : 38/38 valides à froid/chaud, 19 paires exactes, 1 refus prévu ; 8 régions de damier ICNS/PNG exactes deux fois via PrintWindow ; récursivité 96→97→161→97 et rafale F5. Le banc de cache attend les écritures asynchrones, et celui de récursivité attend la création complète des contrôles. 88 contrôles de garde double-clic sous Linux également conservés.

Binaire testé SHA-256 `69c6b1400612a1546b97be9263767196f248fd77f20e1405f0ce4f976554e602` ; NASM Win64, six DLL système, aucun codec tiers.

Reproduction : `tests/test_gif_canvas.py`, `tests/test_gif_decode.py`, `tests/gif_pipeline_ab.py` et `tests/native_gif_canvas88.py`, `tests/native_gif_perf88.py` (Python/Pillow/NumPy servent uniquement aux fixtures et oracles).
