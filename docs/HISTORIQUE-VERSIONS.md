# Historique des versions

[Accueil](../README.md) · [Formats](FORMATS-IMAGES.md) · [Tous les rapports](INDEX.md)

Les versions ci-dessous décrivent les **sources intégrées**. Une fusion n’est pas une publication de binaire. Les mentions « candidat » dans un ancien rapport décrivent le moment du test.

| Version | Changement visible ou technique | Détails |
|---|---|---|
| V69–V70 | Dix familles d’images de visual novels : QNT/PMS, GGA/GGS/VRS, PDT, RC8, TLG5, HG2 et HG3. | [Variantes](FORMATS-IMAGES.md) · [Rapport V70](../RAPPORT-VN-V70.md) · [Fusion #24](https://github.com/bigsfr/navigateur-vignettes-asm/pull/24) |
| V65–V67 | Cache, peinture SVG et damier sous la transparence réelle. | [Cache](../RAPPORT-CACHE-V65.md) · [SVG](../RAPPORT-SVG-PAINT-V66.md) · [Damier](../RAPPORT-TRANSPARENCE-V67.md) |
| V62–V64 | WebP AVX2, échantillonnage BMP et lecture partielle des BMP compatibles. | [PR #20](https://github.com/bigsfr/navigateur-vignettes-asm/pull/20) · [Lecture partielle](../RAPPORT-BMP-PARTIEL-V64.md) |
| V58–V61 | Publication et cache des vignettes, défilement, traitement progressif des PNG. | [V58](../RAPPORT-PERFORMANCE-V58.md) · [V59](../RAPPORT-PNG-VIGNETTE-V59.md) · [V60](../RAPPORT-DEFILEMENT-V60.md) · [V61](../RAPPORT-PNG-STREAM-PROFIL-V61.md) |
| Après V56 | JPEG XL VarDCT et vignettes rapides, molette, cache JXL et zoom, parcours récursif. | [JPEG XL](../RAPPORT-JXL-VARDCT-NATIVE.md) · [Zoom](../RAPPORT-JXL-THUMB-CACHE-ZOOM.md) · [PR #15](https://github.com/bigsfr/navigateur-vignettes-asm/pull/15) |
| V42–V56 et versions antérieures | JPEG et PNG natifs, AVIF par étapes, formats rétro, XCF, puis JPEG XL. | [Archive historique détaillée](HISTORIQUE-README-V67.md) · [Index des preuves](INDEX.md) |

## V76 : candidat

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
