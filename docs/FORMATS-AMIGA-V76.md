## Amiga : couverture du candidat
| Famille | Rendu vérifié | Hors couverture |
|---|---|---|
| IFF ILBM32 | Plans R, G, B, A par groupes de huit, bit de poids faible en premier. Alpha continu. Lignes brutes ou ByteRun1. | Autres conventions de plans, masque additionnel. |
| IFF ILBM PCHG v1.2 | Table de couleurs par ligne Huffman statique, mises à jour RGB444 ou RGB888, début >= 0. Le mode brut reste inchangé. | Alpha des entrées PCHG, départ négatif ; maximum 8 Mio pour les données de palette décompressées. |
| FORM DEEP (.deep, .iff) | RGB ou RGBA / opacité sur 8 bits par composante, ordre des composantes libre. DBOD brut ou TVDC, une image couvrant le canevas. | DLOC décalé, profondeur variable, autres compressions, animation. |
| Workbench (.info) | Image normale classique DiskObject v1, OS1 1–2 plans, OS2 1–3 plans contigus. Couleurs Workbench par défaut ; index zéro transparent. Si une représentation plus récente est aussi présente, on ne montre que la représentation classique. | État sélectionné, couleurs personnalisées du Workbench, images NewIcons, GlowIcons et ARGB/PNG. |
| Digi-View DYCP | Les couleurs viennent de CTBL. Le registre IFF décrit DYCP comme trois mots longs de configuration. Il ne contient pas à lui seul une palette ni un raster. | Interprétation complète des paramètres DYCP et rendu fidèle DCTV/HAM-E non validés. |
| ANIM et CDXL | L’aperçu reste la première image. | Pas de planche multi-images, de sélection de trame ni de lecture animée. |
Sources : [ILBM et DYCP](https://wiki.amigaos.net/wiki/ILBM_IFF_Interleaved_Bitmap), [DEEP/TVPaint](https://wiki.amigaos.net/wiki/DEEP_IFF_Chunky_Pixel_Image), [Workbench](https://wiki.amigaos.net/wiki/Icon_Library), [référence indépendante pour INFO](https://github.com/bitplane/amigainfo).
Pipeline réel DecodeThumb, hachage des extensions, alpha et cache, via shim POSIX : 30 couples froid/chaud (=60 appels), tailles 64/160/256, 10 fichiers, affichage damier vérifié, cache identique. Pour exécuter : python3 tests/test_amiga_v76_entry.py. Pas de test Windows physique. La version du cache est réservée à l’intégration.
