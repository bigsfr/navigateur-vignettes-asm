# IAF : portée de la prise en charge

[Accueil](../README.md) · [Formats](FORMATS-IMAGES.md) · [Historique](HISTORIQUE-VERSIONS.md)

L’enveloppe IAF à bit 31 de taille marqué RLE contient des paires (valeur, répétition). Ces paires peuvent être plus longues que le bitmap qu’elles stockent : une compression n’est pas assurée pour tout contenu. Les BMP intégrés gardent le décodeur natif, notamment BMP8 BI_RGB et RLE8.

Le correctif n’admet une enveloppe non compressante que pour une extension explicite `.iaf` et le bit RLE. La décompression conserve la taille maximale 64 Mio, le budget et le contrôle de somme exacte des répétitions. La sortie RLE doit commencer par `BM`. Le parcours LZSS historique et la reconnaissance de signature générique conservent leur garde taille. Aucune variante propriétaire n’est déclarée compatible sur la seule extension.

**Tests natifs** : Windows 10, i5-12400F, NASM 2.16.01 et MSVC LINK 14.38 x64, copies isolées. V85 refusait les trois enveloppes qui agrandissaient le BMP RLE8. Le candidat a décodé 12/12 fichiers valides à froid et à chaud, six paires IAF contre BMP de référence identiques au pixel. Trois fichiers non pris en charge ont été refusés. Les trois enveloppes BI_RGB synthétiques de 80×95 ont également été vérifiées dans la vraie grille V85 (comparaison PrintWindow/cache, six tuiles exactes). Cela ne valide pas toute la collection IAF.

**Reproduire** (dossiers de sortie neufs) : Linux avec NASM, Python, GCC et Pillow :
```sh
python3 tests/photo84/build.py . /tmp/iaf-probe
python3 tests/test_iaf_rle_entry.py /tmp/iaf-probe/entry /tmp/iaf-fixtures
```
Windows x64, exécutable déjà compilé et Python/Pillow :
```powershell
python tests/native_iaf_rle.py C:/chemin/candidat.exe C:/nouveau/test-iaf
```
Ce banc crée de petites images synthétiques, lance une copie de l’application avec `VIGNETTES_START`, et ne touche aucun dossier d’images personnel. Les caches de la distribution ne changent pas de version : aucun pixel précédemment admis ne change, et les refus n’étaient pas stockés.

**Limites** : le format SRLE de certains fichiers SPR est distinct et n’est pas pris en charge par ce correctif. Les extensions ambiguës (dont SPR) ne prouvent pas qu’un fichier contient une image.
