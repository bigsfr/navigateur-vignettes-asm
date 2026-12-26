# Navigateur de vignettes x64

Explorateur d'images Windows, lecture seule sur les originaux. Interface
Win32/GDI et décodeurs maison, **100 % NASM x64** ; optimisé pour le
Core i5-4590 (Haswell, AVX2, FMA3, BMI, SSE4.2). Aucun décodeur externe,
aucun GDI+, aucun runtime .NET ni Python requis pour utiliser l'exécutable.

## État du projet

- Base stable : V67, fusionnée dans [PR #23](https://github.com/bigsfr/navigateur-vignettes-asm/pull/23).
- V68 (profilage peinture et file cache adaptative) reste un candidat séparé ;
  sa campagne Windows n'était pas complète. Il ne fait pas partie de cette
  base.
- V69-VN : candidat précédent de sept familles d’images autonomes de jeux
  japonais : QNT, PMS, GGA, GGS, VRS, PDT et RC8.
- V70-VN : candidat cumulatif, ajoute TLG5 (KiriKiri), HG2 et HG3
  (CatSystem), avec limitations de variantes explicites ci-dessous.
  Validation native Windows : [72 parcours GDI froid/chaud et 13 refus](RAPPORT-WINDOWS-V70.md). Aucun test de jeu reel ni de GUI standard.
- Une fusion Git ne constitue ni une release binaire ni une installation.
  Les preuves locales Linux sont distinctes des tests du véritable Win32.

## Utilisation

1. Lancer l'exécutable et choisir le dossier dans l'arbre de gauche.
   Le dossier initial du build personnel est `E:\pnperso` s'il existe ;
   modifier `szDefDir` dans `main.asm` avant un build de test isolé.
2. La grille affiche progressivement ses vignettes. L'option sous-dossiers
   est désactivée par défaut ; elle ignore les jonctions et limite
   l'inventaire à 1 048 576 fichiers, avec signalement des limites/erreurs.
3. Molette : défilement dans le panneau sous le pointeur. Ctrl+molette :
   taille des vignettes ; F5 : actualisation du dossier. Zoom sans rescan
   lorsque l'inventaire est complet.
4. Glisser-déposer sortant : copie. Double-clic : application Windows
   associée (exécutables et scripts refusés).

Journal : `navigateur-v70-vn.log`, rotation 8 Mio. Un placeholder
est un refus ou un échec, pas une image décodée. Le journal donne ses
raisons et détails.

## Formats

**441 extensions référencées dans l'inventaire** (`formats.inc`), et non
441 décodeurs. Les extensions organisent le scan ; les signatures et
en-têtes sont validés au décodage. Une variante absente ou non prise en
charge reste un placeholder. Quelques familles effectivement décodées :

| Famille | Chemins et limites |
|---|---|
| Photo | JPEG baseline/progressif, PNG (y compris Adam7 sur voie complète), GIF, BMP, TGA, QOI, TIFF et PCX dans les variantes prises en charge |
| Web | WebP VP8L/VP8 intra ; AVIF avec sous-ensembles prouvés (voir rapports AVIF) ; SVG natif, formes/chemins, dégradés, motifs rectangulaires limités et images intégrées |
| JPEG 2000 / XL | JP2/J2K ; JPEG XL Modular 8 bits partiel, VarDCT SDR borné, mode DC rapide pour grandes sources admissibles, badge **JXLD** indiquant que les détails AC ne sont pas validés |
| Graphisme | PSD/PDD/PSB, PSP, XCF, SAI1/SAI2 (miniature), ANI/ICO/CUR, DXF, EPS/TIFF (aperçu) |
| Rétro/autres | Netpbm, XBM/XPM/PICON, WBMP, RAS, SGI, XWD, HDR, DDS, PCD, PES, MNG, PICT, IAF/GRA/TI, sous-ensembles Amiga/Atari/C64/MSX/Apple et autres |

HEIC/HEIF, JPEG XR et de nombreux RAW, scientifiques ou formats rares
peuvent être recensés sans décodeur natif. Aucun fallback de décodage
Windows ni extraction d'archives de jeux.

### Images de visual novels (V70-VN, candidat)

| Extension | Signature | Pixels pris en charge |
|---|---|---|
| .qnt | `QNT\0` | versions 0, 1, 2, BGR 24 bits, transparence optionnelle ; prédiction inverse et flux zlib stricts |
| .pms | `PM\x01\0` / `PM\x02\0` | palette 256 couleurs ou RGB565, alpha 8 bits optionnel ; commandes de ligne, motifs, références et composantes partagées |
| .gga | extension + structure | D.O., BGR24 LZSS, taille décompressée exacte |
| .ggs | extension + structure | D.O., BGR24, 3 canaux RLE/références/sauts alignés |
| .vrs | `DO\0\0` | D.O., palette 256 couleurs B/R/G, LZ et littéraux |
| .pdt | `PDT10` / `PDT11` | AVG32, BGR et alpha pour 10 ; palette BGRX opaque pour 11, alpha 11 refusé |
| .rc8 | `98 5A 92 9A 38 5F 30 30` | Majiro, palette RGB, références spatiales ; aucune variante RCT |
| .tlg / .tlg5 | `TLG5.0\0raw\x1a` ; wrapper `TLG0.0\0sds\x1a` | KiriKiri, 3/4 canaux, plans bruts ou LZSS, alpha droite ; TLG6, addalpha et compositions externes refusés |
| .hg2 | `HG-2` | CatSystem, v0x10/20/25, BGR24 ou BGRA32, zlib + plans/delta ; une frame |
| .hg3 | `HG-3` | CatSystem, v0x300, une frame et slice img0000 pleine hauteur, BGR24/BGRA32 ; JPEG/WebP encapsulés, slices/frames multiples refusés |

Garde-fous : 16 Mpx max, chaque sous-flux borné, pas d'interprétation de
fichier chiffré, ni ouverture de ressource voisine. Les fixtures sont
synthétiques ; aucun fichier de jeu propriétaire n'est distribué.
Voir [rapport QNT/PMS](RAPPORT-VN-V69.md), [rapport lot D.O./PDT/RC8](RAPPORT-VN-V69-LOT2.md) et [rapport V70 TLG/HG](RAPPORT-VN-V70.md), [plan de formats VN](docs/PLAN-VN.md).

## Performances et cache

- Jusqu'à quatre workers, priorité aux vignettes visibles ; inventaire
  progressif et stable, éviction des images résidentes, réveil par événements.
- Lecture partielle BMP compatible, JPEG IDCT réduite, PNG miniature
  streaming (Adam7 reste voie complète), WebP AVX2, JXL DC.
- Cache `cache-vignettes\` : espace normal 512 Mio, format `.v18` avec
  version de rendu 57 et CRC32C ; espace JXL DC distinct JXDC 128 Mio.
  Source, taille/mtime et taille de vignette contrôlées. Écriture
  asynchrone bornée (128 snapshots dans V67), remplacement atomique,
  lecture seule pour une autre instance si bail indisponible.
- Damier gris uniquement lorsque le décodeur garantit un canal alpha
  sémantique ; noir opaque inchangé. Cache conserve le BGRA brut.
- Le cache v57 reste compatible ici : pixels anciens inchangés, onze
  extensions auparavant absentes et aucune vignette d'échec sauvegardée.
  Une future modification des pixels déjà décodés doit incrémenter
  `RENDER_VERSION` ou versionner la voie concernée.
- Mesures réelles et protocoles (ne pas extrapoler à tous les fichiers) :
  [BMP V64](RAPPORT-BMP-PARTIEL-V64.md),
  [PNG V61](RAPPORT-PNG-STREAM-PROFIL-V61.md),
  [défilement V60](RAPPORT-DEFILEMENT-V60.md),
  [workers V58](RAPPORT-PERFORMANCE-V58.md),
  [JXL rapide](RAPPORT-JXL-THUMB-RAPIDE.md),
  [cache V65](RAPPORT-CACHE-V65.md),
  [transparence V67](RAPPORT-TRANSPARENCE-V67.md).

Limite connue : le quota normal compte conservativement les remplacements
de mêmes clés ; une migration de version près du plafond peut retarder la
mise en cache. Correction séparée à valider ; ne pas supprimer des données
d'utilisateur pour la contourner.

## Sécurité

- Les originaux ne sont ni modifiés ni supprimés. Pas de script SVG ou
  ressource externe interprétés dans le décodeur.
- Budgets et limites de taille ; flux malformés ou fonctions inconnues
  refusés. Ces contrôles ne sont pas une preuve d'absence de vulnérabilité.
- `securite.inc` bloque les extensions exécutables/scripts au double-clic
  (dont .scr), avec garde sur le dernier suffixe. L'ouverture d'une image
  par une application externe peut cependant présenter ses propres risques.
- Ne pas tester sur des dossiers personnels sans autorisation : employer
  uniquement un corpus synthétique isolé.

## Compiler sous Windows

NASM et GoLink disponibles dans le PATH (ou variables `NASM` et
`GOLINK`). Dans le dossier des sources :

```bat
where nasm
where golink
build.bat
```

Le script vérifie les outils, assemble `main.asm`, lie et produit
`navigateur-vignettes-v70-vn.exe`. Alternative MSVC x64 (Developer Command
Prompt, NASM et Windows SDK installés) :

```bat
nasm -f win64 main.asm -o main.obj
link /NOLOGO /MACHINE:X64 /SUBSYSTEM:WINDOWS /ENTRY:WinMain /NODEFAULTLIB /OUT:navigateur-vignettes-v70-vn.exe main.obj kernel32.lib user32.lib gdi32.lib shell32.lib comctl32.lib ole32.lib
```

Les seules DLL attendues sont Kernel32, User32, GDI32, Shell32, Comctl32
et Ole32. Shell32 et Ole32 servent à l'ouverture associée / au
glisser-déposer, pas au décodage. Un objet COFF n'est pas un exécutable ;
le lien et les tests Windows restent distincts.

## Tests

Sous Linux : Python 3, NASM, compilateur C, plus dépendances propres à
chaque harnais (Pillow, NumPy, encodeurs/références selon le cas).
Pas de dépendance de ces outils dans l'exécutable.

```sh
python3 tests/run_tests.py
python3 tests/vn/test.py
python3 tests/vn/test_more.py
python3 tests/vn/test_tlg.py
python3 tests/vn/test_hg.py
python3 tests/vn/test_entry.py
```

Le premier exécute la suite par défaut et assemble Win64. Le dernier
exerce la vraie chaîne DecodeThumb/cache avec appels Win32 simulés sous
Linux, pas le vrai affichage Windows. `--all` inclut les tests qui
nécessitent un corpus externe ; ceux-ci ne peuvent pas être déclarés
réussis si les données manquent. Voir les rapports spécifiques.

## Historique et licence

- [Index des rapports et plans](docs/INDEX.md).
- [Ancienne documentation V67 archivée](docs/HISTORIQUE-README-V67.md) :
  historique complet, affirmations datées qui ne décrivent pas forcément
  l'état actuel.
- [Licence MIT](LICENSE). Références externes des nouveaux formats dans
  le plan et rapport VN ; aucun décodeur tiers lié.
