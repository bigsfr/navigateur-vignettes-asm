# Validation Windows : JXL rapide et molette

## Résultats réels PC (Core i5-4590 / Haswell x64)
- Assemblage COFF NASM 2.16.01 dans le cloud (99 fichiers NASM/INC
  verify SHA-256 par blobs Git sur PC, arbre du code ee774a698dca1d4911a517a1fbc33460f0c1ea0d).
  Liaison MSVC x64 sur PC ; PE GUI x64, DynamicBase/NX, imports
  KERNEL32, USER32, GDI32, SHELL32, COMCTL32, ole32 uniquement.
- 11 vignettes JXLD sorties, 1 refus 1080p/256 sans allocation du
  raster. 22 contrôles de capacité (work16 Mio et outcap1) en plus.
  Petit échantillon 320x200 identique à PR11, 10/10 Modular8 identiques.
- Médianes des appels NASM (10 appels chauds) : 4K dégradé 256,
  301,44 ms ; 4K contraste 256, 334,09 ms ; 1080p texte 160,
  51,67 ms. Ces mesures excluent UI, rééchantillonnage et démarrage.

### Comparaison alternée sur le même PC
5 répétitions alternées, chaque résultat écrit en BGRA sur disque.
Reference FFmpeg/libjxl plein + scale area. Démarrage de processus
et I/O inclus. RSS = pic du working set échantillonné (5 ms).
Le PC était très chargé (échantillon CPU 100 %) : chiffres observés,
pas une garantie de performance au repos.

| Fixture | Vignette | NASM ms | Oracle ms | Gain | NASM Mio | Oracle Mio |
|---|---:|---:|---:|---:|---:|---:|
| Dégradé 4K | 256x144 | 516,00 | 2233,01 | 4,33× | 10,44 | 70,97 |
| Contraste 4K | 256x144 | 538,02 | 2775,15 | 5,16× | 12,21 | 72,20 |
| Texte 1080p | 160x90 | 487,73 | 3616,83 | 7,42× | 6,30 | 36,13 |

PR11 refuse ces grandes images en rendu entier : aucun gain promis
par rapport à une ancienne vignette fonctionnelle du navigateur.

## Molette : deux défauts reproduits avant correction
- Le reste scroll négatif était relu dans ECX, donc zéro-étendu vers RCX.
  Zoom négatif : accumulation dans EAX puis division signée 64 bits
  sans extension du signe. Exemple Ctrl -120 à 160 : zoom à 256 au
  lieu de 144. Extraction exacte des instructions GridProc dans une
  DLL NASM : ancien 506/1010 corrects (504 erreurs), nouveau 1010/1010.
- Message WM_MOUSEWHEEL initialement livré au panneau ayant le focus,
  sans tenir compte de la position réelle ; WndProc transférait
  systématiquement à la grille. Test Win32 sur fenêtre isolée :
  destinataire arbre, pointeur grille : avant grille 0→0, arbre 0→3 ;
  après grille 0→600, arbre 0→0. Destinataire grille, pointeur arbre :
  avant grille 0→600, arbre 3→3 ; après grille 600→600, arbre 0→3.
- Routage par coordonnées écran signées et GetWindowRect, sans vol de
  focus lors du survol ni en fin de scan. GetCapture consulté uniquement :
  capture système/OLE non modifiée. Pointeur hors panneaux => pas de scroll.
- Ctrl -120 : largeur 144, premier ratio environ 515 ms ; 8 sous-deltas
  -15 : 128, premier ratio 500 ms ; 5 sous-deltas scroll -1 : +21 px.
  1080p zoom 256 : refus contextuel 79 ; badge JXL DC constaté visuellement.
  La génération est relancée et l'inventaire reparcouru après chaque
  changement effectif de zoom ; scroll/selection réinitialisés (limite).
  Aucun test de geste physique sur le matériel de souris lui-même.

## Cache et isolation
Test 120 fichiers entièrement fictifs (24 JXL, 96 BMP) + 80 dossiers
vides. Deux EXE de test distincts, seul changement de démarrage et
d'arbre : dossier synthétique dédié, pas le dossier photo du standard.
294 fichiers cache inspectés : clés FNV, champs largeur/hauteur/taille,
version55 et octets exacts ; exclusivement clés BMP normales.
Nouveau processus, nouveau suffixe de log : 96 hits, 24 misses
(JXL DC recalculés), 0 store, 0 échec, drainage 4,125 s.
PrintWindow de la seule fenêtre test inspectée ; badge JXL DC visible.
Pas de données privées ou de capture publiées. EXE standard non lancé
de notre côté (il conserve le dossier de démarrage existant).

## Reproduire (tests Windows facultatifs)
1. Générer les 3 fixtures selon test_fast_policy.py (dégradé et motif
   contrasté 4K -d4, texte 1080p -d4 sans patches/noise) ou utiliser
   le lot de test synthétique livré séparément.
2. test_windows_fast.py --fixtures <dir> --nasm <exe> --link <exe>
   [--sample <fichier autorisé>]. bench_windows_fast.py --help
   (psutil nécessaire). test_wheel_win.py --nasm <exe> --link <exe>.
3. Pour UI : extraire main.asm du commit précédent (JXL rapide sans
   correction molette), puis prepare_isolated_wheel.py --before-main
   <copie> --work <nouveau-dossier>. Assembler chaque main-*-ui.asm
   avec NASM -f win64 -I<source>/, lier dans le dossier du même nom,
   EXE nommé navigateur-before-ui.exe / navigateur-fixed-ui.exe.
   Placer les trois JXL dans pc-tests sous ce dossier dédié. Définir
   JXL_UI_TEST_WORKDIR avec ce dossier, puis test_isolated_wheel.py.
   Le harnais refuse les binaires contenant le démarrage standard et
   exige le chemin fictif compilé. Utiliser uniquement des dossiers
   neufs ; les exécutables de test ne font pas partie du produit livré.
