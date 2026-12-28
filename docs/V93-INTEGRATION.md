# V93 — candidat cloud, damier alpha et OpenEXR ZIP

> Jalon de travail historique : composants repris dans V94. La validation cumulative ciblee sous Windows est decrite dans [V94-WINDOWS.md](V94-WINDOWS.md). Les chiffres ci-dessous restent des mesures cloud, sauf mention explicite.


[Accueil](../README.md) · [Formats](FORMATS-IMAGES.md) · [Historique](HISTORIQUE-VERSIONS.md) · [V92](V92-INTEGRATION.md)

**V90 reste la dernière version testée sur Windows et fusionnée** (`051aa50d074c293e48fc21e8e5fc3a90245d41ad`). V93 est une copie séparée, dérivée du candidat V92. Aucune action sur le PC, aucun lancement Windows/Wine, aucun commit ni fusion GitHub. Les mesures de ce rapport sont des mesures cloud sur CPU x64 Linux (AMD EPYC) : routines de production NASM et adaptateurs Win64 simulés en C pour les tests du pipeline. Aucune extrapolation au i5-12400F ou au vrai GDI Windows.

## Damier : évite le calcul quand il n'est pas nécessaire

Le damier de transparence ne modifie jamais les pixels BGRA droits du cache. V93 conserve exactement les gris 176 et 224, carreaux de 8 px, alpha d'affichage forcé à opaque, et la formule entière existante `(C*A + gris*(255-A) + 127) / 255` arrondie vers le bas. Il scanne l'alpha par 32 pixels (réduction AVX2) ; un raster entièrement opaque est rendu directement sans copier. Pour les autres, il traite 8 px correspondant à un carreau : groupes opaques simplement copiés, groupes entièrement transparents remplis de gris, groupes mixtes composés par AVX2. Les bords de 4 px/1 px conservent le calcul précédent. Aucun échantillonnage, perte de détail, modification de l'alpha ni changement du format de cache.

### Mesures du noyau ASM

2 000 géométries avec dimensions de 1 à 256, pages de garde, comparaison V92 et oracle entier indépendant, y compris toutes opacités, bruit d'alpha, transparence binaire et bords impairs : tous pixels exacts. L'original est retourné pour toute image entièrement opaque, aucun octet du tampon destination n'est changé dans ce cas. Neuf répétitions alternées, médianes de temps CPU par raster ; résultats de la version finale scan-32 :

| Raster / alpha | V92 → V93 (µs) | Paires favorables |
|---|---:|---:|
| 160² entièrement opaque | 1,853 → 1,384 | 8/9 |
| 160² entièrement transparent | 24,679 → 8,009 | 9/9 |
| 160² sprite opaque, extérieur transparent | 23,793 → 6,726 | 9/9 |
| 160² gradient | 22,657 → 16,747 | 8/9 |
| 256² entièrement opaque | 4,613 → 3,569 | 7/9 |
| 256² entièrement transparent | 64,176 → 23,660 | 9/9 |
| 256² sprite dur | 54,277 → 22,437 | 9/9 |
| 256² gradient | 52,982 → 38,892 | 9/9 |
| 256² alpha rare | 49,987 → 16,087 | 9/9 |
| 256² alpha aléatoire | 51,002 → 38,639 | 9/9 |
| 157×97 alpha binaire/bruit | 13,918 → 11,434 | 5/9 (incertain) |

Le premier essai à 8 pixels seul avait ralenti le scan entièrement opaque dans un banc ; il n'a pas été livré. La réduction 32 px a éliminé ce ralentissement dans ce test. Les gains sont surtout utiles aux sprites, PNG/CEL/ICO/SVG et autres images contenant de l'alpha véritable ; ils ne signifient pas que tous les décodages photo seront accélérés.

### Vrai chemin applicatif (cloud)

