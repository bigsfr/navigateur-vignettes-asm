# V87 : sélection des améliorations vérifiées

[Accueil](../README.md) · [Formats](FORMATS-IMAGES.md) · [Historique](HISTORIQUE-VERSIONS.md)

## Changements

- Windows 11 : corriger IsExtIn, qui réutilisait un registre RCX volatil après lstrlenA. Un fichier refusé et même un WebP valide pouvaient arrêter V85. Le pointeur de liste est désormais rechargé depuis la pile.

- VP8/WebP : conversion des pixels intérieurs par huit en AVX2, selon la même interpolation chroma 9:3:3:1 et la même matrice BT.601. La première paire, les bords et les lignes trop courtes conservent le chemin de référence.
- Dossier/F5 : parcourir les bits des bitmaps résidents uniquement, après arrêt des publications. Le zoom conserve le parcours complet des entrées, y compris les refus. Pas de changement du cache de vignettes.
- [IAF RLE](IAF-RLE.md) : enveloppe non compressante explicitement reconnue même si le contenu BMP est plus petit que l'enveloppe.
- GIF : renseigner les dimensions de sortie avant une demande d’agrandissement du tampon. Les GIF de grande taille qui dépassaient le tampon initial n’échouent plus en répétant une demande de taille zéro. Le cadrage par toile logique reste un lot séparé.
- [ICNS classique](ICNS-CLASSIC.md) : RGB compact ou RLE par canal pour is32/il32/ih32/it32 et masque alpha 8 bits. Fallback uniquement lorsque la voie PNG n’a sélectionné aucune représentation.

La sélection écarte provisoirement le nouveau routage par extension et la publication optimisée de scrollbar faute de gain global confirmé. L'arbre de dossiers USB reste synchrone. Les `.spr` à signature SRLE ne sont pas décodés : il manque une référence de palette vérifiée. Aucune couleur n'est inventée.

## Mesures cloud Linux x86-64 AVX2

Code de production NASM et bancs C/Python réservés aux tests ; APIs Windows simulées pour ces mesures cloud. Les mesures de la session native Windows 11 sont décrites séparément ci-dessous.

| Mesure | Avant | Après |
|---|---:|---:|
| Conversion VP8 1080p (13 paires, AMD EPYC) | 18,15 ms | 2,47 ms |
| Décodage complet WebP 1080p à froid (9 paires) | 203,12 ms | 203,05 ms |
| Libération isolée 100 000 entrées, 512 résidents | 2,209 ms | 0,014 ms |
| Libération isolée 500 000 entrées, 512 résidents | 12,970 ms | 0,019 ms |

Le gain du noyau VP8 ne prouve pas une accélération perceptible de l'application : la dernière mesure de décodage global est inchangée (7/9 paires gagnantes, mais médianes quasi identiques). La libération isolée n'inclut ni la lecture du répertoire ni le rendu de la grille.

- Conversion : 6 336 cas, 5 224 032 pixels exacts contre l'oracle indépendant C, pour chaque version.
- WebP : 71 images, trois tailles (64/160/256), 213 vignettes et caches bit-identiques, 426 résultats froid/chaud par version.
- Libération : 480 états et 12 générations × 4 producteurs avec évictions, aucune double libération ni poignée bitmap restante.
- GIF : cinq GIF synthétiques 16×16, 1024², 1025², 1537×769 et 1920×1080 ; à chacune des trois tailles de vignette, les trois plus grands étaient refusés (raison 4/détail 16), cinq sur cinq maintenant identiques pixel à pixel au PNG de référence à froid et à chaud. Les anciens résultats acceptés sont inchangés.
- ICNS : 128 contrôles bruts exacts contre Pillow ; 32 paires ICNS/PNG × deux tailles, 128 résultats froid/chaud ; cinq choix multi-représentations, priorité PNG inchangée.
- IAF : six paires IAF/BMP, 24 succès froid/chaud, refus d'une enveloppe non-image ; caches et pixels exacts.

## Validation native Windows 11 Pro (i5-12400F, 6 cœurs / 12 threads)

Construction NASM Win64 et Microsoft LINK, 6 DLL système seulement (KERNEL32, USER32, GDI32, SHELL32, COMCTL32, OLE32). Aucun codec tiers au runtime. Binaire de test R4 SHA-256 `9604be84a78bad68ab91918e4e270a61c19881b55a7d7ec6484459e070308962`.

