# Banc V82 — formats et AVX2

Base V81 exacte : Navigateur-Vignettes-V81-teste-PC.zip (main 68d3b95,
SHA-256 9f2bb014dfbec3ea04f3f4749a76cbdffdceb4519781c8083496c400e4862953 ;
manifest interne SHA256SUMS vérifié). Les tests n'exécutent pas l'EXE
Windows : ils assemblent les routines réelles de DecodeThumb pour ELF64
avec le harnais POSIX Win32 ABI déjà présent dans V81.

## Reproduire sur Linux x86-64 AVX2

Copier tests/bench82 dans la racine des sources V81. Dépendances de test
seulement : NASM, cc, Python 3, numpy, Pillow, ffmpeg (JPEG XL et AVIF
complémentaires). Le programme installé n'a aucune nouvelle dépendance.
Les versions et empreintes des sources sont enregistrées dans
environment.json. Les fixtures sont synthétiques et régénérables, les
manifests contiennent les SHA des encodages exacts ; aucune photo réelle.

    python3 tests/bench82/run.py --work /dossier-neuf/baseline --reps 5
    python3 tests/bench82/supplement.py /dossier-neuf/supp-fixtures
    mkdir /dossier-neuf/supplement
    cp /dossier-neuf/baseline/bench /dossier-neuf/supplement/bench
    python3 tests/bench82/run.py --work /dossier-neuf/supplement --fixtures /dossier-neuf/supp-fixtures --reps 5 --reuse-build

Pour A/B : garder le binaire baseline. Appliquer le patch AVX2 seulement
à une copie des sources V81. Utiliser sur chaque version la même suite de
fixtures baseline, le même CPU logique, dans l'ordre A/B/B/A, avec 7
répétitions par exécution. Les quatre dossiers doivent être neufs.
Réutiliser le binaire correspondant dans les deuxième A et B pour ne
pas recompiler. Le filtre de noms est :

    --only '(RGBA|BGRA)\.(ktx|ktx2|pvr)$'

Les dossiers A/B nommés ab-a1, ab-b1, ab-b2, ab-a2, baseline et supplement
doivent se trouver ensemble pour regénérer le rapport :

    python3 tests/bench82/report.py /dossier-neuf

Le cache applicatif est neuf par exécution et chaque répétition a un
chemin différent. Le benchmark réchauffe volontairement le pagecache
de l'OS ; ne l'interpréter ni comme lecture disque froid ni comme
mesure du vrai GDI Windows.

Pour le candidat uniquement :

    python3 tests/bench82/texture_copy_guard.py
    python3 tests/texture78/mips.py
    nasm -f win64 -I ./ main.asm -o candidate.obj

Le patch d'optimisation touche uniquement modern_texture.inc.
Il est séparé du code et des résultats du banc. Aucun merge, PR,
publication GitHub, compilation ou accès sur le PC de Jérôme.

Les résumés CSV et les manifestes synthétiques sont dans [bench82-results](bench82-results/). Les mesures Windows séparées figurent dans [le rapport d’intégration](V82-INTEGRATION.md).
