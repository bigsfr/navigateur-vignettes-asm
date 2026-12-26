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
python3 tests/vn/test_entry.py
```

Le premier exécute la suite par défaut et assemble Win64. Le dernier
exerce la vraie chaîne DecodeThumb/cache avec appels Win32 simulés sous
Linux, pas le vrai affichage Windows. `--all` inclut les tests qui
nécessitent un corpus externe ; ceux-ci ne peuvent pas être déclarés
réussis si les données manquent. Voir les rapports spécifiques.

## Vérifier l’application sans utiliser un dossier personnel

Le dossier initial du build personnel est `E:\pnperso` s’il existe. Pour un essai isolé, utilisez un dossier synthétique et adaptez `szDefDir` dans [main.asm](../main.asm) avant de compiler. Le journal de cette version est `navigateur-v70-vn.log` (rotation à 8 Mio). Une réussite sous Linux avec des appels simulés ne valide pas l’affichage réel sous Windows.
