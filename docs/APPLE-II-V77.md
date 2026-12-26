# Apple II / IIe / IIgs

| Suffixe | Variante vérifiée |
| --- | --- |
| HGR | Raster Apple II 8184 à 8192 octets. L'ancien simulateur d'artefacts NTSC reste inchangé. |
| DHR, DHGR | Apple IIe, deux banques brutes de 8192 octets, auxiliaire puis principale. Aperçu monochrome 560 × 384 (chaque ligne matérielle est doublée). Pas de simulation couleur composite. |
| SHR | Écran Apple IIgs 32768 octets. Mode 320 ; mode 640 et lignes mixtes avec banques de palettes 8/12/0/4. Remplissage 320. Accepte aussi Brooks de 38400 octets. |
| 3200, SH3 | Brooks brut de 38400 octets, avec la couleur 15 stockée en premier dans chaque palette de ligne. |
| APF | Bloc MAIN unique, largeur 320, hauteur 1 à 1024, 1–16 palettes RGB444, quatre opcodes PackBytes, remplissage 320. Les conteneurs multiblocs, le mode 640, les masques et MULTIPAL ne sont pas inclus. |

Les formats de disquettes, exécutables, sons et sprites Apple ne sont pas traités par ce lot. SPR reste attribué à GoldSrc. Ne pas renommer un fichier compressé en SHR/DHR.

Tests : `RECOIL2PNG=recoil2png python3 tests/test_apple77.py` (NASM, gcc et Pillow sous Linux) ; aucune dépendance nouvelle dans le logiciel. Données de test synthétiques. Le mode mixte 640/320 est vérifié séparément par le test Apple historique corrigé, et non par RECOIL qui rend certains fichiers mixtes en 320.

Références : [RECOIL](https://recoil.sourceforge.net/formats.html), [Double Hi-Res](https://ciderpress2.com/formatdoc/DoubleHiRes-notes.html), [Super Hi-Res, palettes et modes](https://ciderpress2.com/formatdoc/SuperHiRes-notes.html).

APF : cinq fichiers synthétiques comparés à leurs pixels sources, dont un raster de référence décodé par RECOIL à partir du SHR équivalent (pas du conteneur APF). Commande : `RECOIL2PNG=recoil2png python3 tests/test_apple_apf.py`.

V78 : la note officielle [Apple II File Type $C0/$0002](https://www.appleoldies.ca/graphics/shr/ft_c0.0002_apple_preferred.pdf) permet plusieurs blocs dans n'importe quel ordre. Notre profil reste strictement MAIN seul : blocs inconnus avant MAIN et MULTIPAL avant/après MAIN (nombre de palettes égal aux lignes) testés et explicitement refusés. Aucun aperçu 16 couleurs n'est présenté comme un rendu 3200 couleurs. Les cinq rasters MAIN et 150 mutations ont été retestés via la référence pixels synthétique ; le logiciel tiers RECOIL n'était pas récupérable après redémarrage cloud, son résultat précédent reste une preuve indépendante de composant.
