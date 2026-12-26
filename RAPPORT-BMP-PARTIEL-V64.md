# V64 — lecture partielle BMP et réouverture

Base consolidée V63 : ca838c708f702fa781547880211ef855d8812923, PR21 fusionnée. V64 candidate non publiée.

## Chemin natif

NASM x64, Windows, i5-4590 Haswell, aucun décodeur externe. BMP BI_RGB 24/32, 8 à 64 Mio, cible 64 à 256 pixels, réduction réelle. Respect des orientations haute/basse, padding, taille, bornes du fichier ; priorité aux signatures historiques. Préfixe de 512 octets ; lecture des paires de lignes utiles en ordre physique croissant. Allocation de travail bornée à 16 Mio et au tiers du fichier. Décodeur de secours inchangé. Le seuil adaptatif de 12 ms après 4 paires ou 30 ms cumulé arrête la tentative (un appel synchrone déjà engagé peut dépasser ce seuil). Annulation si génération périmée ; aucune publication intermédiaire.

## Mesures Win64 réelles

SSD SATA Samsung 870 EVO 2 To, C: seulement. Deux fichiers synthétiques, cinq répétitions alternées par taille/version, DecodeThumb réel, HBITMAP lu via GDI, pixels et dimensions exacts. CPU système moyen 69,8 %. Cache système non vidé ; ces temps incluent l'appel DecodeThumb, pas le lancement de l'appli. Les octets sont ceux demandés à ReadFile, pas des octets physiques lus sur SSD.

| Source | Cible | V63 (ms) | V64 (ms) | Accélération |
|---|---:|---:|---:|---:|
| 3840×2160 24 bits | 64 | 15,046 | 1,402 | 10,73× |
| | 160 | 13,946 | 3,165 | 4,41× |
| | 256 | 13,365 | 4,807 | 2,78× |
| 2160×3840 32 bits | 64 | 20,699 | 1,888 | 10,96× |
| | 160 | 19,670 | 4,518 | 4,35× |
| | 256 | 18,474 | 6,882 | 2,68× |

30 tentatives partielles sur 30 réussies, 0 repli. À 160 pixels : 2 074 112 / 24 883 254 octets (−91,7 %), 2 765 312 / 33 177 654 (−91,7 %). 91 et 161 lectures par image. Annulation génération périmée réussie. Aucun HDD testé.

Cache expérimental : accès normal médian des cinq médianes de lots 0,4232→0,4026 ms (-4,9 %), JXDC 1,7055→1,4038 ms mais variance forte (1,276–2,737 / 1,300–2,949). Pas de gain robuste, variante retirée. Le lecteur V63 est conservé. Tests de CRC, troncature et octet ajouté maintenus.

## Reproduction et limites

`tests/v64/partial_check.py` : tests du chemin DecodeThumb réel sous ABI Win64 avec substituts POSIX des API Windows (pas une mesure SSD). Génération de fixtures 24/32 bits, tailles 64/160/256 ; repli sur seek/read défaillant, repli sur lenteur, annulation. Sous Linux, NASM, cc, Python et NumPy nécessaires ; tests seulement, aucune bibliothèque externe dans le runtime. Les tests de cache sont dans `tests/jxl/dc_cache/test_cache.py`.

Archives de mesure : scripts Win64 de banc et journal natif, sans fichiers personnels. Le test partiel natif a porté sur le candidat avant retrait du changement de lecture cache ; code BMP identique. Aucun résultat de performance HDD ni de lecture physique froide (cache OS non vidé). Le démarrage de l'EXE standard n'est pas nécessaire pour le test, il comporte un dossier initial propre au projet ; utiliser des fixtures synthétiques isolées.