Le banc assemble `main.asm`, appelle `DecodeThumb`, `CacheLoad`, `ThumbCheckerBgra` et le transfert bitmap Win64 simulé. 64 PNG RGBA synthétiques de 160², huit distributions d'alpha, 10 passages d'applications (5 paires, 2 phases) et oracle sur chaque BGRA affiché et mis en cache. Les 1 280 sorties froid/chaud et tous les caches communs sont identiques. Le premier banc intégré (avant les dernières optimisations, EXR scalar) a donné un débit CPU cache chaud répété 195,817→166,396 ms sur 4 096 accès, 6/9 paires, variations importantes : pas de promesse universelle. Le banc final utilise le même cœur CPU cloud pour les deux versions, et alterne 9 paires par corpus. **Alpha mixte : 172,546→128,729 ms CPU (-25,4 %, 7/9 paires)**, wall 172,556→128,726 ms. **Opaque seul : 83,461→80,091 ms CPU (-4,0 %, modeste, 7/9)**, wall 83,499→80,086 ms. 147 456 accès cache répétés au total, mêmes noms/en-têtes/octets de cache et digests de bitmap, mêmes fichiers. Les temps froids sont bruyants et ne fondent pas de revendication supplémentaire.

## OpenEXR : ZIPS/ZIP de scanlines

