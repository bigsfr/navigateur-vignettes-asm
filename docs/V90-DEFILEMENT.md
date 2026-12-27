# V90 : défilement sans publication redondante

[Accueil](../README.md) · [Historique](HISTORIQUE-VERSIONS.md) · [Formats](FORMATS-IMAGES.md)

La grille conserve la géométrie de la dernière publication de la barre verticale : fenêtre, largeur du client, plage, page, nombre de fichiers, taille des vignettes et colonnes. Si elle reste identique, la molette publie directement la position au lieu de publier d'abord l'ancienne position. La peinture complète ne republie pas une géométrie **et** une position identiques. Une géométrie inconnue, un redimensionnement, un changement d'inventaire ou de taille conserve la publication complète. La position de chaque message de défilement reste calculée et bornée séparément ; aucune somme de crans ni fusion de messages. Le cache normal reste en version 68, sans changement de décodage. Aucun nouveau DLL.

## Mesures reproductibles

Banc NASM sous Linux, appels Win32 simulés : 36 864 états comparés exactement (plage/page/position, invalidation, redimensionnement réentrant). 82 090 → 39 983 appels de scrollbar, soit −51,3 %. Ce compteur n'est pas une mesure de temps Windows.

Windows 11 Pro, Intel Core i5-12400F, mêmes images synthétiques, même session, V89 contre V90 final : 9 paires alternées × 240 messages, soit 4 320 messages et 18 empreintes de peinture finale identiques. Résultats en millisecondes, médiane des mesures par passage :

| Entrée à peinture terminée | V89 | V90 | Paires favorables |
|---|---:|---:|---:|
| Médiane | 1,976 | 1,684 | 9/9 |
| P95 | 4,925 | 4,184 | 8/9 |
| Maximum | 9,241 | 6,894 | 7/9 |

33 positions exactes, 3 captures réelles de la grille identiques : petits crans 15/30/120, inversion près d'une limite, boutons/curseur de scrollbar, focus, molette Ctrl, redimensionnement et sélection. Les résultats ne garantissent pas la même baisse sur toutes les machines. Un prototype limité à la publication sur ApplyScroll avait un p95 non concluant et n'a pas été retenu. Une version intermédiaire de la logique complète reproduisait la baisse de médiane (9/9 sur deux séries), avec un p95 plus variable. La dernière version préserve l'emplacement des anciennes variables BSS.

Contrôles de non-régression : GIF sur toile logique (14 paires), invalidation puis cache chaud (28 vignettes), IAF/GIF/ICNS (38 valides à froid puis à chaud, 19 paires exactes), damier ICNS (8 zones froides et chaudes), actualisation récursive (96→97→161→97), 88 contrôles de sécurité. Le banc WebP vérifie les empreintes des 168 caches (6 fichiers, 7 paires, froid/chaud) et les compteurs de fin de décodage. Pour des rafales F5, le cache asynchrone peut volontairement abandonner une écriture en cas de saturation : le banc exige alors la fin de décodage, et non le nombre de fichiers en cache. Quatre F5 et un zoom avec 600 images puis 604 réussissent sur les deux versions. La médiane WebP de décodage est 152,895→150,030 ms (5/7), temps de traitement 172→172 ms, CPU 937,5→968,75 ms (2/7) : pas de gain de décodage revendiqué ; les passages isolés sont variables. La ligne historique « peinture finale » peut apparaître trop tôt après une réinitialisation de génération. Cette limite du journal préexiste à V90.

## Refaire les tests

- Sources NASM, build.bat, voir [compiler et tester](COMPILER-ET-TESTER.md).
- Sous Linux : voir l'en-tête de tests/scroll90_contract.py ; NASM/GCC requis.
- Sous Windows : voir l'en-tête de tests/native_scroll90.py, avec Python, Pillow et NumPy utilisés uniquement dans le banc. Aucun dossier personnel ni disque USB physique n'est nécessaire.
- Autres bancs : tests/native_v87_ab.py, tests/native_newformats87.py, tests/native_icns_paint87.py, tests/native_v85_rescan.py.
