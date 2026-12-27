# Navigateur de vignettes x64

Parcourez vos dossiers d’images sous Windows. L’arbre de gauche sert à choisir le dossier ; la grille affiche ses vignettes au fur et à mesure. Les fichiers d’origine ne sont ni modifiés ni supprimés. Les images transparentes apparaissent sur un damier gris lorsque le décodeur fournit un canal alpha fiable.

## Démarrer

Avec une copie compilée, lancez l’exécutable Windows x64. Pour le construire vous-même, installez NASM et GoLink, ajoutez-les au `PATH` puis lancez [build.bat](build.bat) depuis les sources. [Compilation avec Microsoft LINK et tests](docs/COMPILER-ET-TESTER.md).

| Action | Résultat |
|---|---|
| Choisir un dossier dans l’arbre | Affiche ses images ; activez l’option sous-dossiers pour parcourir aussi son arborescence. |
| Tourner la molette | Fait défiler le panneau sous le pointeur. |
| Maintenir **Ctrl** et tourner la molette | Change la taille des vignettes. |
| Appuyer sur **F5** | Actualise le contenu du dossier. |
| Double-cliquer sur une image | Ouvre l’image avec l’application Windows associée. |
| Glisser une vignette vers l’Explorateur | Copie le fichier, sans déplacer l’original. |

Le cache local évite de recalculer les vignettes déjà vues. Une case sans image ne signifie pas que le fichier est vide : sa variante peut ne pas être décodée. Consultez les [formats et limites](docs/FORMATS-IMAGES.md).

## À propos

Application native Win32/GDI écrite en assembleur NASM x64, compatible Haswell (AVX2) et validée sur Alder Lake (Core i5-12400F). Aucun codec tiers, .NET ou Python n’est requis pour utiliser l’exécutable.

- [Formats d’images et formats de visual novels](docs/FORMATS-IMAGES.md)
- [Configuration des voies de décodage et mesures Alder Lake](docs/V74-ALDER-LAKE.md) · [Cache asynchrone](docs/V75-CACHE.md)
- [V90 : défilement et publication de la barre verticale](docs/V90-DEFILEMENT.md)
- [V89 : ouverture asynchrone des dossiers](docs/V89-ARBRE.md)
- [V88 : cadrage des GIF et cache](docs/V88-GIF.md)
- [V87 : validation Windows 11, VP8, F5/dossier, IAF/GIF/ICNS](docs/V87-INTEGRATION.md)
- [V85 : inventaire, WebP et variantes AVIF/JXL/MSX](docs/V85-INTEGRATION.md)
- [Correctif IAF RLE : enveloppe non compressante et tests](docs/IAF-RLE.md)
- [V84 : corrections des formats et inventaire](docs/V84-INTEGRATION.md) · [Mesures natives V82/V84](docs/V84-BANC-NATIF.md)
- [V83 : optimisations et nouveaux formats (intégrée à V84)](docs/V83-INTEGRATION.md)
- [Validation native V81](docs/V81-WINDOWS-ALDER-LAKE.md) · [Nouveautés et validation V82](docs/V82-INTEGRATION.md)
- [Banc de performance par format](docs/RAPPORT-V82-PERF.md) · [Optimisation AVX2 des textures](docs/OPTIMISATION-V82-AVX2.md)
- [Licence des tables AV1 (BSD-2-Clause)](docs/LICENCE-TABLES-AV1-QM.txt)
- [Historique des versions](docs/HISTORIQUE-VERSIONS.md)
- [Index des rapports techniques](docs/INDEX.md) · [Sources principales](main.asm) · [Licence MIT](LICENSE)