Les variantes précédentes brutes étaient limitées aux fichiers **OpenEXR v2 single-part, non tuilés, canaux B/G/R ou Y, HALF ou FLOAT homogènes, sans alpha ni sous-échantillonnage, fenêtres de données/affichage identiques, pixels carrés**. V93 ajoute uniquement les compressions OpenEXR **ZIPS (une ligne/chunk)** et **ZIP (jusqu'à 16 lignes/chunk)**, sans perte. Les mêmes limites colorimétriques sont conservées : lumière linéaire ramenée à l'aperçu sRGB 8 bits par la table 12 bits existante ; pas de rendu HDR natif, gestion de profils, deep/multipart, couches multiples, canaux supplémentaires, compression RLE/PIZ/PXR24/B44/DWA/HTJ2K/ZSTD ni tuiles. Dimensions maximales de la voie précédente et plafond 32 Mipixels ; les plafonds de fichier, mémoire et budget restent applicables.

Chaque table de chunks est validée avant croissance de buffer : coordonnées exactes alignées à la fenêtre de données (même les origines négatives), taille compressée positive ≤ taille brute, pas de dépassement, pas de chevauchement physique selon `lineOrder` (les offsets de la table restent triés par y), dernier bloc partiel accepté. Un chunk de taille égale à la taille brute est traité comme le fallback brut conforme au format ; sinon zlib RFC1950 strict (CMF/FCHECK/FDICT, longueur compressée consommée exacte, longueur brute attendue, Adler32). Décodage réutilise le DEFLATE NASM déjà présent. Les trois opérations post-inflate (Adler, inversion de prédicteur modulo 256, réordonnancement pairs/impairs) sont maintenant vectorisées (32/16/32 octets) avec queues exactes et buffers distincts. Aucune bibliothèque externe au runtime, pas de format chiffré.

Le code charge le décompresseur et une unité par octet pour ces trois passes vectorisées (bornées, le nombre d'itérations est très inférieur au nombre d'octets pour les gros blocs), plus les contrôles d'en-tête et le rendu. Le plafond commun de 300 M unités, deadline et limites de mémoire restent inchangés. Cette optimisation rend possibles les gros scans FLOAT compressés qui dépassaient le budget de la première approche scalaire. Le buffer temporaire utilisé pour chaque chunk est limité à deux chunks bruts arrondis à 16 octets + 8192 octets de tables, réutilisé ensuite.

### Tests formats

- 48 vrais encodages FFmpeg ZIPS/ZIP (gris/RGB, HALF/FLOAT, 1×1 à 161×31 et 160²). Tous les BGRA exactement égaux aux mêmes images brutes V92. Comparaison indépendante à la courbe sRGB sur le décodage FFmpeg : écart maximal 1/255, comme l'ancien rendu brut.
- 256 cas synthétiques indépendants (origine non nulle, ordre physique inverse, dernier bloc partiel, données répétitives et bruit) : 1 270 chunks compressés et 1 898 chunks raw fallback, tous exacts. 24 corruptions structurelles/checksum refusées, 180 mutations gardées, capacité sortie/travail à −1 et budget min : tous contrôlés. Les 12 vrais encodages OpenEXR bruts historiques passent, ainsi que 60 refus (l'ancien cas ZIP1 non pris en charge est remplacé par le cas RLE qui reste non géré).
- 12 000 longueurs/bornes aléatoires de l'Adler et des deux permutations, oracle entier indépendant, pages de garde. Mesure des trois opérations isolées sur 737 280 octets : oracle C scalaire 3 434,06 µs, routine SIMD ASM 315,48 µs. **Il s'agit du coût de ces trois opérations**, pas d'une comparaison de décodage complet V92 (ZIP non pris en charge en V92) ni d'une mesure matérielle Windows.
- Quatre vrais fichiers FFmpeg synthétiques de grande taille, décodage direct NASM avec budget par défaut et oracle numérique indépendant sur chacun des pixels. 1920×1080 HALF et FLOAT, 3840×2160 HALF et FLOAT, tous réussissent, écart maximal sRGB 1/255 et alpha opaque exact. Pour les trois dont la source brute est sous 64 Mio, égalité complète BGRA avec V92 brut. 4K FLOAT ZIP : 1 245 035 octets fichier, 33 177 600 octets BGRA8, travail 1 482 752 octets, budget restant 93 177 873 unités. Le même fichier échouait à la limite du budget avant vectorisation ; pas de levée des limites. Le coût total dépend du taux de compression, du contenu et de la conversion ; pas de promesse universelle 4K.
- Le pipeline applicatif complet a produit 6 miniatures EXR brutes et 12 variantes ZIP/ZIPS, froid/chaud : contenu et en-têtes cache exacts vs V92 brut. Le banc applicatif de grandes images a également réussi 8/8 fichiers FFmpeg (1080p et 4K : brut HALF, ZIP HALF/FLOAT, ZIPS HALF). Quatre miniatures 160×90 strictement identiques par résolution et huit succès cache chaud, aucun défaut. Ces exécutions utilisent les vrais calculs ASM mais des API Win32 simulées, pas le GDI Windows réel.

Références : [OpenEXR File Layout](https://openexr.com/en/latest/OpenEXRFileLayout.html), [OpenEXR compression methods](https://openexr.com/en/latest/ReadingAndWritingImageFiles.html), [OpenEXR ZIP implementation (layout semantics)](https://github.com/AcademySoftwareFoundation/openexr/blob/main/src/lib/OpenEXRCore/internal_zip.c), [RFC 1950](https://www.rfc-editor.org/rfc/rfc1950). Implémentation NASM indépendante. FFmpeg/Python/C n'interviennent que dans les bancs.

## Reproduire / rester prudent

Depuis les sources complètes V93, Linux x64, NASM, GCC, Python 3, NumPy et Pillow ; FFmpeg pour les encodages synthétiques. Passer une copie distincte des sources V92 aux bancs comparatifs :

```sh
export NASM=nasm
python3 tests/checker93/check.py /chemin/sources-v92
python3 tests/checker93/pipeline.py /chemin/sources-v92
python3 tests/exr_zip93/test.py /chemin/sources-v92
python3 tests/exr_zip93/simd.py
python3 tests/exr_zip93/large.py /chemin/sources-v92
python3 tests/exr_zip93/entry_large.py
python3 tests/modern76/exr.py
```

Le runtime reste 100 % NASM x64, mêmes 515 extensions (pas 515 décodeurs), AVX2/SSE4.2, version de cache normal 68 : pixels antérieurs testés inchangés et les variantes ZIP auparavant refusées n'ont pas de cache d'image. Les quatre échecs historiques du runner V44/V38/V40/V56 reproduits en V90/V91/V92 restent visibles ; voir [V92](V92-INTEGRATION.md). Le nouveau test sécurité conserve 88 contrôles / 104 extensions bloquées. Aucune image personnelle ou commerciale dans ce banc. `tests/native_exr93.py` est un banc Windows isolé futur, sans dépendance FFmpeg : 18 EXR synthétiques, brut/ZIPS/ZIP, HALF/FLOAT et ordre inverse, vérifie le cache et le journal natif. Sa syntaxe a été vérifiée mais il n’a pas été exécuté dans le cloud. Le vrai test Windows est à réaliser volontairement sur un dossier synthétique neuf, mêmes voies/cache, comparer V90/V92/V93 puis tester molette, damier, sélection, arbre, journal et grandes images. **Ne pas remplacer V90 et ne pas fusionner avant validation native.**
