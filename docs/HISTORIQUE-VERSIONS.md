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

V68 correspond à un chantier séparé de profilage et de cache ; il n’est pas inclus dans la base V70 décrite ici. Pour retrouver une modification plus ancienne, consultez l’[historique Git](https://github.com/bigsfr/navigateur-vignettes-asm/commits/main/) ou l’[archive du README](HISTORIQUE-README-V67.md).
