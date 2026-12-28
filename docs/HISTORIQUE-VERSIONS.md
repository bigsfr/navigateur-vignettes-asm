# Historique des versions

[Accueil](../README.md) · [Formats](FORMATS-IMAGES.md) · [Tous les rapports](INDEX.md)

Les versions ci-dessous décrivent les **sources intégrées ou les candidats explicitement indiqués**. Une fusion n’est pas une publication de binaire. Les mentions « candidat » dans un ancien rapport décrivent le moment du test.

| Version | Changement visible ou technique | Détails |
|---|---|---|
| V94 | EMF/EMZ borné, texte et formes simples, décompression gzip NASM et rendu GDI32. | [Formats](V94-EMF-EMZ.md) / [Tests Windows](V94-WINDOWS.md) |
| V93 (jalon integre a V94) | Damier alpha 8 pixels AVX2, scan opaque 32 pixels, OpenEXR ZIPS/ZIP de scanlines HALF/FLOAT. | [Tests et limites](V93-INTEGRATION.md) |
| V92 (jalon integre a V94) | CRC cache parallèle, bilinéaire AVX2, scan, cache interrompu, journal et KiSS CEL32. | [Tests et limites](V92-INTEGRATION.md) |
| V91 (jalon integre a V94) | Preuve de peinture finale après publication UI, snapshot et BitBlt réussi. | [Tests et limites](V91-JOURNAL.md) |
| V90 | Publication de la barre verticale sans redondance sur la géométrie inchangée. | [Tests et limites](V90-DEFILEMENT.md) |
| V89 | Arbre de dossiers asynchrone, lots bornés, annulation par requête. | [Tests et limites](V89-ARBRE.md) |
| V88 | GIF : première image sur la toile logique, cache normal v68. | [Tests et limites](V88-GIF.md) |
| V87 | WebP VP8 par 8 pixels, libération des résidents sur F5/dossier, IAF RLE, capacité GIF, ICNS classique et correction ABI Windows 11. | [Tests et limites](V87-INTEGRATION.md) |
| V85 | Inventaire par lots, WebP VP8 AVX2, AVIF ftyp 64 bits, JXL et MSX2 SC6. | [Tests natifs et limites](V85-INTEGRATION.md) |
| Correctif IAF après V85 | Enveloppe RLE explicitement identifiée même si sa taille augmente. | [Tests et limites](IAF-RLE.md) |
| V69–V70 | Dix familles d’images de visual novels : QNT/PMS, GGA/GGS/VRS, PDT, RC8, TLG5, HG2 et HG3. | [Variantes](FORMATS-IMAGES.md) · [Rapport V70](../RAPPORT-VN-V70.md) · [Fusion #24](https://github.com/bigsfr/navigateur-vignettes-asm/pull/24) |
| V65–V67 | Cache, peinture SVG et damier sous la transparence réelle. | [Cache](../RAPPORT-CACHE-V65.md) · [SVG](../RAPPORT-SVG-PAINT-V66.md) · [Damier](../RAPPORT-TRANSPARENCE-V67.md) |
| V62–V64 | WebP AVX2, échantillonnage BMP et lecture partielle des BMP compatibles. | [PR #20](https://github.com/bigsfr/navigateur-vignettes-asm/pull/20) · [Lecture partielle](../RAPPORT-BMP-PARTIEL-V64.md) |
| V58–V61 | Publication et cache des vignettes, défilement, traitement progressif des PNG. | [V58](../RAPPORT-PERFORMANCE-V58.md) · [V59](../RAPPORT-PNG-VIGNETTE-V59.md) · [V60](../RAPPORT-DEFILEMENT-V60.md) · [V61](../RAPPORT-PNG-STREAM-PROFIL-V61.md) |
| Après V56 | JPEG XL VarDCT et vignettes rapides, molette, cache JXL et zoom, parcours récursif. | [JPEG XL](../RAPPORT-JXL-VARDCT-NATIVE.md) · [Zoom](../RAPPORT-JXL-THUMB-CACHE-ZOOM.md) · [PR #15](https://github.com/bigsfr/navigateur-vignettes-asm/pull/15) |
| V42–V56 et versions antérieures | JPEG et PNG natifs, AVIF par étapes, formats rétro, XCF, puis JPEG XL. | [Archive historique détaillée](HISTORIQUE-README-V67.md) · [Index des preuves](INDEX.md) |

## V84 : corrections et prise en charge ciblée
- Matrices de quantification AV1, WebP 2048²/alpha compressé, appels Win32/GDI corrigés, SVG UTF-16 et classes CSS, filtre des collisions de suffixe, filtre PNG Sub et refus WebP anticipé. Cache normal 67 ; JXDC inchangé. [Rapport V84](V84-INTEGRATION.md).

## V83 : jalon cloud intégré à V84
- Vitesse : WebP VP8/VP8L, TIFF LZW, BC7 mode 6 AVX2.
- MSX2 SCREEN 6 et KaGuYa AP ; 514 extensions uniques, cache normal 66, JXDC inchangé. [Rapport V83](V83-INTEGRATION.md).

## V82 : nouvelle intégration
- Aperçus RAW JPEG déclarés, HEIC avec miniature JPEG liée, XCF zlib et ORA/KRA Deflate bornés.
- SGX ZX0, Plus/4 P4I, Atari Imagic IC1/IC2/IC3 ; 512 extensions uniques, cache normal rendu 65, JXDC inchangé.
- Copie AVX2 des textures raw et banc par format. [Rapport V82](V82-INTEGRATION.md).

## V81 : intégration cumulée V77–V81, validation Windows synthétique
- Aperçu des icônes AmigaOS 4 ARGB zlib ; [limites](V78-OS4-ARGB.md).
- HEIF avec item primaire JPEG déclaré, sans décodage HEVC ; [limites](HEIF-JPEG-V81.md).
- Orientation KTX 2D et BC1 RGB opaque linéaire/sRGB ; [limites](FORMATS-KTX-METADATA-V78.md).
- 508 extensions uniques ; cache normal 64, JXDC inchangé.
- [Validation native i5-12400F, 36 passages et limites](V81-WINDOWS-ALDER-LAKE.md).

## V80 : jalon cloud intégré à V81
- TIFF classique tuiles/plans séparés, grandes ORA/KRA (aperçu ZIP32 sélectif), CDXL AGAConv première image, NewIcons palette multiligne, RGTC BC4/BC5 UNORM/SNORM et DICOM aperçu non diagnostique.
- 508 extensions uniques, cache normal rendu 63, JXDC inchangé.
- [Formats et limites](FORMATS-IMAGES.md). Aucun test GUI Windows physique pour V80.

## V79 : jalon cloud intégré à V81
- PC88/PC98, NewIcons, HAM-E entrelacé et non entrelacé, DDS BC7 modes 0–7, PFM/FL32/FITS ; 508 extensions uniques, cache normal rendu62, JXDC inchangé.
- [Formats et limites](FORMATS-IMAGES.md). Aucun test GUI Windows physique pour V79.

## V78 : jalon cloud intégré à V81
- APF Apple IIgs, ORA/KRA : aperçu composite uniquement, plusieurs rasters autonomes FF/AAI/AVS/MTV/OTB/DCX, GlowIcons, sélection de mipmaps KTX/KTX2 non comprimés.
- 501 extensions uniques ; cache normal rendu 61, JXDC inchangé.
- [Formats, sous-ensembles et limites](FORMATS-IMAGES.md). Aucun test GUI Windows physique pour V78.

## V77 : jalon cloud intégré à V81
- TIFF fax MH/T.4/T.6 et SFF première page ; SGX SymbOS 4/16 couleurs, Apple II DHR/SHR/Brooks, Commodore HBM/VBM/AMI/P64, Atari CE1/TG1/COKE ; G00 type 2 multi-région.
- 499 extensions uniques, cache normal rendu 60, JXDC inchangé. [Formats](FORMATS-IMAGES.md).

## V76 : fusionnée ([PR #27](https://github.com/bigsfr/navigateur-vignettes-asm/pull/27))

- Visual novels TLG6, GAL, DRG/GGD/DGD, G00 tuilé et premières images WIPF/HG3.
- Amiga ILBM32, PCHG Huffman, DEEP, INFO classique ; Atari ST Dali/CrackArt compressés, Tiny Stuff, STAD.
- TIFF Deflate, OpenEXR scanline brut, DNG aperçu JPEG ; KTX/KTX2/PVR limités, ICNS PNG, ASTC constants, DDS alpha, SVGZ.
- 483 extensions uniques, cache normal rendu 59, cache JXDC inchangé. [Formats](FORMATS-IMAGES.md).

## V71–V75 : consolidation proposée

- V75 : [file de cache adaptée aux rafales](V75-CACHE.md).

- V74 : [cible Alder Lake et pool sélectionnable de 4 à 12 voies](V74-ALDER-LAKE.md) ; validation native Windows.

- V71 : G00 RealLive (0/1) et WIPF Will monoframe, validés sur Windows ; [rapport](../RAPPORT-VN-V71.md).
- V72 : file cache adaptative, profilage et ledger de remplacement ; [rapport](../RAPPORT-PERFORMANCE-V72.md). Tests cloud, pas validation Windows complète.
- V73 : six familles VN supplémentaires et correctifs Amiga/Atari ; cache normal rendu 58, JXDC inchangé. [Amiga](../RAPPORT-AMIGA-V73.md), [Atari](../RAPPORT-ATARI-V73.md), [VN](../RAPPORT-VN-V73.md). Tests cloud, puis tests des lots intégrés en V74/V75.

V68 correspondait au chantier séparé réintégré dans V72. V70 avait introduit la documentation refondue. Pour retrouver une modification plus ancienne, consultez l’[historique Git](https://github.com/bigsfr/navigateur-vignettes-asm/commits/main/) ou l’[archive du README](HISTORIQUE-README-V67.md).
