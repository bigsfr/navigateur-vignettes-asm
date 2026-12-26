# V84 — mesures appariées natives sur Alder Lake

Windows 10 Pro 22H2, Core i5-12400F, 32 Gio DDR4 ; deux exécutables natifs V82 (`35b8ec7918ccbe16d5aea9f57448edfb6121981fe5817f3cffb944050e5d3dd3`) et V84 (`177e3dc7c6669933d6f89a8df591e722932a0e3a6927d66c60a30d396f9f5452`).

## Décodage avec corpus identique

7 fichiers synthétiques encodés, quatre copies distinctes du même fichier par dossier, 3 paires de passages alternés A/B, 4 workers. Nouveau cache applicatif à chaque passage, cache du système non purgé ; autres processus Windows actifs. Les 42 exécutions, 168 vignettes, ont toutes donné les mêmes octets de pixels cache (en-tête/version exclus), sans échec. La métrique est la durée moyenne de la phase décodeur par vignette remontée dans le journal ; médiane de 3 passages par version. Pas de comparaison du temps d’interface, de stockage ni de débit universel du format.

| Corpus | V82 médiane ms | V84 médiane ms | Rapport V82/V84 |
|---|---:|---:|---:|
| PNG16-Paeth | 237.534 | 22.279 | 10.66× |
| PNG8-Paeth | 18.940 | 17.861 | 1.06× |
| PNG4K-Sub | 10.074 | 7.771 | 1.30× |
| TIFF-LZW | 64.467 | 47.636 | 1.35× |
| WebP-VP8 | 159.287 | 136.166 | 1.17× |
| WebP-VP8L | 29.065 | 24.776 | 1.17× |
| BC7-mode6 | 38.291 | 25.301 | 1.51× |

PNG Paeth RGBA16 et RGBA8 : motifs 2049×1089 générés par tests/png_sub84/scenes.py. PNG 4K Sub : 3841×2160. TIFF LZW et WebP 1920×1080 : motif gradient/damier RGB synthétique, libtiff/libwebp via Pillow ; BC7 mode 6 1920×1080 : blocs synthétiques du générateur tests/texture78/bc7_block.py. Comparaisons des pixels natifs à la même taille de vignette.

[Mesures brutes agrégées CSV](bench84-results/ab-native-v82-v84.csv).

## Inventaire de noms ambigus : coût du filtre

3 corpus plats de 6000 petits fichiers sur SSD SATA NTFS, fenêtres de test masquées (pas de mesure de peinture). Le journal interne `inventory_us` sépare l’inventaire du décodage. 3 paires alternées, cache OS non purgé. Tous les nombres d’entrées attendus sont exacts : JPEG/PNG 6000 des deux côtés, mixte 6000→5400 (600 documents RST écartés), SVG uniquement 6000 des deux côtés.

| Corpus | V82 médiane ms | V84 médiane ms | Entrées exclues V84 |
|---|---:|---:|---:|
| common | 5.58 | 5.82 | 0 |
| mixed | 5.69 | 76.27 | 600 |
| all-svg | 5.88 | 426.80 | 0 |

Le coût des ouvertures supplémentaires est réel : sur le premier passage V84 après création, mixte 576 ms et tout SVG 4,13 s, passages suivants 74–76 ms et 422–427 ms. La date de création, le cache OS et l’activité de Windows influencent ces mesures. Ceci est un compromis exactitude d’inventaire / délai, pas une accélération générale. Aucune ouverture supplémentaire des JPEG/PNG ordinaires ; la mesure cloud ou SATA ne prédit pas les performances sur disque mécanique ou réseau.

[Mesures brutes agrégées inventaire CSV](bench84-results/ab-inventory-v82-v84.csv).

Toutes les entrées sont synthétiques, aucune image ou chemin personnel publié.
