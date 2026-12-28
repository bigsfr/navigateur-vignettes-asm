# Navigateur de vignettes x64

Parcourez vos dossiers d’images sous Windows. L’arbre de gauche sert à choisir le dossier ; la grille affiche ses vignettes au fur et à mesure. Les fichiers d’origine ne sont ni modifiés ni supprimés. Les images transparentes apparaissent sur un damier gris lorsque le décodeur fournit un canal alpha fiable.

**Version V94 : validation native Windows 11 / Alder Lake, cumul V91-V94.** [Tests, limites et compilation](docs/V94-WINDOWS.md).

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

- [Formats reconnus, variantes et limites](docs/FORMATS-IMAGES.md)
- [Historique des versions](docs/HISTORIQUE-VERSIONS.md)
- [Compiler et tester](docs/COMPILER-ET-TESTER.md)
- [Validation V94 sous Windows](docs/V94-WINDOWS.md)
- [Index des rapports techniques](docs/INDEX.md)
- [Licence MIT](LICENSE) et [notice des tables AV1 BSD-2-Clause](docs/LICENCE-TABLES-AV1-QM.txt)
