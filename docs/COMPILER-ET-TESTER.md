# Compiler et tester sous Windows ou Linux

[Accueil](../README.md) · [Formats](FORMATS-IMAGES.md) · [Historique](HISTORIQUE-VERSIONS.md)

## Construire l’exécutable Windows

NASM et GoLink disponibles dans le PATH (ou variables `NASM` et
`GOLINK`). Dans le dossier des sources :

```bat
where nasm
where golink
build.bat
```

Le script vérifie les outils, assemble `main.asm`, lie et produit
`navigateur-vignettes-v94.exe`. Alternative MSVC x64 (Developer Command
Prompt, NASM et Windows SDK installés) :

```bat
nasm -f win64 main.asm -o main.obj
link /NOLOGO /MACHINE:X64 /SUBSYSTEM:WINDOWS /ENTRY:WinMain /NODEFAULTLIB /OUT:navigateur-vignettes-v94.exe main.obj kernel32.lib user32.lib gdi32.lib shell32.lib comctl32.lib ole32.lib
```

Les seules DLL attendues sont Kernel32, User32, GDI32, Shell32, Comctl32
et Ole32. Shell32 et Ole32 servent à l'ouverture associée / au
glisser-déposer, pas au décodage. Un objet COFF n'est pas un exécutable ;
le lien et les tests Windows restent distincts.

## Bancs spécifiques V92/V93 (cloud)

Voir [V92-INTEGRATION.md](V92-INTEGRATION.md) et [V93-INTEGRATION.md](V93-INTEGRATION.md) pour commandes reproductibles, résultats et distinction entre NASM seul, conventions Win64 simulées et vrai Windows. Le runner historique conserve quatre échecs déjà présents en V90/V91.

## Tester les décodeurs

Sous Linux : Python 3, NASM, compilateur C, plus dépendances propres à
chaque harnais (Pillow, NumPy, encodeurs/références selon le cas).
Pas de dépendance de ces outils dans l'exécutable.

```sh
python3 tests/run_tests.py
python3 tests/vn/test.py
python3 tests/vn/test_more.py
python3 tests/vn/test_tlg.py
python3 tests/vn/test_hg.py
python3 tests/vn/test_lgf_vsp.py
python3 tests/vn/test_rct_crx.py
python3 tests/vn/test_lfg_wcg.py
python3 tests/vn/test_entry.py
python3 tests/test_ilbm24.py
python3 tests/test_ilbm_linepalette.py
python3 tests/test_ilbm_pchg.py
python3 tests/test_ilbm_entry.py
python3 tests/test_atari73_raw.py
python3 tests/performance/test_burst_v75.py
python3 tests/performance/test_cache_async.py
```

Le premier exécute la suite par défaut et assemble Win64. Le test tests/vn/test_entry.py
exerce la vraie chaîne DecodeThumb/cache avec appels Win32 simulés sous
Linux, pas le vrai affichage Windows. `--all` inclut les tests qui
nécessitent un corpus externe ; ceux-ci ne peuvent pas être déclarés
réussis si les données manquent. Voir les rapports spécifiques.

## Vérifier l’application sans utiliser un dossier personnel

Pour un essai isolé, utilisez un dossier synthétique et définissez `VIGNETTES_START` avec son chemin absolu (moins de 260 octets ANSI). Le journal de cette version est `navigateur-v94.log` (rotation à 8 Mio). Une réussite sous Linux avec des appels simulés ne valide pas l’affichage réel sous Windows.

`VIGNETTES_WORKERS` accepte 4, 6, 8, 10 ou 12 (plafonné aux processeurs logiques). Par défaut 4. Validation V82 : voir les mesures 4/6/12 voies et le compromis mémoire dans [le rapport](V82-INTEGRATION.md). Lire les [mesures V74](V74-ALDER-LAKE.md) et [V75](V75-CACHE.md).

V76 : utiliser les bancs documentés dans [VN](VN-CODECS-V76.md), [Amiga](FORMATS-AMIGA-V76.md), [Atari](../RAPPORT-ATARI-V76.md), [Photo](PHOTO-V76.md), [Textures](FORMATS-TEXTURES-V76.md) et [SVGZ](FORMATS-SVGZ-V76.md). Le générateur tests/v76_integration/large_fixtures.py prépare 12 grandes images et 12 contrôles synthétiques dans un nouveau dossier explicite.

V82 : voir [tests et résultats d’intégration](V82-INTEGRATION.md) et [reproduction du banc](README-V82-BENCH.md). Les outils FFmpeg/libheif, RECOIL et ZX0 sont réservés aux tests ; aucun dans l’application.

V83 : [tests et limites cloud](V83-INTEGRATION.md). Les validations V83 sont reprises dans le candidat V84 testé sous Windows.

V84 : [tests et nouveautés](V84-INTEGRATION.md). Joindre la [notice BSD-2-Clause des tables AV1](LICENCE-TABLES-AV1-QM.txt) dans toute distribution du binaire.

V87 : [comparaisons et utilisation des bancs](V87-INTEGRATION.md).

V88 : [GIF sur la toile logique et migration de cache](V88-GIF.md).

V89 : [arbre de dossiers et banc natif isolé](V89-ARBRE.md).

V90 : [défilement et banc de publication](V90-DEFILEMENT.md).

V91 candidat cloud : [journal final, harnais et tests Windows restant à faire](V91-JOURNAL.md).

## Banc spécifique V94 (EMF/EMZ)

Les essais cloud de validation NASM, oracle Inkscape et cache simulé sont décrits dans [V94-EMF-EMZ.md](V94-EMF-EMZ.md). Le vrai rendu GDI32 sur Windows doit encore être validé par le script tests/native_emf94.py EXE DOSSIER_NEUF. Aucun codec tiers au runtime.

V94 : [validation native et commandes](V94-WINDOWS.md), [formats EMF/EMZ et limites](V94-EMF-EMZ.md). Le harnais `tests/test_securite.py` prend aussi en charge NASM et MSVC LINK x64 sous Windows.