**Compatibilité Windows 11.** V85 d'origine et V87 R3 s'arrêtaient avec une exception C0000005 au même point IsExtIn : RCX, registre volatil ABI Win64, était utilisé après l'appel à lstrlenA. Le test utilisait uniquement des fichiers synthétiques. Le correctif d'un seul rechargement de RCX est présent dans R4. Pour mesurer l'optimisation, la référence V85 (base b702811) a été recompilée avec ce seul correctif ABI, sans changement du décodeur WebP ou de l'inventaire. La comparaison ne mélange donc pas les anciens chiffres Windows 10 et les nouveaux Windows 11.

| 7 paires alternées, 6 WebP 1080p synthétiques, 12 voies | V85 + ABI | V87 | Paires gagnées |
|---|---:|---:|---:|
| Décodage moyen par image, médiane des runs | 153,479 ms | 145,690 ms | 5/7 |
| Durée du travail de décodage (journal app) | 187 ms | 172 ms | 5/7 |
| CPU processus complet | 1093,75 ms | 1046,875 ms | 5/7 |
| Lancement → peinture finale et cache rempli | 343 ms | 328 ms | 4/7 |

168 vignettes (42 par version et phase) bit-identiques, sans échec, et 100 % hits chaud. Le gain de décodage moyen est 5,1 % sur ce corpus ; le délai complet est variable. Ne pas extrapoler à tous les formats ni aux supports USB.

- IAF/GIF/ICNS : 38/38 valides à froid et à chaud, 19 paires de référence parfaitement identiques, une enveloppe IAF non-image correctement refusée ; cache froid/chaud identique.
- ICNS classique : vrais chunks is32/s8mk, il32/l8mk, ih32/h8mk, it32/t8mk avec masque alpha séparé ; données RGB brutes et RLE, alpha non trivial. Pillow est uniquement oracle/test PNG, pas encodeur ICNS. PrintWindow du vrai programme : 8 régions de damier exactes à froid puis à chaud, calcul de composition indépendant à partir du canal alpha du cache, aucun pixel privé.
- 12 paires AVIF/SC6/JXL et 32 autres variantes VP8 identiques ; quatre F5 successifs + zoom par version sur 600 BMP. Récursivité 96→97 après modification taille/date inchangées →161 avec sous-dossiers →97 sans, y compris rafale F5. Aucune exception.
- Les fichiers ont été générés dans des dossiers neufs et distincts. Aucune image personnelle ni mesure des disques externes.

Les optimisations non confirmées (dispatch par suffixe, scrollbar, arbre asynchrone) ne sont pas incluses. Le gain de libération des résidents a été mesuré isolément sous Linux ; la non-régression F5/zoom/récursion est validée nativement, pas une accélération UI chiffrée.

## Reproduction

Dans un espace de test neuf, Python + Pillow + NumPy, NASM, GCC. Les scripts ne lisent pas les images personnelles.

- `python3 tests/v87/reproduce.py /sources/V85 /sources/V87 /sortie/vp8` (dossier de sortie vide).
- `python3 tests/v87/build-bench.py /sources/V85 /sources/V87 /sortie/resident`, puis `/sortie/resident/bench` et `python3 tests/v87/stress.py /sources/V87`.
- `python3 tests/photo84/build.py . /tmp/iaf-probe` puis `python3 tests/test_iaf_rle_entry.py /tmp/iaf-probe/entry /tmp/iaf-fixtures`.
- GIF capacité : construire deux probes avec `tests/photo84/build.py` puis `python3 tests/test_gif_capacity_entry.py /base/entry /candidat/entry /tmp/gif-capacity`.
- Windows : `python tests/native_v87_ab.py C:/chemin/V85.exe C:/chemin/V87.exe C:/nouveau/test-v87`. Génération synthétique, 7 paires alternées froid/chaud, comparaison intégrale des caches, F5 et zoom. Banc exécuté sous Windows 11 avec V85 + ABI comme référence ; reproduire ce correctif minimal sur la base de comparaison.
- [Banc IAF Windows](IAF-RLE.md).
- Windows : `python tests/native_newformats87.py C:/chemin/V87.exe C:/nouveau/test-formats`, 38 fichiers valides et une enveloppe non-image, à froid/chaud. Banc exécuté sous Windows 11.

- Windows : `python tests/native_icns_paint87.py C:/chemin/V87.exe C:/nouveau/test-damier` : compare les pixels du vrai affichage PrintWindow à une composition indépendante du cache alpha.
- Windows : `python tests/native_v85_rescan.py C:/chemin/V87.exe` : récursivité, F5 et rafale.

L'application compilée utilise seulement les six DLL Win32 système, aucun codec tiers. La publication d'un binaire reste distincte d'une fusion des sources.
