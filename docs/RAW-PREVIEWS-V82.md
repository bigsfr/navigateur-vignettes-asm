# Aperçus RAW intégrés (V82, lot autonome)

Lecture native NASM x64, sans bibliothèque externe de décodage. Il s’agit du JPEG d’aperçu déjà présent dans le RAW, pas du développement du capteur et pas d’un décodage RAW complet.

## Sous-ensemble vérifié
- Canon CR2 classique II/CR 2.0 avec Make Canon ; aperçu RGB/YCbCr JPEG indépendant déclaré via les tags TIFF 273/279 (strip unique) ou 513/514 (JPEGInterchangeFormat/Length). IFD capteur explicitement désigné : métadonnées contrôlées, aucun décodage.
- Nikon NEF/NRW, Sony ARW, Pentax PEF, Epson ERF, Samsung SRW : TIFF classique II/MM, fabricant IFD0 correspondant à l’extension, JPEG déclaré dans IFD0, IFD suivants ou SubIFD LONG/IFD bornés.
- Fujifilm RAF : signature 16 octets, offset/longueur JPEG big-endian à 84/88, limites des plages CFA/senseur à 92–107. Le JPEG ne peut chevaucher ces plages.
- Pas de recherche de marqueur JPEG arbitraire, de MakerNote privé, de montage de JPEG fragmenté ou de téléchargement d’images. JPEG autonome contenant SOI et EOI ; réutilisation du décodeur JPEG NASM existant. Sélection déterministe du plus grand bloc déclaré en octets, pas nécessairement de la plus haute résolution.

Les huit suffixes sont déjà indexés ; nombre d’extensions inchangé. Le lot ne touche pas aux parcours des autres formats, à DNG ni au cache JXDC. Le bump du cache de rendu normal appartient à l’intégration V82.

## Bornes et refus
Une ouverture en lecture seule, FILE_FLAG_RANDOM_ACCESS, taille/mtime liés à l’entrée inventoriée avant/après lecture, annulation et délai 5 s contrôlés avant chaque lecture. Taille fichier <= 2^32-1, 16 IFD maximum, 256 entrées/IFD, 48 intervalles metadata, 16 MiB de JPEG, tampon initial arrondi à 1 MiB puis ajusté à l’aperçu. Vérification des additions et longueurs, alias/cycles, duplications des tags sélectionnés, chevauchements des plages d’IFD/Make/SubIFD/aperçus déclarés. IFD capteur CR2, CFA/linear : intervalles strip/tile déclarés contrôlés sans lecture de pixels, shorts/longs jusqu’à 16 valeurs par liste, 48 intervalles au total ; chevauchement avec aperçu refusé. Aucune reconstruction du capteur. Refus propre si compression, photométrie ou orientation TIFF autre que 1 hors sous-ensemble ; JPEG avec tables séparées, aperçu multi-strip, BigTIFF, MakerNotes, CR3, X3F, ORF, RW2, SR2, cas propriétaires et orientations non traités. Pas de promesse universelle par suffixe ; les variantes sans aperçu compatible restent des placeholders.

Tests synthétiques conçus selon les déclarations TIFF/RAF : huit conteneurs, seize octets d’en-tête RAF, TIFF II/MM, IFD liés/SubIFD, fabricant, capteur fictif. JPEG réel généré par Pillow. 8 vrais DecodeThumb froids/chauds identiques à la vignette du même JPEG autonome, cache actif ; 25 refus dont 6 scénarios I/O/course/annulation et chevauchement capteur. L’oracle indépendant Pillow BGRA sur le JPEG source donne erreur maximale 4/255 et moyenne 0,47273/255 par rapport au JPEG NASM historique (la première borne 3 a échoué ; ce n’est pas un écart introduit par RAW), et la route RAW est bit à bit identique à la route JPEG native. Exemples sparse de 75,5 MB : 4 337–4 455 octets logiques ReadFile, un handle, tampon 1 MiB, aucune lecture de la plage de capteur fictive ; réouverture cache zéro lecture source. Ces mesures POSIX shim ne représentent pas un débit disque Windows, et aucun fichier appareil réel ou image privée n’a été utilisé. Quatre échantillons publics CC0 du dépôt revelraw-sample-raw-files v1 (raw.pixls.us) ont été recherchés, mais la connexion de téléchargement a expiré avant réception du manifeste ; aucun échantillon réel ni résultat de ces fichiers n’est revendiqué. Références de disposition : [ExifTool EXIF Tags](https://exiftool.org/TagNames/EXIF.html), [ExifTool Fujifilm Tags](https://exiftool.org/TagNames/FujiFilm.html).

Reproduction : NASM, Python/Pillow, GCC/test shim, `NASM=nasm python tests/test_raw_preview82.py`. Aucune de ces dépendances n’est requise par l’application.

## Validation complémentaire réelle Windows

Quatre RAW publics CC0 de [raw.pixls.us](https://raw.pixls.us/#repo) téléchargés uniquement pour essai, licence et SHA-256 confirmés dans le [manifeste primaire](https://raw.pixls.us/json/getrepository.php?set=all), et SHA/taille des fichiers vérifiés. Aucune image redistribuée dans le dépôt ou le paquet. Les JPEG sont extraits indépendamment d’après les tags TIFF (tifffile) ou les plages RAF déclarées, vérifiés par Pillow, puis comparés via les pixels du cache du véritable binaire Windows V82. Quatre sources sur quatre donnent une vignette exacte à la référence native appropriée.

| Appareil | Format et aperçu choisi | SHA-256 du RAW |
|---|---|---|
| Canon EOS 40D | CR2 JIF 160×120 | `ba644e7dd2abe74eca260e67f0206ff113bf0f62e710f8130611e964d6be5bf1` |
| Nikon D70s | NEF 3008×2000 | `6c46f9854033e7623ebbb5de8c951df6762ca44f05d45035ccc5cb7e9f4e5692` |
| Sony A7S | ARW 1616×1080 | `a35ebb2fbec929daa5beb20d1ce5c15a8aac7b1a7a231455387f3df8a7442e07` |
| Fujifilm FinePix S5000 | RAF 1280×960 | `dabd5e74521a6980156be9fd4b88d0c37b0fe4d0e0e6f5c12db8cffff1b76297` |

Le premier strip du Canon (1936×1288) n’a pas de photométrie RGB/YCbCr déclarée : il reste volontairement exclu ; le JIF admissible du second IFD, 160×120, correspond exactement. Le JPEG autonome du Fujifilm contient lui-même un aperçu Exif que la route fichier JPEG peut préférer ; après retrait du seul APP1 Exif (aucun pixel JPEG modifié, décodage Pillow identique), la voie JPEG directe correspond exactement au RAF. La seconde passe de vérification accepte les dix fichiers RAW et JPEG de référence, zéro crash. Ce résultat réel complète les huit conteneurs synthétiques, sans promesse de couverture de toutes les variantes d’appareil.
