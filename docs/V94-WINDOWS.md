# V94 - validation Windows 11 / Alder Lake

[Accueil](../README.md) | [Formats](FORMATS-IMAGES.md) | [Historique](HISTORIQUE-VERSIONS.md)

Validation du 28 decembre 2026 sur Intel Core i5-12400F, Windows 11 Pro build 26300, AVX2/SSE4.2, six voies (sauf test inventaire). Base V90 `051aa50d074c293e48fc21e8e5fc3a90245d41ad`. Integration cumulative V91-V94. Dossiers de test distincts et synthetiques, caches separes, messages aux seules fenetres des processus de test, aucune interaction avec les dossiers personnels. Le test prive n'est pas distribue.

## Compilation et preuve statique

NASM 2.16.01, objet COFF x64, Microsoft LINK 14.38 x64 et Windows SDK 10.0.22621.0. Le binaire de cette compilation est PE32+ AMD64, 966656 octets, SHA256 `69bf00e962dfd756d2cfbdcbb4b397aa6ce7ecbf9074a7bbdf8b8fc55626167f` (cette empreinte identifie ce build, le timestamp du linker peut varier). ASLR et NX actifs. Six DLL systeme seulement : Kernel32, User32, GDI32, Shell32, Comctl32, Ole32. Aucun codec tiers, CLR, runtime Python/C, et aucun programme C dans le produit. Python/Pillow/NumPy servent seulement aux tests. Les trois instructions a immediats dword ont les avertissements historiques NASM, valeurs Win32 de 32 bits; aucune erreur de compilation.

## Essais natifs du binaire via son vrai point d'entree

| Banc | Resultat |
|---|---|
| `native_emf94.py` | 20 EMF/EMZ synthetiques, froid puis chaud; paires brut/gzip et dual/classique strictement identiques, alpha opaque, jamais vides; 120 fichiers invalides refuses sans cache, UI terminee. |
| `native_exr93.py` | 18 EXR synthetiques (brut, ZIP, ZIPS, HALF/FLOAT, ordre inverse), caches bit-identiques, froid/chaud. |
| `native_finalpaint91.py` | 80 puis 138 images synthetiques, deux refus, annulations, F5, zoom, defilement, publication propre du journal final. |
| `native_cache92.py` | V90/V94, 72 JPEG/PNG/BMP/WebP, 5 paires froid/chaud, 1440 rendus, cache commun strictement identique, CEL/PNG et alpha corrects. |
| `native_v85_rescan.py` | Inventaire SVG 96 -> 97 (modification taille/date identiques), 161 avec recursion puis 97 a plat, rafale F5. |
| `native_newformats87.py` | 38 IAF/GIF/ICNS par phase, 19 paires exactes, 1 refus IAF attendu, froid/chaud. |
| `native_vector_controls94.py` | 6 SVG/SVGZ, gzip niveaux 0/1/9, V90/V94 froid/chaud et caches bit-identiques. Le journal V90 premature est compense par les compteurs de decodage et la verification des caches. |
| `test_securite.py` | 91 controles natifs, dont vraie routine NASM Win64 produite dans une DLL de test ; 104 extensions bloquees. |
| Echantillon prive | Traitement EMF brut/EMZ avec GDI Windows, miniatures non blanches, caches identiques froid/chaud. Aucune donnee source, pixels ou identifiants publies. |

Le banc de defilement historique peut lire le journal trop tot : en V90 le marqueur de peinture finale de la generation suivante peut preceder la publication de l'inventaire. Ce comportement est documente par V91/V92. Le test a ete renforce (pas d'assertion retiree): attente de l'inventaire de generation cible, perf et bilan apres ce marqueur, controle de stabilite de position avant comparaison. Apres synchronisation reelle, les 33 positions de la barre et 3 captures de grille GDI de l'ancien et du nouveau binaire sont exactes (molette, routage, focus, taille, zoom Ctrl, selection, damier).

Banc natif complet : 9 paires alternees, 240 messages de molette par application, 4320 messages au total, toutes positions valides et captures identiques. Medianes V90/V94 43,095/41,652 ms, p95 131,851/124,999 ms, seulement 4/9 et 3/9 paires favorables : mesures bruitees, aucun gain revendique.

## Reproduction

Utiliser les sources dans un nouveau dossier, NASM, MSVC LINK, SDK et PowerShell. Le fichier `build.bat` de production conserve GoLink comme option par defaut. Alternative :

```bat
nasm -f win64 main.asm -o main.obj
link /NOLOGO /MACHINE:X64 /SUBSYSTEM:WINDOWS /ENTRY:WinMain /NODEFAULTLIB /DYNAMICBASE /NXCOMPAT /OUT:navigateur-vignettes-v94.exe main.obj kernel32.lib user32.lib gdi32.lib shell32.lib comctl32.lib ole32.lib
```

Exemples pour un nouveau dossier de test court (le repertoire ne doit pas deja exister) :

```bat
python tests/native_noactivate.py tests/native_emf94.py navigateur-vignettes-v94.exe C:/test-v94-emf
python tests/native_noactivate.py tests/native_exr93.py navigateur-vignettes-v94.exe C:/test-v94-exr
python tests/native_noactivate.py tests/native_finalpaint91.py navigateur-vignettes-v94.exe C:/test-v94-paint
python tests/native_noactivate.py tests/native_cache92.py C:/v90.exe navigateur-vignettes-v94.exe C:/test-v94-cache
python tests/native_noactivate.py tests/native_scroll90.py C:/v90.exe navigateur-vignettes-v94.exe C:/test-v94-scroll
python tests/native_noactivate.py tests/native_vector_controls94.py C:/v90.exe navigateur-vignettes-v94.exe C:/test-v94-vectors
python tests/native_noactivate.py tests/native_newformats87.py navigateur-vignettes-v94.exe C:/test-v94-formats
python tests/native_noactivate.py tests/native_v85_rescan.py navigateur-vignettes-v94.exe
python tests/test_securite.py
```

`native_noactivate.py` lance les applications de test sans demander le premier plan, en priorite basse. Les tests de securite utilisent `NASM` et `MSVC_LINK` si les outils ne sont pas dans le PATH. Les dossiers de test sont exclusivement synthetiques et ne doivent pas etre remplaces par des dossiers personnels.

## Limites

Les mesures cloud des noyaux ASM ne sont pas des gains de vitesse garantis sur Alder Lake. Une charge concurrente rend les mesures Windows variables ; le temps CPU median du banc cache froid V90/V94 est 281,25/218,75 ms, a chaud 46,875/46,875 ms. Pas de gain global revendique. Les mesures de premier affichage ne sont pas directement comparables a cause des differences de journal et d'ordonnancement. La validation ciblÃ©e ne garantit pas chaque variante des 516 extensions (pas 516 decodeurs) ni tous les fichiers malformes. EMF+ seul et instructions graphiques non prises en charge restent refuses, fond opaque blanc, rendu depend des polices Windows. Aucun support de fichiers chiffres ou autre protection d'acces n'est ajoute. Les quatre echecs historiques du runner Linux notes dans V92 (V44/V38/V40/V56) ne sont pas declares reussis. Tests de fuite via injections GDI et oracle Inkscape cloud seuls : pas de certification de tous les chemins du vrai GDI Windows. V90 est conservee pour retour arriere.
