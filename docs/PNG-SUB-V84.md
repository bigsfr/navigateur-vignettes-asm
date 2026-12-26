# V84 — accélération des vignettes PNG filtrées en Sub

Le filtre Sub de PNG conserve la différence entre un octet et l’octet du même canal dans le pixel précédent. La reconstruction est une somme cumulée modulo 256. La nouvelle branche NASM calcule plusieurs pixels à la fois, sans lire la ligne précédente.

## Périmètre

- Lignes filtrées en **Sub, au moins 32 octets** ; algorithme exact pour les six pas possibles : 1, 2, 3, 4, 6, 8 octets. Les autres filtres et les lignes plus courtes gardent l’ancien traitement.
- Blocs de 16 octets si le pas est une puissance de deux. RGB8/RGB16 : lectures bornées à 16 octets, seulement **12** octets complets écrits par tour. La fin de ligne est traitée octet par octet. Retenue vectorielle séparée ; les remplissages et pointeurs de la ligne suivante restent intacts.
- Instructions VEX/SIMD dans les registres XMM volatils, AVX2 déjà requis. Aucune nouvelle fonction système ou DLL. Même fonction que le PNG plein et le PNG streaming ; ni l’inflation DEFLATE, ni la mise à l’échelle bilinéaire, ni la transparence, ni le format de cache ne changent.
- Les masques RGB et le corps de PngUnfilterRow sont les seules zones modifiées dans le code de l’application.

## Vérification cloud

- Base : exact V83 ; SHA-256 du **fichier** `decoders.inc` de base : `5ff05baaf3d54e7a536ade529957c428c22b170767166ca6b77df7fbaead3add`.
- **31 200** lignes : comparaison octet par octet à un oracle scalaire indépendant, 6 pas, 5 filtres, ligne précédente absente ou en lecture seule, les deux extrémités de page protégées, largeurs 1 à 257 puis 1023, 2048 et 4097 pixels. La sortie inclut réellement tous les octets reconstruits, pas seulement la vignette.
- **96/96** PNG du corpus historique sont identiques à Pillow en BGRA ; palettes, alpha, profondeurs variées, plusieurs stratégies DEFLATE et Adam7 inclus. **69/69** entrées non valides (21 mauvais paramètres/filtres et 48 troncatures) refusées par les deux versions.
- **18** vignettes comparées octet par octet à V83 à chacune des **15 paires** de mesures (plus un échauffement). Les trois grands aplats et le motif « photo » utilisent des filtres choisis par Pillow, pas un filtre forcé. 4K utilise la voie streaming.
- Les tests POSIX appellent le code NASM avec ABI Microsoft ; ce ne sont pas des tests Windows réels. Objet Windows assemblé séparément. Pas de preuve de gain sur un autre processeur sans mesure sur celui-ci.

## Temps de décodage complet vers une vignette de 160 pixels

CPU **cloud AMD EPYC 9V74** (pas le i5-12400F). Un seul processus et un seul cœur, 1 préchauffage et 15 passages par variante, ordre A/B puis B/A. Mesure CPU sur le décodage seulement, sans lecture disque, réallocation, affichage GDI, gestion du cache ni comparaison des sorties. Les mesures brutes de chaque paire, les médianes et quartiles figurent dans `PNG-SUB-V84-mesures-cloud.jsonl`. Il ne s’agit pas d’un débit de navigation général.

| Image synthétique | V83 (ms) | V84 (ms) |
| --- | ---: | ---: |
| 3841 × 2160 RGBA8, toutes les lignes Sub | 14,359 | 9,404 |
| 2049 × 1089 RGBA8, Sub | 8,362 | 6,902 |
| RGB8, Sub | 6,549 | 4,598 |
| Palette 8 bits avec transparence, Sub | 8,603 | 2,774 |
| Gris + alpha 8 bits, Sub | 10,496 | 4,142 |
| RGBA16, Sub | 39,562 | 14,358 |
| RGBA8, rotation des cinq filtres | 10,707 | 9,903 |
| RGBA8, Paeth uniquement (contrôle) | 21,436 | 21,845 |
| Dégradé RGBA opaque encodé par Pillow | 3,307 | 3,341 |
| Dégradé RGBA avec alpha encodé par Pillow | 3,354 | 3,301 |
| Motif photo synthétique, encodé par Pillow | 30,123 | 29,658 |

Les PNG constitués surtout de lignes Sub sont les gagnants. Les dégradés auto-encodés emploient Sub sur **1 ligne sur 1081** ; on ne promet donc aucun gain sur ces images. Le motif photo synthétique contient **368 lignes Sub sur 1081**, mais l’inflation et Paeth prennent aussi du temps. Le léger écart du témoin Paeth est dans le bruit des mesures croisées.

## Reproduire sur Linux x86-64 AVX2

À partir de la racine des sources intégrées :

```sh
tests/png_sub84/run.sh /chemin/vers/V83/sources
python3 tests/png/gen_png.py
python3 tests/png/test_png.py
```

Dépendances du banc seulement : NASM, cc, objcopy, Python avec Pillow et NumPy. Le premier script accepte la variable NASM et un deuxième argument facultatif pour le répertoire temporaire (utiliser un dossier dédié) ; il indique où trouver les chronos JSONL. Les fichiers d’images sont générés synthétiquement. Aucun original utilisateur n’est requis.
